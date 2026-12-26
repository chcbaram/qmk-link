#include "link_mouse.h"

#ifdef _USE_HW_USBH
#include "usbd_hid.h"


/*
 * ★ 이동은 모았다가 보내고, 버튼은 순서를 지킨다.
 *
 *   PC 로 나가는 큐(IF1)는 미디어키 · NKRO 와 같이 쓴다. 마우스 리포트를 오는
 *   대로 다 넣으면 큐가 차서 커서가 늦게 따라오고 미디어키도 밀린다.
 *   그래서 큐가 빌 때만 넣고, 그동안의 이동은 더해 둔다.
 *
 *   버튼이 바뀌는 순간은 다르다. 누르기 전의 이동과 누른 뒤의 이동이 섞이면
 *   엉뚱한 자리를 누른다. 그때까지 모은 것을 먼저 내보낸다.
 */
static uint8_t src_buttons[CFG_TUH_HID];    // 마우스별. 여러 대면 OR 로 합친다
static uint8_t cur_buttons = 0;
static bool    is_dirty    = false;         // 보낼 것이 있다

static int32_t acc_x     = 0;
static int32_t acc_y     = 0;
static int32_t acc_wheel = 0;
static int32_t acc_pan   = 0;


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
  int32_t x     = takeStep(&acc_x,     INT16_MAX);
  int32_t y     = takeStep(&acc_y,     INT16_MAX);
  int32_t wheel = takeStep(&acc_wheel, 127);
  int32_t pan   = takeStep(&acc_pan,   127);

  usbdHidSendMouse(cur_buttons, (int16_t)x, (int16_t)y, (int8_t)wheel, (int8_t)pan);

  is_dirty = (acc_x != 0 || acc_y != 0 || acc_wheel != 0 || acc_pan != 0);
}

static void setButtons(uint8_t instance, uint8_t buttons)
{
  uint8_t next = 0;

  src_buttons[instance] = buttons;
  for (int i=0; i<CFG_TUH_HID; i++) next |= src_buttons[i];

  if (next == cur_buttons) return;

  if (is_dirty) sendStep();                 // 바뀌기 전 상태를 먼저 내보낸다
  cur_buttons = next;
  is_dirty    = true;
}

void linkMouseUpdate(void)
{
  hid_mouse_event_t     event;
  usbd_hid_kbd_stat_t   dev;
  usbd_hid_extra_stat_t extra;

  while (usbhHidGetMouse(&event) == true)
  {
    if (event.instance >= CFG_TUH_HID) continue;

    setButtons(event.instance, event.buttons);

    acc_x     += event.x;
    acc_y     += event.y;
    acc_wheel += event.wheel;
    acc_pan   += event.pan;
    if (event.x != 0 || event.y != 0 || event.wheel != 0 || event.pan != 0) is_dirty = true;
  }

  // ★ 빠진 마우스가 누르고 있던 버튼을 뗀다. 큐를 비운 **다음**이어야 한다 —
  //   빠지기 직전의 누름이 아직 큐에 있을 수 있다.
  for (int i=0; i<CFG_TUH_HID; i++)
  {
    usbh_hid_info_t info;

    if (src_buttons[i] == 0) continue;
    if (usbhHidGetInfo(i, &info) == true && info.is_connect == true) continue;

    setButtons(i, 0);
  }

  if (is_dirty != true) return;

  // PC 가 자거나 없으면 이동은 버린다. 깨어날 때 커서가 튀면 안 된다.
  usbdHidGetKbdStat(&dev);
  if (dev.is_mount != true || dev.is_susp == true)
  {
    acc_x = acc_y = acc_wheel = acc_pan = 0;
    return;
  }

  usbdHidGetExtraStat(&extra);
  if (extra.depth == 0) sendStep();
}

#else

void linkMouseUpdate(void)
{
}

#endif
