#ifndef QMK_H_
#define QMK_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "ap_def.h"


// CLI 만 먼저 등록한다. 기동은 qmkStart() 가 한다 (ap.c 의 apInit).
bool qmkCliInit(void);

// QMK 코어를 올린다. 성공하면 true.
bool qmkStart(void);
bool qmkIsOn(void);

// 패스스루 — QMK 키 처리를 건너뛰고 원본 리포트를 그대로 PC 로 보낸다.
// VIA 커스텀 메뉴에서 켠다 (via/port/via_port.c). 키맵이 꼬였을 때의 탈출구다.
void qmkSetPassthrough(bool enable);
bool qmkIsPassthrough(void);

// ── 키맵 프로파일 (09-3) ──
//
// 꽂은 키보드마다 키맵을 따로 쓴다. 프로파일 = 적용 SLOT + 1 (SLOT 없으면 0).
// 실제 구현은 트리의 port/platforms/eeprom.c 다 — 여기서는 넘겨만 준다.
void    qmkSetProfile(uint8_t profile);
uint8_t qmkGetProfile(void);

// 지금 쓰는 키맵을 다른 프로파일로 베낀다. SLOT 을 새로 만들 때 부른다.
void    qmkProfileCopyTo(uint8_t profile);

// 패스스루 — QMK 키 처리를 건너뛰고 원본 리포트를 그대로 PC 로 보낸다.
// VIA 커스텀 메뉴에서 켠다 (via/port/via_port.c). 키맵이 꼬였을 때의 탈출구다.
void qmkSetPassthrough(bool enable);
bool qmkIsPassthrough(void);

// ── 키맵 프로파일 (09-3) ──
//
// 꽂은 키보드마다 키맵을 따로 쓴다. 프로파일 = 적용 SLOT + 1 (SLOT 없으면 0).
// 실제 구현은 트리의 port/platforms/eeprom.c 다 — 여기서는 넘겨만 준다.
void    qmkSetProfile(uint8_t profile);
uint8_t qmkGetProfile(void);

// 지금 쓰는 키맵을 다른 프로파일로 베낀다. SLOT 을 새로 만들 때 부른다.
void    qmkProfileCopyTo(uint8_t profile);

// 지금 켜진 레이어 중 가장 위. QMK 가 꺼져 있거나 패스스루면 0.
uint8_t qmkGetLayer(void);

// 그 자리(usage)에 지금 걸린 키코드. 켜진 레이어와 투명 키를 따져서 준다.
uint16_t qmkGetKeycode(uint8_t usage);

// 메인 루프에서 부른다. QMK 가 안 올라왔으면 아무것도 안 한다.
void qmkUpdate(void);

// qmkUpdate() 안인가. QMK 가 wait_ms() 로 delay() 를 타면 cliLoopIdle() 이
// 돌아 여기로 되돌아온다. 그때 건드리면 안 되는 것을 이걸로 막는다.
bool qmkIsBusy(void);


#ifdef __cplusplus
 }
#endif

#endif /* QMK_H_ */
