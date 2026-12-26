#include "link_cfg.h"
#include "link.h"
#include "link_mouse.h"
#include "kbd_store.h"
#include "flash.h"
#include "cli.h"
#include "log.h"
#include <string.h>


#define CFG_ADDR            HW_FLASH_CFG_BEGIN
#define CFG_SIZE            HW_FLASH_CFG_SIZE
#define CFG_MAGIC           0x47464351UL      /* "QCFG" */
#define CFG_VERSION         1
#define CFG_REC_MAX         (CFG_SIZE / sizeof(cfg_rec_t))      /* 64 */

#define CAP_HOLD_MS         3000              /* 이만큼 그대로 누르고 있어야 한다 */
#define CAP_TIMEOUT_MS      20000


/*
 * 플래시에 남는 한 벌.
 *
 * ★ 추가 기록(append-only) 이다. 선택 표(kbd_store.c)와 같은 방식이다.
 *
 *   지우고 다시 쓰면 그 사이에 전원이 끊겼을 때 설정이 날아간다. 덧붙이면
 *   쓰다 만 기록은 해시가 안 맞아 버려지고 바로 앞의 것이 살아남는다.
 *   섹터를 지우는 것은 64번에 한 번뿐이다.
 */
typedef struct __attribute__((packed))
{
  uint32_t   magic;
  uint8_t    version;
  link_cfg_t cfg;
  uint8_t    reserved[64 - 4 - 1 - sizeof(link_cfg_t) - 4];
  uint32_t   hash;
} cfg_rec_t;

_Static_assert(sizeof(cfg_rec_t) == 64, "cfg_rec_t must be 64 bytes");


#if CLI_USE(AP_CFG)
static void cliCmd(cli_args_t *args);
#endif


static const link_cfg_t cfg_default =
    {
        .bright    = 25,
        .key_flash = 1,
        .layer_rgb =
            {
                {   0, 255,   0 },    // 0 초록
                {   0,   0, 255 },    // 1 파랑
                { 255,   0,   0 },    // 2 빨강
                { 255, 200,   0 },    // 3 노랑
                {   0, 255, 255 },    // 4 하늘
                { 255, 255, 255 },    // 5 흰색
                { 255,  90,   0 },    // 6 주황
                { 255,   0, 100 },    // 7 분홍
            },
        // 왼쪽 Shift + A. 이유는 qmk/vial/config.h 에 있다 (값도 같이 맞춘다).
        .unlock_cnt = 2,
        .unlock_key = { 0xE1, 0x04 },

        .has_item    = 1,
        .item_bright = { 100, 100, 100, 100, 100 },
        .item_rgb =
            {
                { 255, 255, 255 },    // 키 누름     흰색
                { 255,   0, 255 },    // CapsLock    보라
                { 255,   0,   0 },    // PC 미연결   빨강
                { 255, 106,   0 },    // 키보드 없음 주황
            },
    };

static link_cfg_t cfg;          // 지금 쓰는 값
static link_cfg_t cfg_saved;    // 플래시에 있는 값

static link_cap_t cap_state = LINK_CAP_IDLE;
static uint32_t   cap_start = 0;
static uint32_t   cap_hold  = 0;
static uint8_t    cap_cnt   = 0;
static uint8_t    cap_key[LINK_CFG_UNLOCK_MAX];
static bool       is_mute   = false;




static uint32_t recHash(const cfg_rec_t *p_rec)
{
  return kbdStoreHash((const uint8_t *)p_rec, sizeof(cfg_rec_t) - sizeof(p_rec->hash));
}

static bool recIsValid(const cfg_rec_t *p_rec)
{
  if (p_rec->magic != CFG_MAGIC) return false;
  if (p_rec->version != CFG_VERSION) return false;
  if (p_rec->hash != recHash(p_rec)) return false;
  if (p_rec->cfg.bright > LINK_CFG_BRIGHT_MAX) return false;
  if (p_rec->cfg.unlock_cnt < LINK_CFG_UNLOCK_MIN) return false;
  if (p_rec->cfg.unlock_cnt > LINK_CFG_UNLOCK_MAX) return false;
  for (int i = 0; i < LINK_ITEM_MAX; i++)
    if (p_rec->cfg.item_bright[i] > LINK_CFG_BRIGHT_MAX) return false;
  if (p_rec->cfg.drag_speed > LINK_CFG_DRAG_SPEED_MAX) return false;

  return true;
}

