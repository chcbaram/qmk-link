#include "usbh_hid.h"

#ifdef _USE_HW_USBH
#include "pico/util/queue.h"


// core1 이 리포트를 넣고 core0 이 꺼낸다.
// pico_util 의 queue_t 는 스핀락을 써서 코어 간에 안전하다.
static queue_t report_queue;

static usbh_hid_info_t hid_info[CFG_TUH_HID];

/*
 * 마우스는 큐가 따로다.
 *
 * ★ 키보드와 같은 큐를 쓰면 안 된다.
 *
 *   1000Hz 마우스는 1ms 마다 리포트를 낸다. core0 이 플래시를 쓰느라 잠깐만
 *   멈춰도 큐가 이동 리포트로 가득 차고, 그때 온 키보드의 "뗌" 이 버려진다.
 *   그러면 PC 에 키가 눌린 채 남는다.
 *
 * ★ 꽉 차도 버리지 않고 합친다.
 *
 *   이동은 더하면 되고 버튼은 마지막 상태만 맞으면 된다. 합쳐 둔 것은
 *   자리가 나는 대로 usbhHidTask() 가 넣는다.
 */
static queue_t           mouse_queue;
static hid_mouse_event_t mouse_hold[CFG_TUH_HID];
static bool              mouse_is_hold[CFG_TUH_HID];
static uint8_t           mouse_buttons[CFG_TUH_HID];

static usbh_mouse_diag_t mouse_diag[CFG_TUH_HID];

/*
 * boot 마우스를 report 모드로 바꾼다.
 *
 * ★ mount 콜백에서 바로 못 한다. 이름 요청과 같은 이유다 (아래 ★ 주석) —
 *   열거가 끝나는 길목이라 컨트롤 슬롯이 하나뿐인 usbh 가 바쁘다.
 *   허브에서는 다음 장치 열거가 바로 이어지므로, 붙는 일이 잠잠해지고 나서 한다.
 *
 * ★ 키보드는 boot 모드 그대로 둔다. 그쪽은 8바이트 boot 리포트를 전제로 한다.
 */
#define MOUSE_SWITCH_QUIET_US   300000
#define MOUSE_SWITCH_RETRY_US   50000
#define MOUSE_SWITCH_RETRY_MAX  5
#define MOUSE_SWITCH_TIMEOUT_US 500000   /* 답이 영영 안 와도 마우스가 멎으면 안 된다 */

static uint8_t       mouse_want[CFG_TUH_HID];      /* 남은 전환 시도 횟수 */
static bool          mouse_is_busy[CFG_TUH_HID];   /* 답을 기다리는 중 */
static uint32_t      mouse_req_time[CFG_TUH_HID];
static uint32_t      mount_time = 0;

// 마우스가 아닌 인터페이스의 진단. 뗌(전부 0)은 안 적는다 — 누른 것이 덮인다.
static uint8_t  other_raw[CFG_TUH_HID][USBH_HID_REPORT_MAX];
static uint8_t  other_len[CFG_TUH_HID];
static uint32_t other_count[CFG_TUH_HID];

static volatile uint32_t rx_count   = 0;
static volatile uint32_t drop_count = 0;
static bool is_init = false;

/*
 * 꽂힌 키보드가 스스로 말하는 이름 (USB product string).
 *
 * ★ 왜 mount 때 바로 못 읽나
 *
 *   문자열은 컨트롤 전송으로 따로 물어봐야 한다. tuh_..._sync() 는 tuh_task()
 *   가 돌아야 끝나는데, 콜백 자체가 tuh_task() 안에서 불린다 — 거기서 sync 를
 *   부르면 자기가 끝나기를 자기가 기다린다. 그래서 **비동기**로 요청하고
 *   완료 콜백에서 채운다. 그 사이 잠깐 이름이 비어 있는 것은 정상이다.
 *
 * ★ 주소별로 둔다. 인터페이스(instance)가 아니라 장치(dev_addr) 것이다.
 *   한 키보드가 인터페이스를 여럿 낼 수 있고 이름은 하나다.
 */
static char    product_str[CFG_TUH_DEVICE_MAX + 1][USBH_PRODUCT_MAX];
static uint8_t product_want[CFG_TUH_DEVICE_MAX + 1];   /* 남은 재시도 횟수 */
static uint8_t product_buf[128];      /* UTF-16 원본. 한 번에 하나만 요청한다 */
static volatile bool product_busy = false;
static uint32_t product_try = 0;
static uint32_t product_ok  = 0;

