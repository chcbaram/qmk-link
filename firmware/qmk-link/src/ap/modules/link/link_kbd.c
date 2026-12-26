#include "link_kbd.h"
#include "link.h"
#include "link_cmd.h"
#include "kbd_store.h"
#include "led_status.h"
#include "usb.h"
#include "usbd_hid.h"
#include "qmk/qmk.h"


#ifdef _USE_HW_USBH
static bool isKeyDown(const usbh_hid_report_t *p_report);
#endif

#if defined(_USE_HW_CLI) && defined(_USE_HW_USBH)
static void cliCmd(cli_args_t *args);
#endif




bool linkKbdInit(void)
{
#if defined(_USE_HW_CLI) && defined(_USE_HW_USBH)
  cliAdd("key", cliCmd);
#endif
  return true;
}


#ifdef _USE_HW_USB

// 지금 고른 레이아웃 칸에 맞춰 PC 에 보고할 PID 를 맞춘다.
//
// ★ VIA 를 위한 것이다.
//
//   VIA 는 정의를 VID/PID 로 찾는다. 우리가 늘 0x5306 하나면 VIA 안에 정의가
//   한 벌만 남아서, 키보드를 바꿔 꽂을 때마다 Design 탭에 JSON 을 다시 넣어야
//   한다. 칸마다 PID 를 달리 보고하면 VIA 가 알아서 고른다.
//
//   Vial 은 정의를 장치에서 읽어가므로 PID 가 필요 없다. 그래도 같이 바꾼다 —
//   재열거되면서 새 정의를 곧바로 다시 읽어가기 때문이다. 안 그러면 칸을 담고도
//   Vial 앱을 새로 열어야 배열이 바뀐다.
//
// ★ 칸이 없으면 원래 PID 로 돌아온다. 그래야 저장한 게 없을 때 늘 같은
//   0483:5306 으로 보이고, flash.py 나 도구가 헤매지 않는다.
void linkKbdApplySlot(void)
{
  static int slot_pre = -2;          /* -1 도 유효한 값이라 -2 로 시작한다 */
  int        slot     = kbdStoreGetActive();
  uint16_t   pid;

  if (slot == slot_pre) return;
  slot_pre = slot;

  pid = (slot >= 0) ? (uint16_t)(LINK_PID_BASE + slot) : (uint16_t)HW_USB_PID;

  usbSetProductId(pid);

  /*
   * ★ 키맵도 같이 바뀐다 (09-3).
   *
   *   SLOT 이 곧 프로파일이다 — 배열과 키맵을 한 덩어리로 본다.
   *   담아 둔 것이 없는 키보드는 0번(기본 배열)을 쓴다.
   */
  qmkSetProfile((slot >= 0) ? (uint8_t)(slot + 1) : 0);
}

#endif


#ifdef _USE_HW_USBH

_Static_assert(LINK_SOURCE_MAX > CFG_TUH_HID, "LINK_SOURCE_MAX 를 늘려야 한다");

// 낮을수록 먼저다. 2 면 키보드가 아니다.
static uint8_t hostRank(uint8_t dev_addr)
{
  bool is_kbd   = false;
  bool is_mouse = false;

  for (int i=0; i<CFG_TUH_HID; i++)
  {
    usbh_hid_info_t info;

    if (usbhHidGetInfo(i, &info) != true) continue;
    if (info.is_connect != true || info.dev_addr != dev_addr) continue;

    if (info.itf_protocol == HID_ITF_PROTOCOL_KEYBOARD) is_kbd   = true;
    if (info.itf_protocol == HID_ITF_PROTOCOL_MOUSE)    is_mouse = true;
  }

  if (is_kbd == false) return 2;
  return is_mouse ? 1 : 0;
}

/*
 * ★ 매크로 버튼이 있는 마우스는 키보드 인터페이스도 낸다.
 *
 *   "키보드 인터페이스가 있으면 키보드" 로 보면 마우스가 먼저 열거됐을 때
 *   마우스의 배열을 찾다가 기본 배열로 떨어진다. 그래서 순서를 둔다 —
 *   키보드만 하는 장치 > 키보드와 마우스를 같이 하는 장치 > 나머지.
 */
