#include "link_mouse.h"

#ifdef _USE_HW_USBH
#include "link.h"
#include "link_cfg.h"
#include "led_status.h"
#include "usbd_hid.h"
#include "qmk/qmk.h"
#include <stdlib.h>


/*
 * ★ 매트릭스 자리를 QMK 의 마우스 키코드 값과 같게 뒀다.
 *
 *   기본 키맵은 "좌표 = 키코드" 다 (keymap.c 의 ROW). 그래서 0xD1 자리에는
 *   처음부터 0x00D1 = MS_BTN1 이 들어 있다. 이미 쓰던 보드의 키맵도 그렇다 —
 *   키맵을 초기화하지 않아도 마우스가 평소대로 동작한다.
 *
 * ★ 이동은 모았다가 보내고, 버튼은 순서를 지킨다.
 *
 *   PC 로 나가는 큐(IF1)는 미디어키 · NKRO 와 같이 쓴다. 마우스 리포트를 오는
 *   대로 다 넣으면 큐가 차서 커서가 늦게 따라오고 미디어키도 밀린다.
 *   그래서 큐가 빌 때만 넣고, 그동안의 이동은 더해 둔다.
 *
 *   버튼이 바뀌는 순간은 다르다. 누르기 전의 이동과 누른 뒤의 이동이 섞이면
 *   엉뚱한 자리를 누른다. 그때까지 모은 것을 먼저 내보내고, QMK 가 매트릭스를
 *   읽어 갈 때까지 다음 리포트를 꺼내지 않는다. 안 기다리면 빠른 누름 · 뗌이
 *   한 번의 스캔 안에서 상쇄되어 클릭이 통째로 사라진다.
 */
#define WHEEL_SOURCE      (LINK_SOURCE_MAX - 2)   /* 끝칸은 key sim 이 쓴다 */

_Static_assert(LINK_SOURCE_MAX >= CFG_TUH_HID + 2, "LINK_SOURCE_MAX 를 늘려야 한다");

// 휠을 키로 바꿨을 때.
//
// ★ 바로 떼면 안 된다. 볼륨 같은 키를 1ms 만에 떼면 놓치는 프로그램이 있다.
// ★ 많이 쌓지 않는다. 무한 휠을 휙 돌리면 수백 칸이 온다. 다 누르면 손을 뗀
//   뒤에도 한참 볼륨이 올라간다.
#define WHEEL_TAP_MS      8
#define WHEEL_GAP_MS      4
#define WHEEL_PEND_MAX    8

enum { WHEEL_UP, WHEEL_DOWN, WHEEL_LEFT, WHEEL_RIGHT, WHEEL_DIR_MAX };

static uint8_t src_buttons[CFG_TUH_HID];    // 마우스별. 여러 대면 OR 로 합친다
static uint8_t cur_buttons = 0;             // 패스스루일 때만 PC 로 나간다
static bool    is_dirty    = false;         // 보낼 것이 있다
static bool    is_qmk      = false;         // 버튼 · 휠이 QMK 를 타는가
static bool    is_wait     = false;         // 버튼을 넣고 QMK 가 읽기를 기다린다

static int32_t acc_x     = 0;
static int32_t acc_y     = 0;
static int32_t acc_wheel = 0;
static int32_t acc_pan   = 0;

#define MUTE_MS           1000

static uint8_t  state_count[LINK_MOUSE_COUNT_MAX];
static uint8_t  raw_buttons[CFG_TUH_HID];   // 마우스가 보낸 그대로. src_buttons 는 막고 난 것이다
static uint8_t  mute_mask[CFG_TUH_HID];     // 막는 동안 눌러서, 뗄 때까지 안 내보낼 버튼
static bool     is_mute   = false;
static uint32_t mute_time = 0;

static uint8_t  wheel_pend[WHEEL_DIR_MAX];
static bool     wheel_is_down = false;
static uint8_t  wheel_dir     = 0;
static uint32_t wheel_time    = 0;


/*
 * 드래그 스크롤 — 몇 카운트를 움직이면 휠 한 칸인가. 속도 1 ~ 9.
 *
 * 1000 DPI 마우스를 1인치 움직이면 1000 카운트다. 가운데(5)가 25칸쯤 된다.
 * 한 단계마다 약 1.4배라 두 단계면 두 배다.
 */
