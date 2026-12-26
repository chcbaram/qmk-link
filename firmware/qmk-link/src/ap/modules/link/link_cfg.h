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

// LED 로 무엇을 보여 줄지. 하나씩 끌 수 있고, 다 끄면 LED 가 아예 안 켜진다.
// ★ 비트 자리는 raw HID 명령의 플래그와 같다 (link_cmd.h). bit1 은 거기서 따로 쓴다.
#define LINK_LED_KEY            (1<<0)      /* 키를 누를 때 흰색 */
#define LINK_LED_LAYER          (1<<2)      /* 정상일 때 레이어 색 */
#define LINK_LED_CAPS           (1<<3)      /* CapsLock 보라 */
#define LINK_LED_NO_PC          (1<<4)      /* PC 미연결 빨강 점멸 */
#define LINK_LED_NO_KBD         (1<<5)      /* 키보드 없음 주황 점멸 */
#define LINK_LED_ALL            (LINK_LED_KEY | LINK_LED_LAYER | LINK_LED_CAPS | \
                                 LINK_LED_NO_PC | LINK_LED_NO_KBD)


#define LINK_CFG_DRAG_SPEED_MAX 9
#define LINK_CFG_DRAG_SPEED_DEF 5
#define LINK_DRAG_INVERT        (1<<0)      /* 방향을 뒤집는다 */
#define LINK_DRAG_NO_PAN        (1<<1)      /* 세로로만 */
#define LINK_DRAG_ALL           (LINK_DRAG_INVERT | LINK_DRAG_NO_PAN)


// 색과 밝기를 따로 갖는 표시들. 레이어만 색이 여덟이라 layer_rgb 에 따로 있다.
enum
{
  LINK_ITEM_LAYER = 0,
  LINK_ITEM_KEY,
  LINK_ITEM_CAPS,
  LINK_ITEM_NO_PC,
  LINK_ITEM_NO_KBD,
  LINK_ITEM_MAX
};
#define LINK_ITEM_RGB_MAX       (LINK_ITEM_MAX - 1)     /* 레이어를 뺀 넷 */


typedef struct __attribute__((packed))
{
  uint8_t bright;                           /* 0~100. 0 이면 LED 를 끈다 */
  uint8_t key_flash;                        /* LINK_LED_KEY 가 켜져 있나 */
  uint8_t layer_rgb[LINK_CFG_LAYER_MAX][3]; /* 웹 색상값 그대로 (0~255) */
  uint8_t unlock_cnt;
  uint8_t unlock_key[LINK_CFG_UNLOCK_MAX];  /* HID usage */

  // ★ 끈 것을 적는다 (LINK_LED_*, KEY 빼고).
  //   이 칸이 없던 기록은 여기가 0 이다. "끈 것 없음" 으로 읽혀야 옛 설정이 산다.
  //   칸을 더할 때도 이렇게 뒤에 붙이고 0 이 기본이 되게 한다.
  uint8_t led_off;

  // 0 이면 이 아래 칸이 없던 기록이다. 읽을 때 기본값으로 채운다 (link_cfg.c).
  uint8_t has_item;
  uint8_t item_bright[LINK_ITEM_MAX];       /* 0~100. 전체 밝기(bright)에 곱한다 */
  uint8_t item_rgb[LINK_ITEM_RGB_MAX][3];   /* LINK_ITEM_KEY 부터 */

  // 드래그 스크롤. 이 칸이 없던 기록은 0 이고, 0 이 기본값이다.
  uint8_t drag_speed;                       /* 1~9. 0 = 기본(5) */
  uint8_t drag_flag;                        /* LINK_DRAG_* */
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
// led_on : LINK_LED_* 를 OR 한 것
bool linkCfgSetLed(uint8_t bright, uint8_t led_on, const uint8_t *p_layer_rgb);

// p_bright : LINK_ITEM_MAX 개,  p_rgb : LINK_ITEM_RGB_MAX x 3
bool linkCfgSetItem(const uint8_t *p_bright, const uint8_t *p_rgb);

// 드래그 스크롤 (RAM). speed 는 1~9.
bool    linkCfgSetDrag(uint8_t speed, uint8_t flag);
uint8_t linkCfgGetDragSpeed(void);

// 켜 둔 표시들 (LINK_LED_*).
uint8_t linkCfgGetLedOn(void);

bool linkCfgSave(void);
void linkCfgRevert(void);          // 저장된 값으로 되돌린다
void linkCfgDefault(void);         // LED · 드래그 스크롤을 기본값으로 (RAM). 잠금 조합은 그대로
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
