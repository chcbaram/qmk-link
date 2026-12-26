#ifndef LINK_MOUSE_H_
#define LINK_MOUSE_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "ap_def.h"


/*
 * USB-A 에 꽂힌 마우스를 QMK 와 PC 로 나눠 보낸다.
 *
 *   버튼  -> link 의 가상 매트릭스. 키보드 키와 똑같이 키맵 · 레이어를 탄다
 *   휠    -> 키맵에 휠이 그대로 있으면 바로 PC 로, 다른 키면 한 칸에 한 번 누른다
 *   이동  -> 바로 PC 로. 버튼 상태는 QMK 가 마지막으로 보낸 것을 싣는다
 *
 * 패스스루거나 QMK 가 꺼져 있으면 전부 바로 PC 로 간다.
 */

// 매트릭스 자리. QMK 의 마우스 키코드 값과 **같다** (link_mouse.c 의 ★ 주석).
#define LINK_USAGE_MOUSE_BTN      0xD1    // 버튼 1 ~ 8 = 0xD1 ~ 0xD8
#define LINK_USAGE_MOUSE_WHEEL    0xD9    // 위 · 아래 · 왼쪽 · 오른쪽 = 0xD9 ~ 0xDC
#define LINK_USAGE_MOUSE_END      0xDC

static inline bool linkMouseIsUsage(uint8_t usage)
{
  return usage >= LINK_USAGE_MOUSE_BTN && usage <= LINK_USAGE_MOUSE_END;
}

// 웹이 "지금 누른 게 어느 버튼인지" 를 보여 줄 때 쓴다. 키맵을 타기 전 값이다.
//   p_count[0..7] 버튼 1~8 누른 횟수, [8..11] 휠 칸 수 (LINK_USAGE_MOUSE_BTN 부터 순서대로)
//   횟수로 주는 것은 짧은 클릭과 휠 한 칸을 묻는 사이에 놓치지 않으려는 것이다.
#define LINK_MOUSE_COUNT_MAX      12
void linkMouseGetState(uint8_t *p_buttons, uint8_t *p_count);

// 클릭과 휠을 PC 로 안 보낸다. 커서 이동과 위의 상태는 그대로다.
//
// ★ 웹에서 버튼을 확인하려고 누르면 그 기능이 동작해 버린다 — "뒤로" 를
//   누르면 페이지가 넘어간다. 그동안만 막는다.
// ★ 1초 뒤 저절로 풀린다. 웹이 계속 다시 불러야 이어진다. 페이지가 죽거나
//   케이블이 빠져도 마우스가 먹통으로 남지 않는다.
void linkMouseMute(bool enable);

// ── 드래그 스크롤 ──
//
// 켜 있는 동안 마우스를 움직이면 커서 대신 휠이 돈다. 세로 · 가로 둘 다 된다.
// 속도 · 방향은 보드 설정이다 (link_cfg.h).
//
// 키코드 둘로 켠다. VIA / Vial 정의의 customKeycodes 와 순서가 같아야 한다
// (tools/gen_keymap.py, web/app.js 의 CUSTOM_KEYCODES).
#define LINK_KEY_DRAG_HOLD        0       // QK_KB_0 : 누르는 동안
#define LINK_KEY_DRAG_TOGGLE      1       // QK_KB_1 : 누를 때마다 켜고 끈다

void linkMouseDragKey(uint8_t key, bool pressed);
void linkMouseDragClear(void);            // 키맵이 바뀔 때. 뗌이 안 올 수 있다
bool linkMouseIsDrag(void);

void linkMouseUpdate(void);


#ifdef __cplusplus
 }
#endif

#endif /* LINK_MOUSE_H_ */