static const uint8_t drag_div[LINK_CFG_DRAG_SPEED_MAX] = { 160, 112, 80, 56, 40, 28, 20, 14, 10 };

static bool     drag_hold   = false;
static bool     drag_toggle = false;
static int32_t  drag_x      = 0;            // 아직 한 칸이 안 된 나머지
static int32_t  drag_y      = 0;


// 한 리포트에 담길 만큼 떼어낸다. 나머지는 다음에 간다.
static int32_t takeStep(int32_t *p_acc, int32_t max)
{
  int32_t step = *p_acc;

  if (step >  max) step =  max;
  if (step < -max) step = -max;
  *p_acc -= step;
  return step;
}

static void sendStep(void)
{
  int32_t x       = takeStep(&acc_x,     INT16_MAX);
  int32_t y       = takeStep(&acc_y,     INT16_MAX);
  int32_t wheel   = takeStep(&acc_wheel, 127);
  int32_t pan     = takeStep(&acc_pan,   127);
  uint8_t buttons = is_qmk ? usbdHidGetMouseButtons() : cur_buttons;

  usbdHidSendMouse(buttons, (int16_t)x, (int16_t)y, (int8_t)wheel, (int8_t)pan);

  is_dirty = (acc_x != 0 || acc_y != 0 || acc_wheel != 0 || acc_pan != 0);
}

static void setButtons(uint8_t instance, uint8_t buttons)
{
  uint8_t diff = src_buttons[instance] ^ buttons;
  uint8_t next = 0;

  if (diff == 0) return;

  if (buttons & diff) ledStatusKeyEvent();
  if (is_dirty) sendStep();                 // 바뀌기 전 상태를 먼저 내보낸다

  src_buttons[instance] = buttons;
  for (int i=0; i<CFG_TUH_HID; i++) next |= src_buttons[i];

  if (is_qmk == true)
  {
    for (int i=0; i<8; i++)
    {
      if (diff & (1<<i)) linkSetUsage(instance, LINK_USAGE_MOUSE_BTN + i, buttons & (1<<i));
    }
    is_wait = true;
  }
  else if (next != cur_buttons)
  {
    is_dirty = true;
  }
  cur_buttons = next;
}

/*
 * 마우스가 보낸 버튼을 기록하고, 막는 중이면 새로 누른 것을 걸러낸다.
 *
 * ★ 막는 동안 누른 버튼은 풀린 뒤에도 **뗄 때까지** 안 내보낸다.
 *   안 그러면 풀리는 순간 누르고 있던 버튼이 새 클릭으로 들어간다.
 * ★ 막기 전부터 누르던 버튼은 그대로 둔다. 뗌이 PC 로 가야 한다.
 */
static void updateButtons(uint8_t instance, uint8_t buttons)
{
  uint8_t down = buttons & ~raw_buttons[instance];

  for (int i=0; i<8; i++)
  {
    if (down & (1<<i)) state_count[i]++;
  }
  raw_buttons[instance] = buttons;

  mute_mask[instance] &= buttons;
  if (is_mute) mute_mask[instance] |= down;

  setButtons(instance, buttons & ~mute_mask[instance]);
}

// 휠 한 방향을 count 칸 굴렸다.
static void addWheel(uint8_t dir, int32_t count)
{
  uint16_t keycode = LINK_USAGE_MOUSE_WHEEL + dir;

  if (count <= 0) return;

  state_count[8 + dir] += (uint8_t)count;
  if (is_mute) return;
  if (is_qmk == true) keycode = qmkGetKeycode(LINK_USAGE_MOUSE_WHEEL + dir);

  // ★ 휠 -> 휠이면 키를 거치지 않는다. 칸 수가 그대로 가야 빠르게 굴려도
  //   안 밀린다. 위아래를 서로 바꿔 두면 스크롤 방향 뒤집기가 된다.
  switch (keycode)
  {
    case LINK_USAGE_MOUSE_WHEEL + WHEEL_UP:    acc_wheel += count; is_dirty = true; return;
    case LINK_USAGE_MOUSE_WHEEL + WHEEL_DOWN:  acc_wheel -= count; is_dirty = true; return;
    case LINK_USAGE_MOUSE_WHEEL + WHEEL_LEFT:  acc_pan   -= count; is_dirty = true; return;
    case LINK_USAGE_MOUSE_WHEEL + WHEEL_RIGHT: acc_pan   += count; is_dirty = true; return;
    default: break;
  }

  wheel_pend[dir ^ 1] = 0;                  // 거꾸로 돌리면 밀린 것은 잊는다
  count += wheel_pend[dir];
  wheel_pend[dir] = (count > WHEEL_PEND_MAX) ? WHEEL_PEND_MAX : (uint8_t)count;
}

