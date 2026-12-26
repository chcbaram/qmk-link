#ifndef LINK_CMD_H_
#define LINK_CMD_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "ap_def.h"


// qmk-link 고유의 raw HID 명령.
//
// ★ upstream 훅에 기대지 않는다.
//
//   via_command_kb() 는 qmk_firmware 에만 있고 raw_hid_receive_kb() 는
//   vial-qmk 에만 있다. 어느 쪽에 붙여도 반대편에서 죽은 코드가 된다
//   (실제로 한 번 겪었다 — 링커가 조용히 버려서 빌드 크기가 안 변했다).
//
//   대신 우리가 이미 raw HID 큐를 직접 비우고 있으므로(qmk.c 의 qmkUpdate),
//   거기서 우리 명령만 먼저 걷어낸다. 두 트리가 똑같이 동작한다.
//
// ★ 왜 필요한가 — 표준 매트릭스 조회로는 안 되기 때문이다.
//
//   VIA 판은 offset 페이징이 있어 되지만, vial-qmk 판은 페이징이 없고
//   (cols/8+1)*rows <= 28 제한이 있어 우리 16x16(48)은 코드가 통째로 빠진다.
//   → firmware/docs/07-vial.md
//
//   그리고 우리에게 필요한 것은 비트맵 전체가 아니라 **지금 눌린 usage 목록**
//   뿐이다. 한 리포트에 넉넉히 들어간다 (최대 6키 + 모디파이어 8개).
//
//   프로토콜:
//     요청  [0] 0xA0  [1] 서브명령
//     응답  [0] 0xA0  [1] 서브명령  [2..] 결과
//
//     0x00 INFO     [2] 버전  [3] 트리(0=via 1=vial)  [4] 잠금(1=잠김)
//                   [5] 행  [6] 열  [7] 키보드 수
//                   [8..]  키보드마다 vid(2) pid(2)  little endian
//                   [28]   지금 고른 칸 (0xFF = 없음)      ← 버전 3
//                   [29..30] 지금 보고 중인 PID  little endian
//                   [31]   기록된 선택 (0xFF = 없음/자동)
//     0x01 PRESSED  [2] 개수 N  [3..] 눌린 usage N 개
//
//   ★ INFO 의 새 항목을 [8..] 뒤에 이어 붙이지 않고 **뒤쪽 고정 자리**에 둔다.
//     앞은 키보드 수만큼 길이가 변한다 (최대 8+4*4=24). 고정 자리에 두면
//     예전 도구가 읽던 [2..7] 이 그대로라 버전이 어긋나도 깨지지 않는다.
//
//   ── 레이아웃 저장소 (09단계 2) ──
//   슬롯 명령은 [2] 가 결과다 (0 = OK).
//
//     0x02 SLOT_INFO   req [2]슬롯
//                      rsp [2]결과 [3]사용중 [4..5]vid [6..7]pid
//                          [8..9]길이 [10..31]이름(22B, NUL 끝)
//     0x03 SLOT_READ   req [2]슬롯 [3..4]오프셋
//                      rsp [2]결과 [3]길이 [4..31]데이터(최대 28B)
//     0x04 SLOT_BEGIN  req [2]슬롯 [3..4]vid [5..6]pid [7..8]길이 [9..31]이름(23B)
//     0x05 SLOT_DATA   req [2..3]오프셋 [4..31]데이터(28B)
//     0x06 SLOT_COMMIT req [2]슬롯   rsp [3]재열거 예정(1/0)  ← 버전 6
//     0x07 SLOT_ERASE  req [2]슬롯   rsp [3]재열거 예정(1/0)  ← 버전 6
//
//   ★ [3] = 1 은 "**언젠가** 재열거된다" 는 뜻이다 (버전 7).
//     곧바로 끊긴다는 뜻이 아니다 — 우리 도구가 말을 거는 동안은 계속
//     미뤄지고, 조용해진 뒤에 끊긴다. 그래서 마법사는 연결을 놓지 않는다.
//
//   ★ [3] 이 왜 필요한가 — 끊길지 말지는 **보드만 안다.**
//
//     PID 는 "지금 고른 SLOT" 에서 나온다. 담아도 고른 SLOT 이 그대로면
//     PID 도 그대로고 재열거도 없다. 그런데 웹이 그걸 모르면 담을 때마다
//     연결을 놓아야 해서, 같은 SLOT 을 여러 번 고쳐 담는 동안 계속 끊긴다.
//     규칙을 웹에 한 벌 더 적으면 반드시 갈라지므로 보드가 알려 준다.
//     0x08 SEL_SET     req [2]슬롯 (0xFF = 자동)   ← 버전 3
//                      rsp [3]재열거 예정(1/0)      ← 버전 6
//                      지금 꽂힌 키보드가 쓸 SLOT 을 고정한다. 바로 반영된다
//     0x0A BOARD_INFO  rsp [2]결과 [3]명령버전 [4..31] 펌웨어 버전  ← 버전 5
//
//   ★ 왜 따로 두나 — "지금 보드에 뭐가 올라가 있나" 를 화면이 답하게 하려고.
//     펌웨어를 안 굽고 웹만 새로 고치면(또는 그 반대면) 기능이 조용히 안 돈다.
//     웹이 [3] 을 보고 "펌웨어가 오래됐다" 고 말해 준다.
//
//     0x09 HOST_INFO   req [2]번째                   ← 버전 4
//                      rsp [2]결과 [3]붙어있음 [4..5]vid [6..7]pid
//                          [8..31] 키보드가 말하는 이름 (USB product string, NUL 끝)
//
//   ★ 이름은 INFO 에 못 싣는다. INFO 는 32바이트를 이미 다 쓰고 있고
//     이름만 24바이트다. 따로 물어보게 한다.
//
//   ── 보드 설정 (link_cfg.h) ──                    ← 버전 8
//     0x0B CFG_GET     rsp [2]결과 [3]밝기(0~100) [4]플래그 [5..7]0 [8..31]레이어색 RGB x 8
//                          플래그 : 켜 둔 LED 표시 (LINK_LED_*)             ← 버전 9
//                                   bit0 키 반짝임  bit2 레이어 색  bit3 CapsLock
//                                   bit4 PC 미연결  bit5 키보드 없음
//                                   bit1 저장 안 한 변경이 있다 (읽기 전용)
//     0x0C CFG_SET     req [3][4][8..31] 위와 같은 자리. RAM 만 바뀐다(미리보기)
//     0x0F ITEM_GET    rsp [2]결과 [3..7]표시별 밝기(0~100) x 5   (LINK_ITEM_* 순서)
//                          [8..19]색 RGB x 4 (키 누름 · CapsLock · PC 미연결 · 키보드 없음)
//     0x10 ITEM_SET    req 위와 같은 자리. RAM 만 바뀐다              ← 둘 다 버전 9
//     0x11 MOUSE_STATE  req [2] 1 = 1초 동안 클릭 · 휠을 PC 로 안 보낸다, 2 = 바로 푼다
//                       res [3] 눌린 버튼 비트  [4..11] 버튼 1~8 누른 횟수
//                           [12..15] 휠 위 · 아래 · 왼쪽 · 오른쪽 칸 수  ← 버전 10
//                       횟수는 8비트로 돈다. 보여 주기용이다 — 키맵과 상관없이
//                       마우스가 보낸 그대로다. PRESSED 에는 마우스를 안 넣는다
//     0x12 DRAG_GET     rsp [2]결과 [3]속도(1~9) [4]플래그 (LINK_DRAG_*)  ← 버전 11
//     0x13 DRAG_SET     req [3][4] 위와 같은 자리. RAM 만 바뀐다
//     0x0D CFG_CTRL    req [2] 0=저장 1=되돌리기 2=기본값 (LED · 드래그)
//     0x0E CFG_UNLOCK  req [2] 0=보기 1=배우기 시작 2=취소
//                      rsp [2]결과 [3]상태(link_cap_t) [4]진행% [5]개수 [6..9]usage
//                      ★ 키 값을 받지 않는다. 사람이 눌러야 바뀐다 (link_cfg.h)
//
//   ★ 32바이트 리포트라 정의를 한 번에 못 보낸다. Begin -> Data 여러 번 ->
//     Commit 으로 나눈다. Commit 에서만 플래시를 건드린다 (소거 수명 때문이다).
//
// ★ 잠금 바이트는 **알림용**이다. 우리 PRESSED 는 잠겨 있어도 답한다.
//
//   Vial 은 매트릭스 읽기를 잠금 뒤로 숨긴다 (raw HID 키로거 방지).
//   우리는 그 문 하나만 연다 — via 빌드에서 VIA_INSECURE 로 이미 열어 둔 것과
//   같은 문이고, 이 보드는 "어떤 usage 가 오는가" 를 알아야 쓸 수 있기 때문이다.
//
//   ★ VIAL_INSECURE 로 통째로 푸는 것은 안 된다.
//     그 매크로는 id_bootloader_jump 케이스를 **컴파일에서 뺀다** —
//     Vial/VIA 앱의 부트로더 버튼이 죽는다. 매크로 쓰기와 QK_BOOT 심기도
//     같이 열린다. 그쪽은 잠가 둔 채로 둔다.
//
//   그래서 이 바이트는 "Vial 의 다른 기능(매크로 편집 등)이 잠겨 있는가" 다.
#define LINK_CMD_PREFIX       0xA0

