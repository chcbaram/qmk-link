#ifndef USBH_HID_H_
#define USBH_HID_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_USBH
#include "tusb.h"
#include "hid_mouse.h"

#define USBH_PRODUCT_MAX    32


typedef struct
{
  bool     is_connect;
  uint8_t  dev_addr;
  uint8_t  instance;
  uint8_t  itf_protocol;      // HID_ITF_PROTOCOL_NONE / KEYBOARD / MOUSE
  uint16_t vid;
  uint16_t pid;

  // ★ 미디어키(볼륨 · 재생)는 키보드 인터페이스로 오지 않는다.
  //
  //   HID Consumer 페이지(0x0C)를 쓰는 **별도 인터페이스**로 온다.
  //   그쪽은 bInterfaceProtocol 이 NONE 이라 프로토콜만 봐서는 구별이 안 되고,
  //   리포트 디스크립터를 파싱해야 안다 (mount 때 한 번).
  bool     is_consumer;       // Consumer Control 인터페이스인가
  uint8_t  report_id;         // 0 이면 리포트에 ID 바이트가 없다
  uint16_t usage_page;

  bool     is_mouse;          // 마우스 배치를 알아냈거나 boot 마우스다
} usbh_hid_info_t;


// 마우스 진단용. 리포트를 잘못 푸는 장치를 만나면 이 값만 있으면 된다 —
// 디스크립터와 원본 리포트를 test/mouse_test.c 에 넣어 그대로 재현한다.
typedef struct
{
  hid_mouse_layout_t layout;
  bool     is_report;                         // report 모드로 풀고 있나 (아니면 boot)
  uint16_t desc_len;                          // 원래 길이. 0 이면 못 받았다
  uint8_t  desc[USBH_HID_DESC_MAX];           // 앞에서부터 담긴 만큼
  uint8_t  raw_len;
  uint8_t  raw[USBH_HID_REPORT_MAX];          // 마지막 원본 리포트
  uint32_t rx_count;

  // ★ "안 먹는 버튼" 을 가려내는 자리. 디스크립터가 말한 버튼 필드를 32비트까지
  //   그대로 모아 둔다 — 우리가 쓰는 8개 밖에서 오면 여기에만 남는다.
  uint32_t button_seen;                       // 한 번이라도 1 이었던 비트
} usbh_mouse_diag_t;


// USB-A 에서 올라온 HID 리포트 하나.
// core1 이 채우고 core0 이 꺼낸다.
typedef struct
{
  uint8_t dev_addr;
  uint8_t instance;
  uint8_t protocol;
  bool    is_consumer;      // Consumer Control 인터페이스에서 온 것인가
  uint8_t report_id;        // 0 이면 data[0] 부터 값이다
  uint8_t len;
  uint8_t data[USBH_HID_REPORT_MAX];
} usbh_hid_report_t;


bool usbhHidInit(void);
bool usbhHidIsConnected(void);
bool usbhHidGetInfo(uint8_t index, usbh_hid_info_t *p_info);

// 큐에서 리포트를 꺼낸다. 없으면 false. core0 에서 부른다.
bool usbhHidGetReport(usbh_hid_report_t *p_report);

// 마우스는 따로 꺼낸다. 이미 풀어 둔 값이다. core0 에서 부른다.
bool usbhHidGetMouse(hid_mouse_event_t *p_event);

// 마우스가 아닌 인터페이스가 마지막으로 보낸 "눌림" 리포트. 버튼을 키보드 신호로
// 보내는 마우스가 있다. 없으면 0, 있으면 길이.
uint8_t usbhHidGetLastReport(uint8_t index, uint8_t *p_data, uint32_t *p_count);
bool usbhHidGetMouseDiag(uint8_t index, usbh_mouse_diag_t *p_diag);

uint32_t usbhHidGetRxCount(void);
uint32_t usbhHidGetDropCount(void);

// 꽂힌 키보드가 스스로 말하는 이름 (USB product string).
// 아직 못 받았거나 없으면 false. 최대 USBH_PRODUCT_MAX-1 글자.
bool usbhHidGetProduct(uint8_t dev_addr, char *p_str, uint8_t length);

// core1 의 tuh_task() 뒤에서 부른다. 이름 요청을 재시도한다.
void usbhHidTask(void);
void usbhHidGetProductStat(uint32_t *p_try, uint32_t *p_ok);


#endif

#ifdef __cplusplus
 }
#endif

#endif /* USBH_HID_H_ */