static void wheelTask(void)
{
  uint32_t elapsed = millis() - wheel_time;

  if (linkIsChanged() == true) return;      // 앞엣것을 QMK 가 아직 안 읽었다

  if (wheel_is_down == true)
  {
    if (elapsed < WHEEL_TAP_MS) return;

    linkSetUsage(WHEEL_SOURCE, LINK_USAGE_MOUSE_WHEEL + wheel_dir, false);
    wheel_is_down = false;
    wheel_time    = millis();
    return;
  }

  if (elapsed < WHEEL_GAP_MS) return;

  for (uint8_t dir=0; dir<WHEEL_DIR_MAX; dir++)
  {
    if (wheel_pend[dir] == 0) continue;

    wheel_pend[dir]--;
    wheel_dir     = dir;
    wheel_is_down = true;
    wheel_time    = millis();
    linkSetUsage(WHEEL_SOURCE, LINK_USAGE_MOUSE_WHEEL + dir, true);
    return;
  }
}

// 패스스루를 켜고 끌 때. 눌려 있던 것은 qmkSetPassthrough() 가 PC 쪽에서 뗀다.
static void modeUpdate(void)
{
  bool next = (qmkIsOn() == true && qmkIsPassthrough() == false);

  if (next == is_qmk) return;

  for (int i=0; i<CFG_TUH_HID; i++)
  {
    if (src_buttons[i] != 0) linkClearInstance(i);
    src_buttons[i] = 0;
  }
  linkClearInstance(WHEEL_SOURCE);
  memset(wheel_pend, 0, sizeof(wheel_pend));

  wheel_is_down = false;
  cur_buttons   = 0;
  is_wait       = false;
  is_qmk        = next;
  linkMouseDragClear();
}

void linkMouseDragClear(void)
{
  drag_hold   = false;
  drag_toggle = false;
}

bool linkMouseIsDrag(void)
{
  return drag_hold || drag_toggle;
}

void linkMouseDragKey(uint8_t key, bool pressed)
{
  bool pre = linkMouseIsDrag();

  // ★ 토글로 켜 둔 것은 "누르는 동안" 키로도 끌 수 있다. 토글 키를 넣은
  //   레이어를 벗어나면 끌 길이 없어 커서가 안 움직이는 채로 남는다.
  if (key == LINK_KEY_DRAG_HOLD)
  {
    drag_hold = pressed;
    if (pressed) drag_toggle = false;
  }
  if (key == LINK_KEY_DRAG_TOGGLE && pressed) drag_toggle = !drag_toggle;

  if (linkMouseIsDrag() != pre)
  {
    drag_x = 0;
    drag_y = 0;
  }
}

/*
 * 이동을 휠로 바꾼다.
 *
 * ★ 한 축이 한 칸을 채우면 다른 축의 나머지를 버린다.
 *   손으로 똑바로 내리기는 어렵다. 안 버리면 옆으로 조금씩 샌 것이 쌓여서
 *   세로로만 굴리는데 화면이 가끔 옆으로 튄다.
 */
