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

void linkMouseUpdate(void);


#ifdef __cplusplus
 }
#endif

#endif /* LINK_MOUSE_H_ */