#define LINK_CMD_INFO         0x00
#define LINK_CMD_PRESSED      0x01
#define LINK_CMD_SLOT_INFO    0x02
#define LINK_CMD_SLOT_READ    0x03
#define LINK_CMD_SLOT_BEGIN   0x04
#define LINK_CMD_SLOT_DATA    0x05
#define LINK_CMD_SLOT_COMMIT  0x06
#define LINK_CMD_SLOT_ERASE   0x07
#define LINK_CMD_SEL_SET      0x08
#define LINK_CMD_HOST_INFO    0x09
#define LINK_CMD_BOARD_INFO   0x0A
#define LINK_CMD_CFG_GET      0x0B
#define LINK_CMD_CFG_SET      0x0C
#define LINK_CMD_CFG_CTRL     0x0D
#define LINK_CMD_CFG_UNLOCK   0x0E
#define LINK_CMD_ITEM_GET     0x0F
#define LINK_CMD_ITEM_SET     0x10
#define LINK_CMD_MOUSE_STATE  0x11
#define LINK_CMD_DRAG_GET     0x12
#define LINK_CMD_DRAG_SET     0x13

#define LINK_RC_OK            0
#define LINK_RC_FAIL          1
#define LINK_RC_RANGE         2

#define LINK_CMD_VERSION      11

#define LINK_TREE_VIA         0
#define LINK_TREE_VIAL        1

// ★ 저장된 키보드마다 PID 를 다르게 보고한다 (VIA 가 정의를 자동으로 고르게).
//   0x5400 + 슬롯. 다른 baram 키보드(0x5200~0x5306)와 겹치지 않는 블록이다.
//   → firmware/docs/09-keyboard-profile.md
#define LINK_PID_BASE         0x5400


// 우리 명령이면 처리하고 응답까지 보낸 뒤 true. 아니면 아무것도 안 하고 false.
//
// vial_locked : Vial 의 잠금 상태 (알림용. via 빌드에서는 늘 false)
bool linkCmdHandle(uint8_t *p_data, uint8_t length, bool vial_locked);


#ifdef __cplusplus
 }
#endif

#endif /* LINK_CMD_H_ */