/*
 * ★ mount 콜백에서 한 번 던지고 끝내면 안 된다 — 그게 처음에 이름이 안 뜬 이유다.
 *
 *   tuh_hid_mount_cb() 는 열거가 끝나는 길목에서 불린다. 그 시점에는 TinyUSB 가
 *   SET_IDLE / SET_PROTOCOL 같은 컨트롤 전송을 아직 쓰고 있어서, 컨트롤 슬롯이
 *   하나뿐인 usbh 가 우리 요청을 그냥 거절한다(false). 재시도가 없으니 이름은
 *   영영 안 온다 — 조용히 실패하는 종류다.
 *
 *   그래서 mount 때는 "받고 싶다" 는 표시만 하고, 실제 요청은 core1 루프에서
 *   50ms 마다 다시 던진다. 성공하면 표시를 지운다.
 */
#define PRODUCT_RETRY_MAX   40        /* 50ms x 40 = 2초쯤 */
#define PRODUCT_RETRY_US    50000

static void productDone(tuh_xfer_t *xfer)
{
  uint8_t daddr = (uint8_t)xfer->user_data;

  product_busy = false;

  if (daddr > CFG_TUH_DEVICE_MAX) return;
  if (xfer->result != XFER_RESULT_SUCCESS) return;   /* 남은 횟수만큼 다시 던진다 */

  /* [0] 전체 길이 [1] 0x03 [2..] UTF-16LE */
  {
    uint8_t  len = product_buf[0];
    uint8_t  n   = 0;

    if (len < 2 || len > sizeof(product_buf)) return;

    for (uint8_t i = 2; i + 1 < len && n < (USBH_PRODUCT_MAX - 1); i += 2)
    {
      uint16_t ch = (uint16_t)product_buf[i] | ((uint16_t)product_buf[i+1] << 8);

      /* ASCII 만 남긴다. 한글 이름은 여기서 물음표가 된다 */
      product_str[daddr][n++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    while (n > 0 && product_str[daddr][n-1] == ' ') n--;   /* 뒤 공백은 흔하다 */
    product_str[daddr][n] = 0;

    if (n > 0)
    {
      product_want[daddr] = 0;                  /* 받았다. 그만 던진다 */
      product_ok++;
    }
  }
}

static void productRequest(uint8_t daddr)
{
  if (daddr > CFG_TUH_DEVICE_MAX) return;
  if (product_str[daddr][0] != 0) return;       /* 이미 받았다 */

  product_want[daddr] = PRODUCT_RETRY_MAX;      /* 던지는 것은 usbhHidTask() 다 */
}

static void mouseFlush(uint8_t instance)
{
  if (mouse_is_hold[instance] != true) return;

  if (queue_try_add(&mouse_queue, &mouse_hold[instance]) == true)
  {
    mouse_is_hold[instance] = false;
  }
}

static void mousePush(const hid_mouse_event_t *p_event)
{
  uint8_t            i      = p_event->instance;
  hid_mouse_event_t *p_hold = &mouse_hold[i];

  mouseFlush(i);

  if (mouse_is_hold[i] != true)
  {
    if (queue_try_add(&mouse_queue, p_event) == true) return;

    *p_hold          = *p_event;
    mouse_is_hold[i] = true;
    return;
  }

  p_hold->buttons = p_event->buttons;
  p_hold->x       = hidMouseAdd(p_hold->x,     p_event->x);
  p_hold->y       = hidMouseAdd(p_hold->y,     p_event->y);
  p_hold->wheel   = hidMouseAdd(p_hold->wheel, p_event->wheel);
  p_hold->pan     = hidMouseAdd(p_hold->pan,   p_event->pan);
}

static void mouseSwitchTask(void)
{
  static uint32_t pre_time = 0;
  uint32_t        now      = time_us_32();

  for (uint8_t i=0; i<CFG_TUH_HID; i++)
  {
    if (mouse_is_busy[i] && (now - mouse_req_time[i]) >= MOUSE_SWITCH_TIMEOUT_US)
    {
      mouse_is_busy[i] = false;
    }
  }

  if ((now - mount_time) < MOUSE_SWITCH_QUIET_US) return;
  if ((now - pre_time)   < MOUSE_SWITCH_RETRY_US) return;
  pre_time = now;

  for (uint8_t i=0; i<CFG_TUH_HID; i++)
  {
    if (mouse_want[i] == 0 || mouse_is_busy[i]) continue;

    // 답이 요청 함수 안에서 바로 올 수도 있으니 먼저 세운다.
    mouse_is_busy[i]  = true;
    mouse_req_time[i] = now;
    if (tuh_hid_set_protocol(hid_info[i].dev_addr, i, HID_PROTOCOL_REPORT) == true)
    {
      mouse_want[i]--;
    }
    else
    {
      mouse_is_busy[i] = false;              /* 컨트롤이 바쁘다. 다음 차례에 */
    }
    return;
  }
}

void tuh_hid_set_protocol_complete_cb(uint8_t dev_addr, uint8_t instance, uint8_t protocol)
{
  (void)dev_addr;

  if (instance >= CFG_TUH_HID) return;

  mouse_is_busy[instance] = false;
  if (protocol == HID_PROTOCOL_REPORT)
  {
    mouse_want[instance]           = 0;
    mouse_diag[instance].is_report = true;
  }
}

// core1 의 tuh_task() 뒤에서 부른다 (위 ★ 주석 참고).
void usbhHidTask(void)
{
  static uint32_t pre_time = 0;

  for (uint8_t i=0; i<CFG_TUH_HID; i++) mouseFlush(i);
  mouseSwitchTask();

  if (product_busy == true) return;
  if ((time_us_32() - pre_time) < PRODUCT_RETRY_US) return;
  pre_time = time_us_32();

  for (uint8_t d = 1; d <= CFG_TUH_DEVICE_MAX; d++)
  {
    if (product_want[d] == 0) continue;

    product_want[d]--;
    product_busy = true;
    product_try++;

    if (tuh_descriptor_get_product_string(d, 0x0409, product_buf,
                                          sizeof(product_buf),
                                          productDone, (uintptr_t)d) != true)
    {
      product_busy = false;                     /* 아직 바쁘다. 다음 차례에 */
    }
    return;                                     /* 한 번에 하나만 */
  }
}

void usbhHidGetProductStat(uint32_t *p_try, uint32_t *p_ok)
{
  if (p_try != NULL) *p_try = product_try;
  if (p_ok  != NULL) *p_ok  = product_ok;
}

bool usbhHidGetProduct(uint8_t dev_addr, char *p_str, uint8_t length)
{
  if (dev_addr > CFG_TUH_DEVICE_MAX) return false;
  if (product_str[dev_addr][0] == 0) return false;

  strncpy(p_str, product_str[dev_addr], length - 1);
  p_str[length - 1] = 0;
  return true;
}




bool usbhHidInit(void)
{
  memset(hid_info, 0, sizeof(hid_info));
  memset(product_str, 0, sizeof(product_str));
  memset(product_want, 0, sizeof(product_want));

  memset(mouse_hold, 0, sizeof(mouse_hold));
  memset(mouse_is_hold, 0, sizeof(mouse_is_hold));
  memset(mouse_buttons, 0, sizeof(mouse_buttons));
  memset(mouse_diag, 0, sizeof(mouse_diag));
  memset(mouse_want, 0, sizeof(mouse_want));
  memset(mouse_is_busy, 0, sizeof(mouse_is_busy));

  queue_init(&report_queue, sizeof(usbh_hid_report_t), USBH_HID_QUEUE_MAX);
  queue_init(&mouse_queue, sizeof(hid_mouse_event_t), USBH_MOUSE_QUEUE_MAX);

  is_init = true;
  return true;
}

bool usbhHidIsConnected(void)
{
  for (int i=0; i<CFG_TUH_HID; i++)
  {
    if (hid_info[i].is_connect) return true;
  }
  return false;
}

bool usbhHidGetInfo(uint8_t index, usbh_hid_info_t *p_info)
{
  if (index >= CFG_TUH_HID) return false;

  *p_info = hid_info[index];
  return true;
}

bool usbhHidGetReport(usbh_hid_report_t *p_report)
{
  if (is_init != true) return false;

  return queue_try_remove(&report_queue, p_report);
}

bool usbhHidGetMouse(hid_mouse_event_t *p_event)
{
  if (is_init != true) return false;

  return queue_try_remove(&mouse_queue, p_event);
}

// ★ core1 이 쓰는 중에 읽을 수 있다. 진단용이라 그대로 둔다 —
//   마지막 리포트 한 줄이 섞여 보일 수는 있어도 동작에는 영향이 없다.
bool usbhHidGetMouseDiag(uint8_t index, usbh_mouse_diag_t *p_diag)
{
  if (index >= CFG_TUH_HID) return false;
  if (hid_info[index].is_mouse != true) return false;

  *p_diag = mouse_diag[index];
  return true;
}

uint8_t usbhHidGetLastReport(uint8_t index, uint8_t *p_data, uint32_t *p_count)
{
  if (index >= CFG_TUH_HID) return 0;

  *p_count = other_count[index];
  memcpy(p_data, other_raw[index], other_len[index]);
  return other_len[index];
}

uint32_t usbhHidGetRxCount(void)
{
  return rx_count;
}

uint32_t usbhHidGetDropCount(void)
{
  return drop_count;
}


//-- TinyUSB host 콜백. 전부 core1 에서 불린다.
//

static void mouseClear(uint8_t instance)
{
  memset(&mouse_diag[instance], 0, sizeof(usbh_mouse_diag_t));
  other_len[instance]     = 0;
  other_count[instance]   = 0;
  mouse_is_hold[instance] = false;
  mouse_buttons[instance] = 0;
  mouse_want[instance]    = 0;
  mouse_is_busy[instance] = false;
}

static void mouseMount(uint8_t instance, const uint8_t *p_desc, uint16_t len)
{
  usbh_mouse_diag_t *p_diag   = &mouse_diag[instance];
  uint8_t            protocol = hid_info[instance].itf_protocol;

  mouseClear(instance);

  if (protocol == HID_ITF_PROTOCOL_KEYBOARD) return;

  hidMouseParse(&p_diag->layout, p_desc, len);

  if (p_diag->layout.is_valid != true && protocol != HID_ITF_PROTOCOL_MOUSE) return;

  if (p_desc != NULL)
  {
    p_diag->desc_len = len;
    memcpy(p_diag->desc, p_desc, (len < USBH_HID_DESC_MAX) ? len : USBH_HID_DESC_MAX);
  }

  if (protocol != HID_ITF_PROTOCOL_MOUSE)
  {
    p_diag->is_report = true;                 // boot 모드가 아예 없는 인터페이스다
  }
  else if (p_diag->layout.is_valid == true)
  {
    mouse_want[instance] = MOUSE_SWITCH_RETRY_MAX;
  }

  hid_info[instance].is_mouse = true;
}

// 마우스 리포트면 풀어서 마우스 큐에 넣고 true.
static bool mouseReceive(uint8_t instance, const uint8_t *p_data, uint8_t len)
{
  usbh_mouse_diag_t *p_diag = &mouse_diag[instance];
  hid_mouse_event_t  event  = {0, };
  bool               ret;

  if (hid_info[instance].is_mouse != true) return false;

  p_diag->rx_count++;
  p_diag->raw_len = len;
  memcpy(p_diag->raw, p_data, len);

  // ★ 전환하는 중에 온 리포트는 어느 모양인지 알 수 없다. 버린다.
  //   리포트 ID 를 버튼으로 잘못 읽으면 클릭이 튄다.
  if (mouse_is_busy[instance]) return true;

  // 전환을 끝내 안 받아 준 장치는 처음부터 report 모드였을 수 있다. 모양으로 가린다.
  if (p_diag->is_report != true && mouse_want[instance] == 0 &&
      hidMouseIsMatch(&p_diag->layout, p_data, len) == true)
  {
    p_diag->is_report = true;
  }

  event.instance = instance;
  event.buttons  = mouse_buttons[instance];

  ret = p_diag->is_report ? hidMouseDecode(&p_diag->layout, p_data, len, &event)
                          : hidMouseDecodeBoot(p_data, len, &event);

  if (p_diag->is_report) p_diag->button_seen |= hidMouseGetRawButtons(&p_diag->layout, p_data, len);

  // 같은 인터페이스에 미디어키가 얹혀 오는 장치가 있다. 그건 남에게 넘긴다.
  if (ret != true) return false;

  mouse_buttons[instance] = event.buttons;
  mousePush(&event);
  return true;
}

void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance,
                      uint8_t const *desc_report, uint16_t desc_len)
{
  if (instance >= CFG_TUH_HID) return;

  hid_info[instance].is_connect   = true;
  hid_info[instance].dev_addr     = dev_addr;
  hid_info[instance].instance     = instance;
  hid_info[instance].itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

  tuh_vid_pid_get(dev_addr, &hid_info[instance].vid, &hid_info[instance].pid);

  /* 이름은 따로 물어봐야 한다. 비동기다 (위 주석 참고) */
  productRequest(dev_addr);

  /*
   * ★ 미디어키를 받으려면 여기서 리포트 디스크립터를 봐야 한다.
   *
   *   볼륨 · 재생 키는 키보드 인터페이스가 아니라 Consumer 페이지(0x0C)를 쓰는
   *   별도 인터페이스로 온다. 그쪽 bInterfaceProtocol 은 NONE 이라
   *   프로토콜만으로는 마우스와 구별되지 않는다.
   *
   *   report_id 가 0 이 아니면 리포트 첫 바이트가 ID 다 — 값을 꺼낼 때 건너뛴다.
   */
  {
    tuh_hid_report_info_t info[4];
    uint8_t              n;

    n = tuh_hid_parse_report_descriptor(info, 4, desc_report, desc_len);

    for (uint8_t i=0; i<n; i++)
    {
      if (info[i].usage_page == HID_USAGE_PAGE_CONSUMER)
      {
        hid_info[instance].is_consumer = true;
        hid_info[instance].report_id   = info[i].report_id;
        hid_info[instance].usage_page  = info[i].usage_page;
        break;
      }
      if (i == 0)
      {
        hid_info[instance].report_id  = info[i].report_id;
        hid_info[instance].usage_page = info[i].usage_page;
      }
    }
  }

  mount_time = time_us_32();
  mouseMount(instance, desc_report, desc_len);

  // 리포트를 계속 받으려면 매번 다시 요청해야 한다.
  tuh_hid_receive_report(dev_addr, instance);
}

void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance)
{
  if (instance >= CFG_TUH_HID) return;

  memset(&hid_info[instance], 0, sizeof(usbh_hid_info_t));
  mouseClear(instance);

  /* 그 장치의 마지막 인터페이스가 빠질 때만 이름을 지운다.
     한 키보드가 인터페이스를 여럿 낸다 (키보드 + 컨슈머 등) */
  if (dev_addr <= CFG_TUH_DEVICE_MAX)
  {
    for (int i=0; i<CFG_TUH_HID; i++)
      if (hid_info[i].is_connect && hid_info[i].dev_addr == dev_addr) return;

    product_str[dev_addr][0] = 0;
    product_want[dev_addr]   = 0;
  }
}