static void cfgSetDefaultItem(link_cfg_t *p_cfg)
{
  p_cfg->has_item = 1;
  memcpy(p_cfg->item_bright, cfg_default.item_bright, sizeof(p_cfg->item_bright));
  memcpy(p_cfg->item_rgb,    cfg_default.item_rgb,    sizeof(p_cfg->item_rgb));
}

// 마지막으로 유효한 기록을 읽고, 덧붙일 자리를 돌려준다 (꽉 찼으면 CFG_REC_MAX).
static uint32_t recScan(link_cfg_t *p_cfg, bool *p_found)
{
  uint32_t free_idx = 0;

  *p_found = false;

  for (uint32_t i = 0; i < CFG_REC_MAX; i++)
  {
    cfg_rec_t      rec;
    const uint8_t *p_raw    = (const uint8_t *)&rec;
    bool           is_blank = true;

    if (flashRead(CFG_ADDR + i * sizeof(rec), (uint8_t *)&rec, sizeof(rec)) != true) break;

    for (uint32_t k = 0; k < sizeof(rec); k++)
    {
      if (p_raw[k] != 0xFF) { is_blank = false; break; }
    }
    if (is_blank == true) continue;

    // 쓰다 만 자리도 다시 못 쓴다. 유효하든 아니든 그 다음부터 쓴다.
    free_idx = i + 1;

    if (recIsValid(&rec) == true)
    {
      *p_cfg   = rec.cfg;
      if (p_cfg->has_item == 0) cfgSetDefaultItem(p_cfg);
      *p_found = true;
    }
  }

  return free_idx;
}

static bool recWrite(const link_cfg_t *p_cfg)
{
  cfg_rec_t  rec;
  link_cfg_t old;
  bool       found;
  uint32_t   idx = recScan(&old, &found);

  if (found == true && memcmp(&old, p_cfg, sizeof(old)) == 0) return true;

  memset(&rec, 0, sizeof(rec));
  rec.magic   = CFG_MAGIC;
  rec.version = CFG_VERSION;
  rec.cfg     = *p_cfg;
  rec.hash    = recHash(&rec);

  if (idx >= CFG_REC_MAX)
  {
    if (flashErase(CFG_ADDR, CFG_SIZE) != true) return false;
    idx = 0;
  }

  if (flashWrite(CFG_ADDR + idx * sizeof(rec), (const uint8_t *)&rec, sizeof(rec)) != true) return false;

  // 읽어서 확인한다. 저장됐다고 말해 놓고 다음 부팅에 사라지면 안 된다.
  recScan(&old, &found);
  return (found == true && memcmp(&old, p_cfg, sizeof(old)) == 0);
}

bool linkCfgInit(void)
{
  bool found;

  cfg_saved = cfg_default;
  recScan(&cfg_saved, &found);
  cfg = cfg_saved;

#if CLI_USE(AP_CFG)
  cliAdd("cfg", cliCmd);
#endif

  logPrintf("[  ] link cfg : %s\r\n", found ? "flash" : "기본값");
  return true;
}

const link_cfg_t *linkCfgGet(void)
{
  return &cfg;
}

bool linkCfgSetLed(uint8_t bright, uint8_t led_on, const uint8_t *p_layer_rgb)
{
  if (bright > LINK_CFG_BRIGHT_MAX) return false;

  cfg.bright    = bright;
  cfg.key_flash = (led_on & LINK_LED_KEY) ? 1 : 0;
  cfg.led_off   = (uint8_t)(~led_on) & (LINK_LED_ALL & ~LINK_LED_KEY);
  memcpy(cfg.layer_rgb, p_layer_rgb, sizeof(cfg.layer_rgb));

  return true;
}

bool linkCfgSetItem(const uint8_t *p_bright, const uint8_t *p_rgb)
{
  for (int i = 0; i < LINK_ITEM_MAX; i++)
    if (p_bright[i] > LINK_CFG_BRIGHT_MAX) return false;

  memcpy(cfg.item_bright, p_bright, sizeof(cfg.item_bright));
  memcpy(cfg.item_rgb,    p_rgb,    sizeof(cfg.item_rgb));

  return true;
}