bool linkKbdGetHost(uint8_t index, usbh_hid_info_t *p_info)
{
  uint8_t n = 0;

  for (uint8_t rank=0; rank<3; rank++)
  {
    for (int i=0; i<CFG_TUH_HID; i++)
    {
      usbh_hid_info_t info;
      bool            is_dup = false;

      if (usbhHidGetInfo(i, &info) != true) continue;
      if (info.is_connect != true) continue;
      if (hostRank(info.dev_addr) != rank) continue;

      // 한 장치가 인터페이스를 여럿 낸다. 처음 것만 센다.
      for (int k=0; k<i; k++)
      {
        usbh_hid_info_t pre;

        if (usbhHidGetInfo(k, &pre) != true) continue;
        if (pre.is_connect && pre.dev_addr == info.dev_addr) is_dup = true;
      }
      if (is_dup) continue;

      if (n++ == index)
      {
        *p_info = info;
        return true;
      }
    }
  }
  return false;
}

// USB-A 에서 올라온 리포트를 꺼내 PC 로 그대로 넘긴다.
//
// 05단계에서는 ap/modules/link 가 가상 매트릭스로 바꿔 QMK 에 넣는다.
// 지금은 QMK 없이 "USB 연장선" 이다.
//
// 이 루프가 없으면 core1 이 채운 큐가 가득 차서 계속 버려진다.
// 진단용 — 큐에서 꺼낸 리포트가 어디로 갔는지 센다.
// 리포트는 들어오는데(usbh rx) 키가 안 먹는 상황을 가리기 위한 것이다.
static uint32_t kbd_drain_cnt = 0;   // 큐에서 꺼낸 총 개수
static uint32_t kbd_pass_cnt  = 0;   // keyboard 프로토콜 + len>=8 (link 로 간 것)
static uint32_t kbd_drop_cnt  = 0;   // 그 외 — 조용히 버려진 것
static usbh_hid_report_t kbd_last_ok;
static usbh_hid_report_t kbd_last_drop;

void linkKbdUpdate(void)
{
  usbh_hid_report_t report;

  // ★ 키보드가 빠지면 그 키보드가 누르고 있던 키를 뗀다.
  //
  //   안 그러면 그 순간 눌려 있던 키가 매트릭스에 남고, 아무도 떼 주지 않는다.
  //   QMK 는 계속 눌린 것으로 보고 PC 에 키를 물고 있는다 — 타이핑이 죽은 것처럼
  //   보인다.
  //
  //   ★ 인스턴스별로 본다. 두 대가 붙어 있을 때 한 대만 빼면 다른 대의 키까지
  //     떼면 안 된다.
  {
    static bool connect_pre[CFG_TUH_HID] = {false, };
    bool        is_changed = false;

    for (int i=0; i<CFG_TUH_HID; i++)
    {
      usbh_hid_info_t info;

      if (usbhHidGetInfo(i, &info) != true) continue;

      if (info.is_connect != connect_pre[i])
      {
        connect_pre[i] = info.is_connect;
        if (info.is_connect == false) linkClearInstance(i);

        is_changed = true;
      }
    }

    // ★ 꽂힌 키보드가 바뀌면 그 키보드의 레이아웃 칸을 고른다.
    //
    //   Vial 정의 서빙(port/vial_port.c)이 이 값을 본다.
    //   저장된 것이 없으면 -1 이 되고, 그러면 컴파일에 박힌 기본 배열을 쓴다.
    //
    //   아무것도 없을 때는 0 을 넘겨야 한다.
    if (is_changed == true)
    {
      usbh_hid_info_t info;
      uint16_t        vid = 0;
      uint16_t        pid = 0;

      if (linkKbdGetHost(0, &info) == true)
      {
        vid = info.vid;
        pid = info.pid;
      }

      kbdStoreSelect(vid, pid, 0);
    }
  }

  while(usbhHidGetReport(&report) == true)
  {
    kbd_drain_cnt++;

    if (report.protocol == HID_ITF_PROTOCOL_KEYBOARD && report.len >= 8)
    {
      kbd_pass_cnt++;
      kbd_last_ok = report;
    }
    else
    {
      kbd_drop_cnt++;
      kbd_last_drop = report;
    }

    switch(report.protocol)
    {
      case HID_ITF_PROTOCOL_KEYBOARD:
        if (report.len >= 8)
        {
          if (qmkIsOn() == true && qmkIsPassthrough() == false)
          {
            // QMK 가 올라와 있으면 비트맵만 채운다.
            // port/matrix.c 가 읽어가고 QMK 가 키맵을 태워 내보낸다.
            linkSetKeyboardReport(report.instance, report.data, report.len);
          }
          else
          {
            // 패스스루면 QMK 를 거치지 않는다 (VIA 의 Link > Passthrough).
            // 키맵이 꼬였을 때의 탈출구다.
            // QMK 가 없으면 04단계처럼 그대로 흘린다.
            // QMK 기동에 실패해도 키보드는 계속 쓸 수 있다.
            usbdHidSendKeyboard(report.data);
          }
        }
        if (isKeyDown(&report) == true)
        {
          ledStatusKeyEvent();
        }
        break;

      // 마우스는 여기 오지 않는다. 큐가 따로다 (link_mouse.c)

      // boot 마우스 인터페이스에 미디어키가 얹혀 오는 장치도 있다.
      case HID_ITF_PROTOCOL_MOUSE:
      case HID_ITF_PROTOCOL_NONE:
        /*
         * ★ 미디어키 (볼륨 · 재생 · 뮤트).
         *
         *   키보드 인터페이스가 아니라 Consumer 페이지(0x0C)를 쓰는 별도
         *   인터페이스로 온다. mount 때 디스크립터를 파싱해 표시해 뒀다
         *   (usbh_hid.c 의 is_consumer).
         *
         *   ★ QMK 를 거치지 않고 그대로 흘린다.
         *
         *     QMK 의 키맵은 매트릭스 좌표 기반인데 컨슈머 usage 는 거기 없다.
         *     마우스와 같은 취급이다.
         *
         *   보통 형식은 usage 16비트 하나다 (0 = 뗌).
         *   report_id 가 있으면 첫 바이트가 ID 라 건너뛴다.
         */
        if (report.is_consumer == true)
        {
          const uint8_t *p_val = report.data;
          uint8_t        len   = report.len;

          if (report.report_id != 0 && len > 0)
          {
            // 한 인터페이스에 여러 리포트가 섞여 온다. 미디어키 것만 받는다.
            if (p_val[0] != report.report_id) break;
            p_val++;
            len--;
          }

          if (len >= 2)
          {
            usbdHidSendConsumer((uint16_t)p_val[0] | ((uint16_t)p_val[1] << 8));
          }
          else if (len == 1)
          {
            usbdHidSendConsumer((uint16_t)p_val[0]);
          }
        }
        break;

      default:
        break;
    }
  }
}

