#ifndef LINK_MOUSE_H_
#define LINK_MOUSE_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "ap_def.h"


/*
 * USB-A 에 꽂힌 마우스를 PC 로 넘긴다.
 *
 * 아직 QMK 를 거치지 않는다 — 버튼과 휠의 키 매핑은 다음 단계다.
 */
void linkMouseUpdate(void);


#ifdef __cplusplus
 }
#endif

#endif /* LINK_MOUSE_H_ */
