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
// 소등을 뺀 다섯은 웹에서 하나씩 끌 수 있다 (link_cfg.h 의 LINK_LED_*).
// 끈 표시는 그 자리가 꺼진 채로 있다. 다 끄면 LED 가 아예 안 켜진다.
//
// 아래 색은 전부 0~255 의 "무슨 색인가" 다. 밝기는 ledScale() 이 한 번에 곱한다.
// WS2812 는 값이 조금만 커도 눈이 아파서 100% 도 LED_LEVEL_MAX 까지만 쓴다.

#define LED_KEY_FLASH_MS    30
#define LED_LEVEL_MAX       64


typedef struct
{
  uint8_t  rgb[3];
  uint16_t period_ms;
  uint16_t on_ms;
} led_pattern_t;


static const led_pattern_t led_pattern[LED_ST_MAX] =
    {
        // ★ PC 가 자면 끈다. 서스펜드 중에는 전류를 줄여야 하고,
        //   책상 위에서 혼자 빛나는 것도 거슬린다.
        [LED_ST_SUSPEND] = { {  0,   0,   0}, 1000, 1000 },
        [LED_ST_NO_PC ] = { {255,   0,   0},  400,  200 },
        [LED_ST_NO_KBD] = { {255, 106,   0}, 1000,  500 },
        // on_ms 가 period_ms 이상이면 계속 켜진다. 색은 레이어 색이 대신한다.
        [LED_ST_READY ] = { {  0, 255,   0}, 1000, 1000 },
    };

static const uint8_t led_key_rgb[3]  = {255, 255, 255};

// CapsLock 이 켜져 있으면 레이어 0 의 색을 바꾼다.
// 다른 레이어에서는 레이어 색이 이긴다 — 안 그러면 지금 레이어를 알 수 없다.
// 레이어 색을 꺼 뒀으면 가릴 것이 없으므로 어느 레이어에서나 보여 준다.
// 호스트가 SET_REPORT 로 알려준다 (usbd_hid.c 의 tud_hid_set_report_cb).
static const uint8_t led_caps_rgb[3] = {255, 0, 255};
static const uint8_t led_off_rgb[3]  = {0, 0, 0};

static uint32_t key_time  = 0;
static bool     key_valid = false;
static uint32_t color_pre = 0xFFFFFFFF;




// 색에 밝기를 곱해 WS2812 값으로 만든다.
//
// ★ 밝기는 제곱으로 준다. 눈은 어두운 쪽에 민감해서 그대로 곱하면
//   슬라이더 아래쪽 몇 칸에서 다 변하고 나머지는 차이가 안 보인다.
static uint32_t ledScale(const uint8_t *p_rgb)
{
  uint32_t bright = linkCfgGet()->bright;
  uint32_t level  = (LED_LEVEL_MAX * bright * bright + 5000) / 10000;
  uint32_t out[3];

  if (bright > 0 && level == 0) level = 1;

  for (int i=0; i<3; i++) out[i] = (p_rgb[i] * level + 127) / 255;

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
    color = ledScale(led_key_rgb);
  }
  else
  {
    led_status_t         status    = ledStatusGet();
    const led_pattern_t *p_pattern = &led_pattern[status];
    const uint8_t       *p_rgb     = p_pattern->rgb;

    key_valid = false;

    switch (status)
    {
      case LED_ST_READY:
      {
        uint8_t layer = qmkGetLayer();

        if ((led_on & LINK_LED_LAYER) == 0)  p_rgb = led_off_rgb;
        else if (layer < LINK_CFG_LAYER_MAX) p_rgb = linkCfgGet()->layer_rgb[layer];

#ifdef _USE_HW_USB
        if ((led_on & LINK_LED_CAPS) != 0 &&
            (layer == 0 || (led_on & LINK_LED_LAYER) == 0) &&
            (usbdHidGetLed() & KEYBOARD_LED_CAPSLOCK))
        {
          p_rgb = led_caps_rgb;
        }
#endif
        break;
      }

      case LED_ST_NO_PC:
        if ((led_on & LINK_LED_NO_PC) == 0) p_rgb = led_off_rgb;
        break;

      case LED_ST_NO_KBD:
        if ((led_on & LINK_LED_NO_KBD) == 0) p_rgb = led_off_rgb;
        break;

      default:
        break;
    }

    // now 를 주기로 나눈 나머지를 쓰면 상태 변수 없이 패턴이 돈다.
    color = ((now % p_pattern->period_ms) < p_pattern->on_ms) ? ledScale(p_rgb) : 0;
  }

  if (color != color_pre)
  {
    color_pre = color;
    ws2812SetColor(0, color);
    ws2812Refresh();
  }
}