// boot keyboard 리포트에서 "새로 눌린 키" 가 있는지 본다.
//   data[0]    모디파이어 비트
//   data[2..7] 눌려 있는 키코드 (순서는 보장되지 않는다)
//
// 키를 떼거나 아무 변화가 없는 리포트는 무시한다.
// 이 키보드는 폴링마다 리포트를 올려서 그냥 세면 계속 반짝인다.
static bool isKeyDown(const usbh_hid_report_t *p_report)
{
  static uint8_t pre_data[8] = {0, };
  bool is_down = false;

  if (p_report->protocol != HID_ITF_PROTOCOL_KEYBOARD) return false;
  if (p_report->len < 8) return false;

  // 직전에 안 눌려 있던 모디파이어가 눌렸나
  if ((p_report->data[0] & ~pre_data[0]) != 0)
  {
    is_down = true;
  }

  for (int i=2; i<8 && is_down == false; i++)
  {
    uint8_t keycode = p_report->data[i];
    bool    is_pre  = false;

    // 0 = 빈 자리, 1 = ErrorRollOver (6키 초과). 둘 다 키가 아니다.
    if (keycode == 0 || keycode == 1) continue;

    for (int j=2; j<8; j++)
    {
      if (pre_data[j] == keycode)
      {
        is_pre = true;
        break;
      }
    }

    if (is_pre == false) is_down = true;
  }

  memcpy(pre_data, p_report->data, 8);

  return is_down;
}

#endif


#if defined(_USE_HW_CLI) && defined(_USE_HW_USBH)
static void dumpReport(const char *p_name, const usbh_hid_report_t *p_report)
{
  cliPrintf("%s : inst %d  proto %d  len %d  ",
            p_name, p_report->instance, p_report->protocol, p_report->len);
  for (int i=0; i<p_report->len && i<8; i++) cliPrintf("%02X ", p_report->data[i]);
  cliPrintf("\n");
}


/*
 * 가상 키 주입 — 보드 위에서 매크로 · 탭댄스를 시험한다.
 *
 * ★ 호스트로는 내보내지 않는다. 기록만 한다.
 *
 *   주입한 키는 진짜 키와 구별이 안 되므로 그대로 PC 에 입력된다. 시험을 걸어
 *   놓고 손을 떼면 그 키가 **지금 열려 있는 아무 창에나 쏟아진다.**
 *   (wish-he 의 `keys inject live` 가 같은 이유로 기본을 꺼 둔다)
 *
 *   그래서 이 프로젝트는 플래그를 두지 않는다. **명령 하나가 곧 실험 하나**이고
 *   끝나면 스스로 원복한다 — "꺼 놓은 걸 잊어서 키보드가 안 먹는" 상태 자체가
 *   생기지 않는다. 종단간으로 보고 싶으면 진짜 키를 누르면 된다.
 *
 * ★ 큐는 안 거친다.
 *
 *   출력을 끊으면 엔드포인트가 안 바쁘므로 큐가 차지 않는다. 즉 여기서 보는 건
 *   **QMK 가 무슨 리포트를 만들어 내는가** 다. 큐 자체는 test/ 의 호스트
 *   시뮬레이션이 실제 타이밍으로 본다. 둘이 각자 다른 것을 본다.
 */