bool linkCfgSetDrag(uint8_t speed, uint8_t flag)
{
  if (speed < 1 || speed > LINK_CFG_DRAG_SPEED_MAX) return false;

  // 기본값은 0 으로 적는다. 5 로 적으면 안 바꿨는데 "저장 안 함" 이 된다.
  cfg.drag_speed = (speed == LINK_CFG_DRAG_SPEED_DEF) ? 0 : speed;
  cfg.drag_flag  = flag & LINK_DRAG_ALL;
  return true;
}

uint8_t linkCfgGetDragSpeed(void)
{
  return (cfg.drag_speed == 0) ? LINK_CFG_DRAG_SPEED_DEF : cfg.drag_speed;
}

uint8_t linkCfgGetLedOn(void)
{
  uint8_t on = LINK_LED_ALL & ~LINK_LED_KEY & ~cfg.led_off;

  if (cfg.key_flash != 0) on |= LINK_LED_KEY;

  return on;
}

bool linkCfgSave(void)
{
  if (recWrite(&cfg) != true) return false;

  cfg_saved = cfg;
  return true;
}

void linkCfgRevert(void)
{
  cfg = cfg_saved;
}

void linkCfgDefault(void)
{
  linkCfgSetLed(cfg_default.bright, LINK_LED_ALL,
                (const uint8_t *)cfg_default.layer_rgb);
  cfgSetDefaultItem(&cfg);
  linkCfgSetDrag(LINK_CFG_DRAG_SPEED_DEF, 0);
}

bool linkCfgIsDirty(void)
{
  return memcmp(&cfg, &cfg_saved, sizeof(cfg)) != 0;
}


//-- 잠금 해제 조합 배우기
//

// 눌린 usage 를 모은다. 돌려주는 개수는 p_key 에 담은 것보다 클 수 있다.
static uint8_t capGetPressed(uint8_t *p_key)
{
  uint8_t n = 0;

  for (uint8_t r = 0; r < LINK_MATRIX_ROWS; r++)
  {
    uint16_t bits = linkGetRow(r);

    for (uint8_t c = 0; c < LINK_MATRIX_COLS; c++)
    {
      uint8_t usage = (uint8_t)((r << 4) | c);

      if ((bits & (1U << c)) == 0) continue;
      if (linkMouseIsUsage(usage)) continue;  // 웹에서 [변경] 을 클릭한 마우스일 수 있다
      if (usage < 0x04) continue;             // 0x01~0x03 은 롤오버 같은 오류 코드다

      if (n < LINK_CFG_UNLOCK_MAX) p_key[n] = usage;
      n++;
    }
  }

  return n;
}

void linkCfgCaptureStart(void)
{
  cap_state = LINK_CAP_WAIT;
  cap_start = millis();
  cap_hold  = cap_start;
  cap_cnt   = 0;
  is_mute   = true;
}

void linkCfgCaptureCancel(void)
{
  // is_mute 는 키를 다 뗐을 때 linkCfgUpdate() 가 푼다.
  cap_state = LINK_CAP_IDLE;
}

link_cap_t linkCfgCaptureGet(uint8_t *p_percent)
{
  uint32_t pct = 0;

  if (cap_state == LINK_CAP_DONE) pct = 100;
  if (cap_state == LINK_CAP_WAIT &&
      cap_cnt >= LINK_CFG_UNLOCK_MIN && cap_cnt <= LINK_CFG_UNLOCK_MAX)
  {
    pct = (millis() - cap_hold) * 100 / CAP_HOLD_MS;
    if (pct > 99) pct = 99;
  }

  *p_percent = (uint8_t)pct;
  return cap_state;
}

bool linkCfgIsMute(void)
{
  return is_mute;
}

