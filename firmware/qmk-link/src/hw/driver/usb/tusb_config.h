#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
 extern "C" {
#endif

//--------------------------------------------------------------------
// BOARD
//--------------------------------------------------------------------

// RHPort 0 = RP2350 네이티브 USB (Type-C) -> device
// RHPort 1 = PIO USB (GPIO12/13, USB-A)   -> host
#ifndef BOARD_TUD_RHPORT
#define BOARD_TUD_RHPORT          0
#endif

#ifndef BOARD_TUD_MAX_SPEED
#define BOARD_TUD_MAX_SPEED       OPT_MODE_DEFAULT_SPEED
#endif

#ifndef BOARD_TUH_RHPORT
#define BOARD_TUH_RHPORT          1
#endif

#ifndef BOARD_TUH_MAX_SPEED
#define BOARD_TUH_MAX_SPEED       OPT_MODE_FULL_SPEED
#endif

// RHPort1 은 하드웨어가 없다. PIO 로 만든다.
#define CFG_TUSB_RHPORT1_MODE     (OPT_MODE_HOST | OPT_MODE_FULL_SPEED)
#define CFG_TUH_RPI_PIO_USB       1

//--------------------------------------------------------------------
// COMMON
//--------------------------------------------------------------------

#ifndef CFG_TUSB_MCU
#error CFG_TUSB_MCU must be defined
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS               OPT_OS_NONE
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG            0
#endif

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN        __attribute__ ((aligned(4)))
#endif

//--------------------------------------------------------------------
// DEVICE
//--------------------------------------------------------------------

#define CFG_TUD_ENABLED           1
#define CFG_TUD_MAX_SPEED         BOARD_TUD_MAX_SPEED

#ifndef CFG_TUD_ENDPOINT0_SIZE
#define CFG_TUD_ENDPOINT0_SIZE    64
#endif

//------------- CLASS -------------//
#define CFG_TUD_CDC               1
#define CFG_TUD_HID               3      // keyboard / extra / raw
#define CFG_TUD_MSC               0
#define CFG_TUD_MIDI              0
#define CFG_TUD_VENDOR            0

#define CFG_TUD_CDC_RX_BUFSIZE    256
#define CFG_TUD_CDC_TX_BUFSIZE    256
#define CFG_TUD_CDC_EP_BUFSIZE    64

// 가장 큰 HID 리포트(NKRO 32바이트, raw 32바이트)에 맞춘다.
#define CFG_TUD_HID_EP_BUFSIZE    32

//--------------------------------------------------------------------
// HOST  (USB-A, PIO USB)
//--------------------------------------------------------------------

#define CFG_TUH_ENABLED           1
#define CFG_TUH_MAX_SPEED         BOARD_TUH_MAX_SPEED

// 허브를 켠다.
// 키보드 안에 허브가 들어 있는 경우가 있다 (예: HHKB Lite 2 는 뒷면에 USB 포트가 있다).
// 끄면 그런 키보드는 연결은 감지되지만 열거가 끝나지 않는다.
//
// 둘까지 받는다 — 외장 허브에 허브 내장 키보드를 꽂는 경우다.
#define CFG_TUH_HUB               2
#define CFG_TUH_DEVICE_MAX        6     // 허브는 빼고 센다

// 키보드 하나가 인터페이스를 여러 개 낼 수 있다 (boot kbd + consumer 등).
//
// ★ 모자라면 넘친 장치가 조용히 안 붙는다.
//   분리형 키보드 두 쪽(각 3) + 마우스(3) 면 벌써 9 다.
//   늘리면 ap/modules/link/link.h 의 LINK_SOURCE_MAX 도 같이 늘린다.
#define CFG_TUH_HID               12
#define CFG_TUH_HID_EPIN_BUFSIZE  64
#define CFG_TUH_HID_EPOUT_BUFSIZE 64

#define CFG_TUH_CDC               0
#define CFG_TUH_MSC               0
#define CFG_TUH_VENDOR            0

// ★ 리포트 디스크립터가 이보다 길면 TinyUSB 가 통째로 건너뛴다.
//   그러면 버튼 4 · 5 와 휠 자리를 알 수 없다. 기능 많은 마우스는 256 을 넘는다.
#define CFG_TUH_ENUMERATION_BUFSIZE 512

#ifdef __cplusplus
 }
#endif

#endif /* _TUSB_CONFIG_H_ */