static void addDrag(int32_t x, int32_t y)
{
  const link_cfg_t *p_cfg = linkCfgGet();
  int32_t           div   = drag_div[linkCfgGetDragSpeed() - 1];
  int32_t           step_x;
  int32_t           step_y;

  if (p_cfg->drag_flag & LINK_DRAG_NO_PAN) x = 0;

  drag_x += x;
  drag_y += y;
  step_x  = drag_x / div;
  step_y  = drag_y / div;
  if (step_x == 0 && step_y == 0) return;

  if (abs(drag_y) >= abs(drag_x))
  {
    drag_y -= step_y * div;
    drag_x  = 0;
    step_x  = 0;
  }
  else
  {
    drag_x -= step_x * div;
    drag_y  = 0;
    step_y  = 0;
  }

  if (p_cfg->drag_flag & LINK_DRAG_INVERT)
  {
    step_x = -step_x;
    step_y = -step_y;
  }

  // 아래로 움직이면 휠도 아래로. 휠은 위가 +, 이동은 아래가 + 다.
  acc_wheel -= step_y;
  acc_pan   += step_x;
  is_dirty   = true;
}

static void readMouse(void)
{
  hid_mouse_event_t event;

  while (usbhHidGetMouse(&event) == true)
  {
    if (event.instance >= CFG_TUH_HID) continue;

    updateButtons(event.instance, event.buttons);

    // 확인 모드에서는 커서가 움직여야 한다. 휠이 막혀 있기도 하다.
    if (linkMouseIsDrag() == true && is_mute != true)
    {
      addDrag(event.x, event.y);
    }
    else if (event.x != 0 || event.y != 0)
    {
      acc_x += event.x;
      acc_y += event.y;
      is_dirty = true;
    }

    addWheel(WHEEL_UP,     event.wheel);
    addWheel(WHEEL_DOWN,  -event.wheel);
    addWheel(WHEEL_LEFT,  -event.pan);
    addWheel(WHEEL_RIGHT,  event.pan);

    if (is_wait == true) return;
  }

  // ★ 빠진 마우스가 누르고 있던 버튼을 뗀다. 큐를 비운 **다음**이어야 한다 —
  //   빠지기 직전의 누름이 아직 큐에 있을 수 있다.
  for (int i=0; i<CFG_TUH_HID; i++)
  {
    usbh_hid_info_t info;

    if (raw_buttons[i] == 0 && src_buttons[i] == 0) continue;
    if (usbhHidGetInfo(i, &info) == true && info.is_connect == true) continue;

    updateButtons(i, 0);
  }
}

void linkMouseGetState(uint8_t *p_buttons, uint8_t *p_count)
{
  *p_buttons = 0;
  for (int i=0; i<CFG_TUH_HID; i++) *p_buttons |= raw_buttons[i];
  memcpy(p_count, state_count, sizeof(state_count));
}

void linkMouseMute(bool enable)
{
  is_mute   = enable;
  mute_time = millis();
}

void linkMouseUpdate(void)
{
  usbd_hid_kbd_stat_t   dev;
  usbd_hid_extra_stat_t extra;

  if (is_mute && millis() - mute_time >= MUTE_MS) is_mute = false;

  modeUpdate();

  // 넣은 버튼을 QMK 가 읽어 갈 때까지 이동도 멈춘다. 먼저 나가면 누르기 전
  // 상태로 움직인 것이 된다. 보통 한 루프다.
  if (is_wait == true && linkIsChanged() == true) return;
  is_wait = false;

  readMouse();
  if (is_wait == true) return;

  if (is_qmk == true) wheelTask();

  if (is_dirty != true) return;

  // PC 가 자거나 없으면 이동은 버린다. 깨어날 때 커서가 튀면 안 된다.
  usbdHidGetKbdStat(&dev);
  if (dev.is_mount != true || dev.is_susp == true)
  {
    acc_x = acc_y = acc_wheel = acc_pan = 0;
    if (is_qmk == true) is_dirty = false;   // 버튼은 QMK 가 따로 보낸다
    return;
  }

  usbdHidGetExtraStat(&extra);
  if (extra.depth == 0) sendStep();
}

#else

void linkMouseDragKey(uint8_t key, bool pressed)
{
  (void)key;
  (void)pressed;
}

void linkMouseDragClear(void)
{
}

bool linkMouseIsDrag(void)
{
  return false;
}

void linkMouseMute(bool enable)
{
  (void)enable;
}

void linkMouseGetState(uint8_t *p_buttons, uint8_t *p_count)
{
  *p_buttons = 0;
  memset(p_count, 0, LINK_MOUSE_COUNT_MAX);
}

void linkMouseUpdate(void)
{
}

#endif
