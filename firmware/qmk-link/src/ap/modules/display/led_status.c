#include "led_status.h"
#include "usbd_hid.h"
#include "link_cfg.h"
#include "qmk/qmk.h"
#include "tusb.h"


// 보드에 LED 가 WS2812 하나뿐이라 색과 주기로 상태를 표시한다.
//
//   소등             PC 가 잠들었다 (USB suspend)
//   빨강 빠른 점멸   PC 미연결
//   주황 느린 점멸   PC 는 붙었는데 키보드가 없다
//   계속 켜짐        정상. 색은 지금 레이어다 (웹에서 바꾼다. 기본 0 = 초록)
//   보라 계속 켜짐   정상 + 레이어 0 + CapsLock 켜짐
//   흰색 짧게        키가 눌렸다 (최우선)
//
// 위 색은 기본값이다. 소등을 뺀 다섯은 웹에서 색 · 밝기를 바꾸고 하나씩 끌 수
// 있다 (link_cfg.h 의 LINK_LED_* · LINK_ITEM_*).
// 끈 표시는 그 자리가 꺼진 채로 있다. 다 끄면 LED 가 아예 안 켜진다.
//
// 설정의 색은 전부 0~255 의 "무슨 색인가" 다. 밝기는 ledScale() 이 한 번에 곱한다.
// WS2812 는 값이 조금만 커도 눈이 아파서 100% 도 LED_LEVEL_MAX 까지만 쓴다.

#define LED_KEY_FLASH_MS    30
#define LED_LEVEL_MAX       64


typedef struct
{
  uint16_t period_ms;
  uint16_t on_ms;
} led_pattern_t;


static const led_pattern_t led_pattern[LED_ST_MAX] =
    {
        // ★ PC 가 자면 끈다. 서스펜드 중에는 전류를 줄여야 하고,
        //   책상 위에서 혼자 빛나는 것도 거슬린다.
        [LED_ST_SUSPEND] = { 1000, 1000 },
        [LED_ST_NO_PC ] = {  400,  200 },
        [LED_ST_NO_KBD] = { 1000,  500 },
        // on_ms 가 period_ms 이상이면 계속 켜진다.
        [LED_ST_READY ] = { 1000, 1000 },
    };

static uint32_t key_time  = 0;
static bool     key_valid = false;
static uint32_t color_pre = 0xFFFFFFFF;




// 색에 밝기를 곱해 WS2812 값으로 만든다.
//
// ★ 밝기는 제곱으로 준다. 눈은 어두운 쪽에 민감해서 그대로 곱하면
//   슬라이더 아래쪽 몇 칸에서 다 변하고 나머지는 차이가 안 보인다.
//
//   전체 밝기와 표시별 밝기를 곱한 뒤에 제곱한다.
static uint32_t ledScale(uint8_t item, const uint8_t *p_rgb)
{
  const link_cfg_t *p_cfg  = linkCfgGet();
  uint64_t          bright = (uint32_t)p_cfg->bright * p_cfg->item_bright[item];   // 0~10000
  uint8_t           out[3];
  uint8_t           top = 0;

  for (int i=0; i<3; i++)
  {
    out[i] = (uint8_t)((p_rgb[i] * LED_LEVEL_MAX * bright * bright + 12750000000ULL) / 25500000000ULL);
    if (p_rgb[i] > p_rgb[top]) top = i;
  }

  // 켜 두었는데 너무 어두워 0 으로 깎였으면 가장 센 색 하나는 남긴다.
  if (bright > 0 && p_rgb[top] > 0 && out[top] == 0) out[top] = 1;

  return WS2812_RGB(out[0], out[1], out[2]);
}

bool ledStatusInit(void)
{
  color_pre = 0xFFFFFFFF;
  return true;
}

led_status_t ledStatusGet(void)
{
#ifdef _USE_HW_USB
  // 서스펜드가 최우선이다. 자는 PC 옆에서 깜빡이지 않는다.
  if (tud_suspended() == true)
  {
    return LED_ST_SUSPEND;
  }

  if (usbIsConnect() != true)
  {
    return LED_ST_NO_PC;
  }
#endif

#ifdef _USE_HW_USBH
  if (usbhHidIsConnected() != true)
  {
    return LED_ST_NO_KBD;
  }
#endif

  return LED_ST_READY;
}

void ledStatusKeyEvent(void)
{
  key_time  = millis();
  key_valid = true;
}

void ledStatusUpdate(void)
{
  uint32_t now    = millis();
  uint8_t  led_on = linkCfgGetLedOn();
  uint32_t color;

  // 서스펜드 중에는 키 반짝임도 하지 않는다.
  if (key_valid == true && (now - key_time) < LED_KEY_FLASH_MS &&
      (led_on & LINK_LED_KEY) != 0 &&
      ledStatusGet() != LED_ST_SUSPEND)
  {
    color = ledScale(LINK_ITEM_KEY, linkCfgGet()->item_rgb[LINK_ITEM_KEY - 1]);
  }
  else
  {
    led_status_t         status    = ledStatusGet();
    const led_pattern_t *p_pattern = &led_pattern[status];
    uint32_t             on_color  = 0;      // 끈 표시는 0 인 채로 남는다

    key_valid = false;

    switch (status)
    {
      case LED_ST_READY:
      {
        uint8_t layer = qmkGetLayer();

        if ((led_on & LINK_LED_LAYER) != 0 && layer < LINK_CFG_LAYER_MAX)
          on_color = ledScale(LINK_ITEM_LAYER, linkCfgGet()->layer_rgb[layer]);

#ifdef _USE_HW_USB
        // CapsLock 은 호스트가 SET_REPORT 로 알려준다 (usbd_hid.c).
        //
        // 레이어 0 에서만 색을 바꾼다. 다른 레이어에서는 레이어 색이 이긴다 —
        // 안 그러면 지금 레이어를 알 수 없다. 레이어 색을 꺼 뒀으면 가릴 것이
        // 없으므로 어느 레이어에서나 보여 준다.
        if ((led_on & LINK_LED_CAPS) != 0 &&
            (layer == 0 || (led_on & LINK_LED_LAYER) == 0) &&
            (usbdHidGetLed() & KEYBOARD_LED_CAPSLOCK))
        {
          on_color = ledScale(LINK_ITEM_CAPS, linkCfgGet()->item_rgb[LINK_ITEM_CAPS - 1]);
        }
#endif
        break;
      }

      case LED_ST_NO_PC:
        if ((led_on & LINK_LED_NO_PC) != 0)
          on_color = ledScale(LINK_ITEM_NO_PC, linkCfgGet()->item_rgb[LINK_ITEM_NO_PC - 1]);
        break;

      case LED_ST_NO_KBD:
        if ((led_on & LINK_LED_NO_KBD) != 0)
          on_color = ledScale(LINK_ITEM_NO_KBD, linkCfgGet()->item_rgb[LINK_ITEM_NO_KBD - 1]);
        break;

      default:
        break;
    }

    // now 를 주기로 나눈 나머지를 쓰면 상태 변수 없이 패턴이 돈다.
    color = ((now % p_pattern->period_ms) < p_pattern->on_ms) ? on_color : 0;
  }

  if (color != color_pre)
  {
    color_pre = color;
    ws2812SetColor(0, color);
    ws2812Refresh();
  }
}