#define SIM_INSTANCE     (LINK_SOURCE_MAX - 1)   /* 진짜 키보드와 안 겹치게 끝칸 */

static void simInject(const uint8_t *p_report)
{
  linkSetKeyboardReport(SIM_INSTANCE, p_report, 8);
}

static void simDump(void)
{
  usbd_hid_trace_t item;
  uint32_t         cnt = usbdHidTraceCount();
  uint32_t         t0  = 0;

  if (cnt == 0)
  {
    cliPrintf("  나간 리포트가 없다 — 그 자리가 빈 키이거나 QMK 가 꺼져 있다\n");
    return;
  }

  usbdHidTraceGet(0, &item);
  t0 = item.time_ms;

  cliPrintf("  %-3s %-7s %-5s %-4s %s\n", "#", "시각", "단계", "IF", "리포트");
  for (uint32_t i=0; i<cnt; i++)
  {
    if (usbdHidTraceGet(i, &item) != true) break;

    cliPrintf("  %-3d +%-6d %-5s IF%-2d ",
              (int)i, (int)(item.time_ms - t0),
              item.stage == USBD_HID_STAGE_REQ ? "요청" : "전송",
              item.itf);

    if (item.itf == HID_ITF_KEYBOARD)
    {
      cliPrintf("mods %02X  keys", item.data[0]);
      for (int k=2; k<8; k++) cliPrintf(" %02X", item.data[k]);
    }
    else
    {
      cliPrintf("id %d  ", item.id);
      for (int k=0; k<item.len && k<8; k++) cliPrintf("%02X ", item.data[k]);
    }
    cliPrintf("\n");
  }

  if (usbdHidTraceDropped() > 0)
    cliPrintf("  ★ 자리가 없어 %d 개를 못 남겼다 (USBD_HID_TRACE_MAX)\n",
              (int)usbdHidTraceDropped());
}

// 실험 한 번 — 주입하고, 가라앉기를 기다리고, 기록을 보여주고, 원복한다.
static void simRun(const uint8_t *p_down, uint16_t hold_ms, uint16_t settle_ms)
{
  uint8_t up[8];

  memset(up, 0, sizeof(up));

  usbdHidSetOutput(false);        // 호스트로 안 나간다. 기록만
  usbdHidTraceSet(true);

  simInject(p_down);
  delay(hold_ms);                 // delay() 가 cliLoopIdle() 을 돌린다 — QMK 가 돈다
  simInject(up);
  delay(settle_ms);               // 탭댄스 타임아웃 · 매크로가 끝날 시간

  usbdHidTraceSet(false);

  simDump();

  // ★ 원복 전에 QMK 가 들고 있는 키를 확실히 뗀다.
  simInject(up);
  delay(10);
  usbdHidSetOutput(true);
}

