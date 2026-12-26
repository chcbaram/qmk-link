#ifndef LINK_CFG_H_
#define LINK_CFG_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "ap_def.h"


// 보드 설정 — 웹에서 바꾸는 것들 (LED 밝기 · 레이어 색 · Vial 잠금 해제 조합).
//
// ★ EEPROM 에 두지 않는다.
//
//   EEPROM 은 트리(via · vial)마다 갈라져 있고 VIA 의 Reset EEPROM 으로 지워진다.
//   SLOT 저장소와 같은 이유로 공용 영역에 둔다 — 펌웨어를 바꿔 구워도 남는다.
//
// ★ 바꾸는 것과 저장하는 것이 따로다.
//
//   웹이 슬라이더를 움직이는 동안은 RAM 만 바뀐다(미리보기).
//   linkCfgSave() 를 불러야 플래시에 간다.

#define LINK_CFG_LAYER_MAX      8
#define LINK_CFG_UNLOCK_MIN     2     /* 한 키짜리 조합은 막는다 — 평소 입력으로 풀린다 */
#define LINK_CFG_UNLOCK_MAX     4
#define LINK_CFG_BRIGHT_MAX     100


typedef struct __attribute__((packed))
{
  uint8_t bright;                           /* 0~100. 0 이면 LED 를 끈다 */
  uint8_t key_flash;                        /* 키를 누를 때 흰색으로 반짝인다 */
  uint8_t layer_rgb[LINK_CFG_LAYER_MAX][3]; /* 웹 색상값 그대로 (0~255) */
  uint8_t unlock_cnt;
  uint8_t unlock_key[LINK_CFG_UNLOCK_MAX];  /* HID usage */
} link_cfg_t;

typedef enum
{
  LINK_CAP_IDLE = 0,
  LINK_CAP_WAIT,        // 키를 누르고 있기를 기다린다
  LINK_CAP_DONE,        // 저장했다
  LINK_CAP_FAIL,        // 시간이 지났거나 저장에 실패했다
} link_cap_t;


bool linkCfgInit(void);

// cliLoopIdle() 에서 부른다 — 잠금 해제 조합을 배우는 동안 할 일이 있다.
void linkCfgUpdate(void);

const link_cfg_t *linkCfgGet(void);

// LED 설정만 바꾼다 (RAM). 잠금 해제 조합은 이 길로 못 바꾼다.
bool linkCfgSetLed(uint8_t bright, uint8_t key_flash, const uint8_t *p_layer_rgb);

bool linkCfgSave(void);
void linkCfgRevert(void);          // 저장된 값으로 되돌린다
void linkCfgDefaultLed(void);      // LED 설정만 기본값으로 (RAM)
bool linkCfgIsDirty(void);         // 저장 안 한 변경이 있다

// ── 잠금 해제 조합 배우기 ──
//
// ★ 호스트가 키 값을 직접 넣는 명령은 두지 않는다.
//
//   raw HID 는 아무 프로그램이나 열 수 있다. 값을 받아 주면 몰래 바꿀 수 있어서
//   잠금의 뜻이 없어진다. **사람이 키보드에서 실제로 누르고 있어야** 바뀐다.
//
// ★ 배우는 동안 키 입력은 PC 로 안 나간다 (linkCfgIsMute).
//   안 그러면 누르고 있는 키가 열려 있는 창에 쏟아진다.
void       linkCfgCaptureStart(void);
void       linkCfgCaptureCancel(void);
link_cap_t linkCfgCaptureGet(uint8_t *p_percent);
bool       linkCfgIsMute(void);


#ifdef __cplusplus
 }
#endif

#endif /* LINK_CFG_H_ */
