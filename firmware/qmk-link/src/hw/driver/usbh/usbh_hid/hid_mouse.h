#ifndef HID_MOUSE_H_
#define HID_MOUSE_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>


/*
 * 마우스 리포트를 해석한다.
 *
 * ★ 마우스마다 리포트 모양이 다르다.
 *
 *   boot 모드는 버튼 3개와 X/Y 8비트만 약속한다. 버튼 4 · 5 와 휠은 안 올 수
 *   있고, 온다 해도 제조사 마음이다. 제대로 받으려면 report 모드로 두고
 *   리포트 디스크립터를 읽어 "몇 번째 비트가 무엇인지" 를 알아내야 한다.
 *
 *   모델별 표를 두지 않는다. 디스크립터가 스스로 말하므로 처음 보는 마우스도
 *   그대로 된다.
 *
 * ★ TinyUSB 도 QMK 도 모르는 순수 로직이다. test/ 가 호스트에서 그대로 돌린다.
 */

typedef struct
{
  uint8_t  report_id;       // 0 이면 리포트에 ID 바이트가 없다
  uint8_t  size;            // 비트 수. 0 이면 그 항목이 없다
  uint16_t offset;          // ID 바이트를 뺀 비트 위치
} hid_mouse_field_t;

typedef struct
{
  bool              is_valid;     // X 와 Y 를 찾았나
  uint16_t          report_bits;  // X 가 든 리포트의 길이 (ID 바이트 제외)
  hid_mouse_field_t button;       // size = 버튼 개수
  uint8_t           button_all;   // 장치가 선언한 이어진 버튼 수. 8을 넘을 수 있다 (진단용)
  hid_mouse_field_t x;
  hid_mouse_field_t y;
  hid_mouse_field_t wheel;
  hid_mouse_field_t pan;          // 가로 휠
} hid_mouse_layout_t;

typedef struct
{
  uint8_t instance;
  uint8_t buttons;                // bit0 = 버튼 1
  int16_t x;
  int16_t y;
  int16_t wheel;
  int16_t pan;
} hid_mouse_event_t;


// 디스크립터에서 배치를 알아낸다. 마우스가 아니면 false.
bool hidMouseParse(hid_mouse_layout_t *p_layout, const uint8_t *p_desc, uint16_t len);

// report 모드 리포트를 푼다. 마우스 리포트가 아니면 (다른 ID) false.
//
// ★ p_event->buttons 에는 직전 값을 넣어서 부른다.
//   버튼과 이동을 다른 리포트로 나눠 보내는 장치가 있다. 버튼이 안 든 리포트면
//   그 값을 그대로 둔다 — 0 으로 지우면 끌기가 풀린다.
bool hidMouseDecode(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len,
                    hid_mouse_event_t *p_event);

// 버튼을 선언된 만큼 (32개까지) 꺼낸다. 우리가 안 쓰는 9번째부터도 보인다. 진단용.
uint32_t hidMouseGetRawButtons(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len);

// boot 모드 리포트를 푼다. [0] 버튼 [1] X [2] Y [3] 휠(있으면)
bool hidMouseDecodeBoot(const uint8_t *p_data, uint8_t len, hid_mouse_event_t *p_event);

// 길이와 ID 가 배치와 맞나. 모드 전환에 답하지 않는 장치를 가려낼 때 쓴다.
bool hidMouseIsMatch(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len);

// 이동량을 더한다. 넘치면 끝값에 머문다.
int16_t hidMouseAdd(int16_t a, int16_t b);


#ifdef __cplusplus
 }
#endif

#endif /* HID_MOUSE_H_ */