static void cliCmd(cli_args_t *args)
{
  bool ret = false;

  if (args->argc == 0 || (args->argc == 1 && args->isStr(0, "info")))
  {
    cliPrintf("usbh rx/drop : %d / %d\n",
              usbhHidGetRxCount(), usbhHidGetDropCount());
    cliPrintf("drain        : %d   (큐에서 꺼낸 것)\n", kbd_drain_cnt);
    cliPrintf("  -> link    : %d   (keyboard proto + len>=8)\n", kbd_pass_cnt);
    cliPrintf("  -> 버림    : %d   (그 외 — 조용히 사라진다)\n", kbd_drop_cnt);
    cliPrintf("qmk          : %s%s\n",
              qmkIsOn() ? "on" : "off",
              qmkIsPassthrough() ? " (passthrough)" : "");
    cliPrintf("link set     : %d\n", linkGetSetCount());

    {
      usbd_hid_kbd_stat_t   st;
      usbd_hid_extra_stat_t ex;

      usbdHidGetKbdStat(&st);
      cliPrintf("PC 로 보내기 (IF0 키보드)\n");
      cliPrintf("  호출 %d  보냄 %d  같아서 건너뜀 %d\n",
                st.try_cnt, st.sent_cnt, st.same_cnt);
      cliPrintf("  not ready %d   전송실패 %d   나중에보냄 %d\n",
                st.busy_cnt, st.fail_cnt, st.retry_cnt);
      cliPrintf("  큐 %d/%d  최대 %d  기다림 %d  넘침 %d\n",
                st.depth, USBD_HID_KBD_QUEUE_MAX, st.depth_max,
                st.wait_cnt, st.over_cnt);
      cliPrintf("  ready %d  mounted %d  suspend %d\n",
                st.is_ready, st.is_mount, st.is_susp);

      usbdHidGetExtraStat(&ex);
      cliPrintf("PC 로 보내기 (IF1 NKRO·마우스·미디어)\n");
      cliPrintf("  호출 %d  보냄 %d  not ready %d  전송실패 %d\n",
                ex.try_cnt, ex.sent_cnt, ex.busy_cnt, ex.fail_cnt);
      cliPrintf("  큐 %d/%d  최대 %d  기다림 %d  넘침 %d  ready %d\n",
                ex.depth, USBD_HID_EXTRA_QUEUE_MAX, ex.depth_max,
                ex.wait_cnt, ex.over_cnt, ex.is_ready);
    }

    dumpReport("last ok  ", &kbd_last_ok);
    dumpReport("last 버림", &kbd_last_drop);

    {
      uint32_t t, o;

      usbhHidGetProductStat(&t, &o);
      cliPrintf("이름 요청  : %d 회 시도 / %d 회 받음\n", (int)t, (int)o);
    }

    cliPrintf("HID 인스턴스\n");
    for (int i=0; i<CFG_TUH_HID; i++)
    {
      usbh_hid_info_t info;

      char name[32];

      if (usbhHidGetInfo(i, &info) != true) continue;
      if (usbhHidGetProduct(info.dev_addr, name, sizeof(name)) != true) name[0] = 0;

      cliPrintf("  [%d] connect %d  addr %d  proto %d  %04X:%04X  %s  %s%s\n",
                i, info.is_connect, info.dev_addr, info.itf_protocol,
                info.vid, info.pid, name,
                info.is_mouse ? "mouse " : "",
                info.is_consumer ? "consumer(미디어키)" : "");
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "watch"))
  {
    uint32_t pre_drain = 0;
    uint32_t pre_pass  = 0;

    cliPrintf("초당 변화량. 아무 키나 누르면 멈춘다\n");
    while(cliKeepLoop())
    {
      cliPrintf("drain +%-5d  link +%-5d  버림 +%-5d\n",
                kbd_drain_cnt - pre_drain,
                kbd_pass_cnt - pre_pass,
                kbd_drop_cnt);
      pre_drain = kbd_drain_cnt;
      pre_pass  = kbd_pass_cnt;
      delay(1000);
    }
    ret = true;
  }

  /*
   * key sim — 가상 키를 넣고 QMK 가 만든 리포트를 본다 (위 ★ 주석).
   */
  if (args->argc >= 2 && args->isStr(0, "sim"))
  {
    uint8_t  report[8];
    uint16_t hold_ms = 50;

    memset(report, 0, sizeof(report));

    if (args->argc >= 3 && args->isStr(1, "tap"))
    {
      report[2] = (uint8_t)args->getData(2);
      if (args->argc >= 4) hold_ms = (uint16_t)args->getData(3);

      cliPrintf("가상 키 usage 0x%02X 를 %d ms 누른다 — 호스트로는 안 나간다\n",
                report[2], hold_ms);
      simRun(report, hold_ms, 400);
      ret = true;
    }

    if (args->argc >= 3 && args->isStr(1, "report"))
    {
      // 모디파이어 조합 · 롤오버용. boot 리포트 8바이트를 그대로 준다.
      for (int i=0; i<8 && (i+2) < args->argc; i++)
        report[i] = (uint8_t)args->getData(i+2);
      if (args->argc >= 11) hold_ms = (uint16_t)args->getData(10);

      cliPrintf("가상 리포트를 %d ms 넣는다 — 호스트로는 안 나간다\n", hold_ms);
      simRun(report, hold_ms, 400);
      ret = true;
    }
  }

  if (ret == false)
  {
    cliPrintf("key info\n");
    cliPrintf("key watch\n");
    cliPrintf("key sim tap <usage> [hold_ms]      가상 키 하나 (예: key sim tap 0x04)\n");
    cliPrintf("key sim report <8바이트> [hold_ms] mods 포함 리포트를 그대로\n");
    cliPrintf("  ★ 호스트로는 안 나간다. QMK 가 만든 리포트만 기록해 보여준다\n");
  }
}
#endif
