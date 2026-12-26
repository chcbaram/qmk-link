/*
 * port/vial_port.c — Vial 정의를 플래시에서 내준다
 *
 * ★ Vial 은 키보드 정의를 **장치에서 읽어간다**.
 *
 *     0xFE 0x01  vial_get_size   정의 길이
 *     0xFE 0x02  vial_get_def    32바이트씩 (page 번호로)
 *
 *   upstream 은 컴파일에 박힌 keyboard_definition[] 배열을 준다. 여기서
 *   가로채 **꽂힌 키보드에 맞는 칸**을 대신 주면, 키보드를 바꿔 꽂는 순간
 *   Vial 이 그 키보드를 그린다.
 *
 * ★ upstream 을 고치지 않는다.
 *
 *   vial_get_size / vial_get_def 는 vial.c 안에 박혀 있어 훅이 없다.
 *   대신 우리가 이미 raw HID 큐를 직접 비우고 있으므로(qmk.c 의 qmkUpdate)
 *   거기서 먼저 걷어낸다. link_cmd 와 같은 방식이다.
 *
 * ★ 저장된 칸이 없으면 아무것도 하지 않는다.
 *   그러면 upstream 이 컴파일에 박힌 기본 배열(풀사이즈)을 준다.
 */

#include "quantum.h"
#include "vial.h"
#include "via.h"
#include "raw_hid.h"
#include "kbd_store.h"
#include "link_cfg.h"
#include "matrix.h"
#include <string.h>


#ifdef VIAL_ENABLE


bool vialServeDefinition(uint8_t *p_data, uint8_t length)
{
  kbd_hdr_t hdr;
  int       slot;

  if (length < 2) return false;
  if (p_data[0] != id_vial_prefix) return false;
  if (p_data[1] != vial_get_size && p_data[1] != vial_get_def) return false;

  slot = kbdStoreGetActive();
  if (slot < 0) return false;                        /* 기본 배열을 쓴다 */
  if (kbdStoreGetHeader(slot, &hdr) != true) return false;

  if (p_data[1] == vial_get_size)
  {
    uint32_t sz = hdr.data_len;

    /* upstream 과 같은 형식 — msg[0..3] 에 길이를 little endian 으로 덮는다 */
    p_data[0] = (uint8_t)(sz      );
    p_data[1] = (uint8_t)(sz >>  8);
    p_data[2] = (uint8_t)(sz >> 16);
    p_data[3] = (uint8_t)(sz >> 24);
    memset(&p_data[4], 0, length - 4);
  }
  else
  {
    uint32_t page  = (uint32_t)p_data[2] | ((uint32_t)p_data[3] << 8);
    uint32_t start = page * VIAL_RAW_EPSIZE;
    uint32_t n     = VIAL_RAW_EPSIZE;

    if (start >= hdr.data_len) return false;         /* 범위 밖이면 upstream 에 맡긴다 */
    if (start + n > hdr.data_len) n = hdr.data_len - start;

    memset(p_data, 0, length);
    if (kbdStoreRead((uint8_t)slot, start, p_data, (uint16_t)n) != true) return false;
  }

  raw_hid_send(p_data, length);
  return true;
}


/*
 * 잠금 해제 — 조합을 우리 설정에서 읽는다.
 *
 * ★ upstream 은 조합을 vial.c 안의 static 배열로 컴파일에 박는다.
 *   밖에서 못 바꾸므로 조합을 보는 명령 셋을 통째로 가로챈다. 잠금 상태 자체는
 *   upstream 의 전역(vial_unlocked · vial_unlock_in_progress)을 그대로 쓴다 —
 *   매크로 · QK_BOOT 를 막는 쪽이 그걸 본다.
 *
 * ★ 응답 형식은 vial.c 와 같아야 한다. Vial 앱이 조합을 여기서 읽어 그림에
 *   표시하고, 남은 횟수로 진행 막대를 그린다.
 *
 * ★ 횟수는 **지난 시간**으로 센다. upstream 은 물어볼 때마다 하나씩 줄여서
 *   앱이 200ms 마다 물으면 5초가 아니라 10초가 걸린다.
 */
#define UNLOCK_COUNT_MAX    50        /* vial.c 의 VIAL_UNLOCK_COUNTER_MAX */
#define UNLOCK_STEP_MS      100

bool vialServeUnlock(uint8_t *p_data, uint8_t length)
{
  static uint8_t    count = UNLOCK_COUNT_MAX;
  static uint16_t   timer = 0;
  const link_cfg_t *p_cfg = linkCfgGet();

  if (length < 2) return false;
  if (p_data[0] != id_vial_prefix) return false;

  switch (p_data[1])
  {
    case vial_get_unlock_status:
      memset(p_data, 0xFF, length);
      p_data[0] = vial_unlocked;
      p_data[1] = vial_unlock_in_progress;
      for (uint8_t i = 0; i < p_cfg->unlock_cnt; i++)
      {
        p_data[2 + i * 2]     = p_cfg->unlock_key[i] >> 4;      /* 행 */
        p_data[2 + i * 2 + 1] = p_cfg->unlock_key[i] & 0x0F;    /* 열 */
      }
      break;

    case vial_unlock_start:
      vial_unlock_in_progress = 1;
      count = UNLOCK_COUNT_MAX;
      timer = timer_read();
      break;

    case vial_unlock_poll:
      if (vial_unlock_in_progress)
      {
        bool holding = true;

        for (uint8_t i = 0; i < p_cfg->unlock_cnt; i++)
          holding &= matrix_is_on(p_cfg->unlock_key[i] >> 4, p_cfg->unlock_key[i] & 0x0F);

        if (holding != true)
        {
          count = UNLOCK_COUNT_MAX;
          timer = timer_read();
        }
        else
        {
          uint16_t step = timer_elapsed(timer) / UNLOCK_STEP_MS;

          timer += step * UNLOCK_STEP_MS;
          count  = (step >= count) ? 0 : (uint8_t)(count - step);
          if (count == 0)
          {
            vial_unlock_in_progress = 0;
            vial_unlocked           = 1;
          }
        }
      }
      p_data[0] = vial_unlocked;
      p_data[1] = vial_unlock_in_progress;
      p_data[2] = count;
      break;

    default:
      return false;
  }

  raw_hid_send(p_data, length);
  return true;
}


#endif