void linkCfgUpdate(void)
{
  uint8_t key[LINK_CFG_UNLOCK_MAX];
  uint8_t cnt;

  if (is_mute != true) return;

  memset(key, 0, sizeof(key));
  cnt = capGetPressed(key);

  if (cap_state != LINK_CAP_WAIT)
  {
    // ★ 다 뗄 때까지 막아 둔다. 바로 풀면 아직 누르고 있는 키가 PC 에 찍힌다.
    if (cnt == 0) is_mute = false;
    return;
  }

  if (millis() - cap_start >= CAP_TIMEOUT_MS)
  {
    cap_state = LINK_CAP_FAIL;
    return;
  }

  // 하나라도 바뀌면 처음부터 다시 센다.
  if (cnt != cap_cnt || memcmp(key, cap_key, sizeof(key)) != 0)
  {
    cap_cnt  = cnt;
    cap_hold = millis();
    memcpy(cap_key, key, sizeof(key));
    return;
  }

  if (cnt < LINK_CFG_UNLOCK_MIN || cnt > LINK_CFG_UNLOCK_MAX) return;
  if (millis() - cap_hold < CAP_HOLD_MS) return;

  {
    // ★ 저장된 값에 조합만 얹어 쓴다.
    //   미리보기 중인 LED 값까지 딸려 저장되면 안 된다.
    link_cfg_t next = cfg_saved;

    next.unlock_cnt = cnt;
    memcpy(next.unlock_key, key, sizeof(key));

    if (recWrite(&next) != true)
    {
      cap_state = LINK_CAP_FAIL;
      return;
    }

    cfg_saved      = next;
    cfg.unlock_cnt = cnt;
    memcpy(cfg.unlock_key, key, sizeof(key));
    cap_state = LINK_CAP_DONE;
  }
}


#if CLI_USE(AP_CFG)
void cliCmd(cli_args_t *args)
{
  bool ret = false;

  if (args->argc == 1 && args->isStr(0, "info"))
  {
    link_cfg_t tmp;
    bool       found;
    uint32_t   idx = recScan(&tmp, &found);

    cliPrintf("bright    : %d %%\n", cfg.bright);
    cliPrintf("led on    : key %d  layer %d  caps %d  no-pc %d  no-kbd %d\n",
              !!(linkCfgGetLedOn() & LINK_LED_KEY),   !!(linkCfgGetLedOn() & LINK_LED_LAYER),
              !!(linkCfgGetLedOn() & LINK_LED_CAPS),  !!(linkCfgGetLedOn() & LINK_LED_NO_PC),
              !!(linkCfgGetLedOn() & LINK_LED_NO_KBD));
    for (int i = 0; i < LINK_CFG_LAYER_MAX; i++)
      cliPrintf("layer %d   : %02X%02X%02X\n", i,
                cfg.layer_rgb[i][0], cfg.layer_rgb[i][1], cfg.layer_rgb[i][2]);
    {
      const char *name[LINK_ITEM_MAX] = {"layer", "key", "caps", "no-pc", "no-kbd"};

      for (int i = 0; i < LINK_ITEM_MAX; i++)
      {
        cliPrintf("%-9s : %3d %%", name[i], cfg.item_bright[i]);
        if (i > 0) cliPrintf("  %02X%02X%02X", cfg.item_rgb[i-1][0], cfg.item_rgb[i-1][1], cfg.item_rgb[i-1][2]);
        cliPrintf("\n");
      }
    }
    cliPrintf("drag      : 속도 %d%s%s\n", linkCfgGetDragSpeed(),
              (cfg.drag_flag & LINK_DRAG_INVERT) ? ", 뒤집기" : "",
              (cfg.drag_flag & LINK_DRAG_NO_PAN) ? ", 세로만" : "");
    cliPrintf("unlock    :");
    for (int i = 0; i < cfg.unlock_cnt; i++) cliPrintf(" 0x%02X", cfg.unlock_key[i]);
    cliPrintf("\n");
    cliPrintf("flash     : %s, 기록 %d/%d%s\n", found ? "있음" : "없음 (기본값)",
              (int)idx, (int)CFG_REC_MAX, linkCfgIsDirty() ? ", 저장 안 함" : "");
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "bright"))
  {
    cfg.bright = (uint8_t)constrain(args->getData(1), 0, LINK_CFG_BRIGHT_MAX);
    cliPrintf("bright %d %% — 저장하려면 cfg save\n", cfg.bright);
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "save"))
  {
    cliPrintf("%s\n", linkCfgSave() ? "OK" : "fail");
    ret = true;
  }

  // 조합을 잊었을 때의 탈출구이기도 하다.
  if (args->argc == 1 && args->isStr(0, "reset"))
  {
    cfg = cfg_default;
    cliPrintf("%s\n", linkCfgSave() ? "OK" : "fail");
    ret = true;
  }

  if (ret != true)
  {
    cliPrintf("cfg info\n");
    cliPrintf("cfg bright 0~100\n");
    cliPrintf("cfg save\n");
    cliPrintf("cfg reset          전부 기본값으로 (잠금 해제 조합 포함)\n");
  }
}
#endif