void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance,
                                uint8_t const *report, uint16_t len)
{
  usbh_hid_report_t item;

  if (len > USBH_HID_REPORT_MAX) len = USBH_HID_REPORT_MAX;

  if (instance < CFG_TUH_HID && mouseReceive(instance, report, (uint8_t)len) == true)
  {
    rx_count++;
    tuh_hid_receive_report(dev_addr, instance);
    return;
  }

  if (instance < CFG_TUH_HID)
  {
    other_count[instance]++;
    // 첫 바이트는 리포트 ID 일 수 있어서 빼고 본다. 한 바이트짜리는 그대로 본다.
    for (int i=(len > 1) ? 1 : 0; i<len; i++)
    {
      if (report[i] == 0) continue;
      memcpy(other_raw[instance], report, len);
      other_len[instance] = (uint8_t)len;
      break;
    }
  }

  item.dev_addr = dev_addr;
  item.instance = instance;
  item.protocol = (instance < CFG_TUH_HID) ? hid_info[instance].itf_protocol : 0;
  item.is_consumer = (instance < CFG_TUH_HID) ? hid_info[instance].is_consumer : false;
  item.report_id   = (instance < CFG_TUH_HID) ? hid_info[instance].report_id   : 0;
  item.len      = (uint8_t)len;
  memcpy(item.data, report, len);

  rx_count++;

  // core0 이 안 가져가면 버린다. 여기서 막히면 USB 타이밍이 깨진다.
  if (queue_try_add(&report_queue, &item) != true)
  {
    drop_count++;
  }

  // 다음 리포트 요청. 이걸 빼먹으면 한 번만 받고 끝난다.
  tuh_hid_receive_report(dev_addr, instance);
}

#endif
