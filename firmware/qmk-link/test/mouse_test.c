/*
 * 마우스 시험 — 디스크립터를 풀고, 리포트를 받고, PC 로 나가는 데까지.
 *
 * ★ 펌웨어 소스 다섯을 그대로 컴파일한다.
 *     hid_mouse.c   디스크립터 · 리포트 해석
 *     usbh_hid.c    받는 쪽 (모드 전환 · 큐)
 *     link_mouse.c  모아서 넘기는 쪽
 *     link.c        가상 매트릭스
 *     usbd_hid.c    PC 로 나가는 큐
 *
 * ★ 이상하게 움직이는 마우스를 만나면
 *     보드 CLI 의 `usbh mouse` 출력에서 디스크립터와 리포트를 옮겨
 *     아래처럼 배열로 넣고 testParse() 에 한 줄 더한다. 보드도 그 마우스도 필요 없다.
 */
#include <stdlib.h>
#include "tusb.h"
#include "hid_mouse.h"
#include "usbh_hid.h"
#include "usbd_hid.h"
#include "link_mouse.h"
#include "link.h"
#include "link_cfg.h"
#include "qmk/qmk.h"

static int fail_cnt = 0;
#define CHECK(c) do { if (!(c)) { printf("  실패 %d행 : %s\n", __LINE__, #c); fail_cnt++; } } while (0)

void tuh_hid_mount_cb(uint8_t, uint8_t, uint8_t const *, uint16_t);
void tuh_hid_umount_cb(uint8_t, uint8_t);
void tuh_hid_report_received_cb(uint8_t, uint8_t, uint8_t const *, uint16_t);
void tuh_hid_set_protocol_complete_cb(uint8_t, uint8_t, uint8_t);


//-- 디스크립터
//

// HID 1.11 부록 E.10 의 3버튼 마우스
static const uint8_t desc_3btn[] = {
  0x05,0x01,0x09,0x02,0xA1,0x01,0x09,0x01,0xA1,0x00,0x05,0x09,0x19,0x01,0x29,0x03,
  0x15,0x00,0x25,0x01,0x95,0x03,0x75,0x01,0x81,0x02,0x95,0x01,0x75,0x05,0x81,0x01,
  0x05,0x01,0x09,0x30,0x09,0x31,0x15,0x81,0x25,0x7F,0x75,0x08,0x95,0x02,0x81,0x06,
  0xC0,0xC0 };

// 키보드(ID 1) 뒤에 마우스(ID 2) — 16버튼 · 12비트 X/Y · 휠 · 가로 휠. 무선 수신기에 흔한 모양
static const uint8_t desc_12bit[] = {
  0x05,0x01,0x09,0x06,0xA1,0x01,0x85,0x01,0x95,0x08,0x75,0x01,0x15,0x00,0x25,0x01,
  0x05,0x07,0x19,0xE0,0x29,0xE7,0x81,0x02,0x95,0x06,0x75,0x08,0x26,0xFF,0x00,0x19,
  0x00,0x29,0xFF,0x81,0x00,0xC0,
  0x05,0x01,0x09,0x02,0xA1,0x01,0x85,0x02,0x09,0x01,0xA1,0x00,0x05,0x09,0x19,0x01,
  0x29,0x10,0x15,0x00,0x25,0x01,0x95,0x10,0x75,0x01,0x81,0x02,0x05,0x01,0x16,0x01,
  0xF8,0x26,0xFF,0x07,0x75,0x0C,0x95,0x02,0x09,0x30,0x09,0x31,0x81,0x06,0x15,0x81,
  0x25,0x7F,0x75,0x08,0x95,0x01,0x09,0x38,0x81,0x06,0x95,0x01,0x05,0x0C,0x0A,0x38,
  0x02,0x81,0x06,0xC0,0xC0 };

// ID 없음 · 5버튼 · 16비트 X/Y · 휠. 게이밍 마우스에 흔한 모양
static const uint8_t desc_16bit[] = {
  0x05,0x01,0x09,0x02,0xA1,0x01,0x09,0x01,0xA1,0x00,0x05,0x09,0x19,0x01,0x29,0x05,
  0x15,0x00,0x25,0x01,0x95,0x05,0x75,0x01,0x81,0x02,0x95,0x01,0x75,0x03,0x81,0x03,
  0x05,0x01,0x09,0x30,0x09,0x31,0x16,0x01,0x80,0x26,0xFF,0x7F,0x75,0x10,0x95,0x02,
  0x81,0x06,0x09,0x38,0x15,0x81,0x25,0x7F,0x75,0x08,0x95,0x01,0x81,0x06,0xC0,0xC0 };

// 버튼과 이동이 다른 리포트 (ID 1 / ID 2)
static const uint8_t desc_split[] = {
  0x05,0x01,0x09,0x02,0xA1,0x01,0x85,0x01,0x05,0x09,0x19,0x01,0x29,0x08,0x15,0x00,
  0x25,0x01,0x95,0x08,0x75,0x01,0x81,0x02,0x85,0x02,0x05,0x01,0x09,0x30,0x09,0x31,
  0x15,0x81,0x25,0x7F,0x75,0x08,0x95,0x02,0x81,0x06,0xC0 };

// 절대 좌표 (태블릿). 마우스로 받으면 안 된다
static const uint8_t desc_abs[] = {
  0x05,0x01,0x09,0x02,0xA1,0x01,0x05,0x01,0x09,0x30,0x09,0x31,0x15,0x00,0x26,0xFF,
  0x7F,0x75,0x10,0x95,0x02,0x81,0x02,0xC0 };


//-- 흉내
//
static uint32_t now_us = 0;
static uint8_t  itf_protocol[CFG_TUH_HID];
static int      set_cnt    = 0;
static bool     set_ok     = true;

uint32_t time_us_32(void) { return now_us; }
uint32_t millis(void)     { return now_us / 1000; }

bool tuh_descriptor_get_product_string(uint8_t d, uint16_t l, void *b, uint16_t n, void (*cb)(tuh_xfer_t *), uintptr_t u)
{ (void)d; (void)l; (void)b; (void)n; (void)cb; (void)u; return false; }
uint8_t tuh_hid_interface_protocol(uint8_t d, uint8_t i) { (void)d; return itf_protocol[i]; }
bool tuh_vid_pid_get(uint8_t d, uint16_t *v, uint16_t *p) { *v = 0x1000 + d; *p = d; return true; }
uint8_t tuh_hid_parse_report_descriptor(tuh_hid_report_info_t *a, uint8_t c, const uint8_t *p, uint16_t n)
{ (void)a; (void)c; (void)p; (void)n; return 0; }
bool tuh_hid_receive_report(uint8_t d, uint8_t i) { (void)d; (void)i; return true; }
bool tuh_hid_set_protocol(uint8_t d, uint8_t i, uint8_t p) { (void)d; (void)i; (void)p; set_cnt++; return set_ok; }

// PC 쪽. 1ms 에 하나씩 가져간다
static bool     pc_ready = true, pc_suspend = false;
static int      pc_cnt;
static struct { uint8_t buttons; int16_t x, y; int8_t v, h; } pc_log[4096];
static int32_t  pc_x, pc_y, pc_v, pc_h;

bool tud_hid_n_ready(uint8_t itf) { (void)itf; return pc_ready; }
bool tud_hid_n_report(uint8_t itf, uint8_t id, const void *p, uint16_t len)
{
  const uint8_t *d = p;
  CHECK(itf == HID_ITF_EXTRA && id == HID_REPORT_ID_MOUSE && len == 9);
  pc_log[pc_cnt].buttons = d[0];
  pc_log[pc_cnt].x = (int16_t)(d[3] | d[4] << 8);
  pc_log[pc_cnt].y = (int16_t)(d[5] | d[6] << 8);
  pc_log[pc_cnt].v = (int8_t)d[7];
  pc_log[pc_cnt].h = (int8_t)d[8];
  pc_x += pc_log[pc_cnt].x; pc_y += pc_log[pc_cnt].y; pc_v += pc_log[pc_cnt].v; pc_h += pc_log[pc_cnt].h;
  pc_cnt++;
  pc_ready = false;
  return true;
}
bool tud_hid_n_mouse_report(uint8_t a, uint8_t b, uint8_t c, int8_t d, int8_t e, int8_t f, int8_t g)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; return false; }
uint8_t tud_hid_n_get_protocol(uint8_t itf) { (void)itf; return 1; }
bool tud_mounted(void)   { return true; }
bool tud_suspended(void) { return pc_suspend; }
void tud_task(void)      { now_us += 50; if (now_us % 1000 == 0) pc_ready = true; }

const uint8_t *usbdHidGetReportDesc(uint8_t itf, uint16_t *p_len) { (void)itf; *p_len = 0; return NULL; }

//-- QMK 흉내. 매트릭스가 바뀌면 읽고, 마우스 버튼 자리면 리포트를 낸다
static bool     is_qmk_on = false, is_pass = false;
static bool     is_scan = true;                   // QMK 가 바빠 스캔을 못 하는 상황용
static uint16_t keymap[256];
static uint16_t row_pre[16];
static uint8_t  mk_buttons = 0;
static int      key_down[256], key_up[256];
static uint32_t key_time[256], key_hold_min;

bool     qmkIsOn(void)          { return is_qmk_on; }
bool     qmkIsPassthrough(void) { return is_pass; }
uint16_t qmkGetKeycode(uint8_t u) { return keymap[u]; }
void     ledStatusKeyEvent(void) { }

static link_cfg_t cfg;
static uint8_t    drag_speed = 5;
const link_cfg_t *linkCfgGet(void)  { return &cfg; }
uint8_t linkCfgGetDragSpeed(void)   { return drag_speed; }

static void qmkScan(void)
{
  if (!is_qmk_on || is_pass || !is_scan || !linkIsChanged()) return;
  for (int r=0; r<16; r++)
  {
    uint16_t diff = linkGetRow(r) ^ row_pre[r];
    row_pre[r] = linkGetRow(r);
    for (int c=0; c<16; c++)
    {
      uint8_t u = r*16 + c;
      bool    d = linkGetRow(r) >> c & 1;
      if (!(diff >> c & 1)) continue;
      if (keymap[u] >= 0xD1 && keymap[u] <= 0xD8)
      {
        uint8_t bit = 1 << (keymap[u] - 0xD1);
        mk_buttons = d ? mk_buttons | bit : mk_buttons & ~bit;
        const uint8_t rp[10] = { HID_REPORT_ID_MOUSE, mk_buttons };
        usbdHidSendExtra(rp, 10);
        continue;
      }
      if (keymap[u] >= 0x7E00 && keymap[u] <= 0x7E01) { linkMouseDragKey(keymap[u] - 0x7E00, d); continue; }
      if (d) { key_down[u]++; key_time[u] = now_us; }
      else   { key_up[u]++; if (now_us - key_time[u] < key_hold_min) key_hold_min = now_us - key_time[u]; }
    }
  }
  linkClearChanged();
}

static void core0(void) { usbdHidUpdate(); linkMouseUpdate(); qmkScan(); }
static void run(int ms)
{
  for (int i=0; i<ms; i++) { now_us += 1000; pc_ready = !pc_suspend; usbhHidTask(); core0(); }
}
static void pcReset(void) { pc_cnt = 0; pc_x = pc_y = pc_v = pc_h = 0; }
static void boot(void)
{
  // 앞 시나리오가 누르고 있던 것을 다 뗀다. 뽑히면 떨어지는 것도 여기서 본다
  for (int i=0; i<CFG_TUH_HID; i++) tuh_hid_umount_cb(1, i);
  is_scan = true; pc_suspend = false;
  run(20);
  CHECK(mk_buttons == 0 && linkGetKeyCount() == 0);
  linkInit();
  memset(row_pre, 0, sizeof(row_pre)); memset(key_down, 0, sizeof(key_down)); memset(key_up, 0, sizeof(key_up));
  for (int i=0; i<256; i++) keymap[i] = i;
  key_hold_min = UINT32_MAX; is_scan = true;
  usbhHidInit();
  for (int i=0; i<CFG_TUH_HID; i++) tuh_hid_umount_cb(1, i);
  pc_suspend = false; set_ok = true; set_cnt = 0;
  run(20);
  pcReset();
}
// 그 버튼 상태로 움직인 거리. QMK 를 거치면 누름과 이동이 다른 리포트로 나간다
static int32_t movedX(uint8_t buttons)
{
  int32_t sum = 0;
  for (int i=0; i<pc_cnt; i++) if (pc_log[i].buttons == buttons) sum += pc_log[i].x;
  return sum;
}
static bool isSeq(const uint8_t *p, int n)        // 버튼 상태가 이 순서로 바뀌었나
{
  int k = 0;
  for (int i=0; i<pc_cnt; i++)
  {
    if (k > 0 && pc_log[i].buttons == p[k-1]) continue;
    if (k >= n || pc_log[i].buttons != p[k]) return false;
    k++;
  }
  return k == n;
}
#define SEQ(...) isSeq((const uint8_t[]){ __VA_ARGS__ }, sizeof((uint8_t[]){ __VA_ARGS__ }))
static void rx(int i, const uint8_t *p, int n) { tuh_hid_report_received_cb(1, i, p, n); }
#define RX(i, ...) do { const uint8_t d_[] = { __VA_ARGS__ }; rx(i, d_, sizeof(d_)); } while (0)


//-- 시험
//
static void testParse(void)
{
  hid_mouse_layout_t l;
  hid_mouse_event_t  e = {0, };

  printf("1. 디스크립터 해석\n");

  CHECK(hidMouseParse(&l, desc_3btn, sizeof(desc_3btn)));
  CHECK(l.button.size == 3 && l.x.offset == 8 && l.y.offset == 16 && l.wheel.size == 0 && l.report_bits == 24);

  CHECK(hidMouseParse(&l, desc_12bit, sizeof(desc_12bit)));
  CHECK(l.x.report_id == 2 && l.button.size == 8 && l.x.offset == 16 && l.x.size == 12 && l.y.offset == 28);
  CHECK(l.wheel.offset == 40 && l.pan.offset == 48);
  {
    const uint8_t r[] = { 0x02, 0x01,0x82, 0,0,0, 0, 0 };   // 버튼 1 · 10 · 16
    CHECK(l.button_all == 16 && hidMouseGetRawButtons(&l, r, sizeof(r)) == 0x8201);
    CHECK(hidMouseDecode(&l, r, sizeof(r), &e) && e.buttons == 0x01);
  }
  {
    // 버튼 4+5, x = -1, y = 5, 휠 -1, 가로 +2
    const uint8_t r[] = { 0x02, 0x18,0x00, 0xFF,0x5F,0x00, 0xFF, 0x02 };
    CHECK(hidMouseDecode(&l, r, sizeof(r), &e));
    CHECK(e.buttons == 0x18 && e.x == -1 && e.y == 5 && e.wheel == -1 && e.pan == 2);
    const uint8_t k[] = { 0x01, 0,0,4,0,0,0,0 };       // 키보드 리포트
    CHECK(hidMouseDecode(&l, k, sizeof(k), &e) == false);
  }

  CHECK(hidMouseParse(&l, desc_16bit, sizeof(desc_16bit)));
  {
    const uint8_t r[] = { 0x10, 0x18,0xFC, 0xE8,0x03, 0x01 };
    CHECK(hidMouseDecode(&l, r, sizeof(r), &e));
    CHECK(e.buttons == 0x10 && e.x == -1000 && e.y == 1000 && e.wheel == 1);
    CHECK(hidMouseDecode(&l, r, 3, &e) && e.x == -1000 && e.y == 0);   // 잘린 리포트
  }

  CHECK(hidMouseParse(&l, desc_split, sizeof(desc_split)));
  {
    const uint8_t b[] = { 0x01, 0x01 }, m[] = { 0x02, 5, 0xFB };
    e.buttons = 0;
    CHECK(hidMouseDecode(&l, b, 2, &e) && e.buttons == 1 && e.x == 0);
    CHECK(hidMouseDecode(&l, m, 3, &e) && e.buttons == 1 && e.x == 5 && e.y == -5);  // 끌기 유지
  }

  CHECK(hidMouseParse(&l, desc_abs, sizeof(desc_abs)) == false);
  CHECK(hidMouseParse(&l, NULL, 0) == false);
}

// 망가진 디스크립터로 죽지 않는가. 주소 검사(ASan)가 범위를 넘는 것을 잡는다
static void testFuzz(void)
{
  const struct { const uint8_t *p; int n; } src[] = {
    { desc_3btn, sizeof(desc_3btn) }, { desc_12bit, sizeof(desc_12bit) },
    { desc_16bit, sizeof(desc_16bit) }, { desc_split, sizeof(desc_split) } };

  printf("2. 망가진 디스크립터 20만 개\n");
  srand(1);
  for (int k=0; k<200000; k++)
  {
    int      s = rand() % 4, n = 1 + rand() % src[s].n;
    uint8_t *p = malloc(n), r[16];
    uint8_t  len = rand() % 17;
    hid_mouse_layout_t l;
    hid_mouse_event_t  e = {0, };

    memcpy(p, src[s].p, n);
    for (int i=rand()%6; i>0; i--) p[rand()%n] = rand();
    for (int i=0; i<16; i++) r[i] = rand();
    hidMouseParse(&l, p, n);
    hidMouseDecode(&l, r, len, &e);
    hidMouseGetRawButtons(&l, r, len);
    hidMouseIsMatch(&l, r, len);
    free(p);
  }
}

static void testSwitch(void)
{
  usbh_mouse_diag_t d;

  printf("3. boot -> report 전환\n");
  boot();
  itf_protocol[0] = HID_ITF_PROTOCOL_MOUSE;
  tuh_hid_mount_cb(1, 0, desc_12bit, sizeof(desc_12bit));

  RX(0, 0x01, 3, 4);                       // 전환 전에는 boot 로 푼다
  run(5);
  CHECK(SEQ(1) && pc_x == 3);
  RX(0, 0, 0, 0);
  run(5);

  CHECK(set_cnt == 0);                     // 열거가 잠잠해질 때까지 안 던진다
  run(310);
  CHECK(set_cnt == 1);
  pcReset();
  RX(0, 0x02, 0,0, 1,0,0, 0,0);            // 답을 기다리는 중 — 버린다
  run(3);
  CHECK(pc_cnt == 0);
  tuh_hid_set_protocol_complete_cb(1, 0, HID_PROTOCOL_REPORT);
  RX(0, 0x02, 0x10,0, 7,0,0, 0,0);
  run(3);
  CHECK(pc_log[0].buttons == 0x10 && pc_x == 7);
  run(1000);
  CHECK(set_cnt == 1);
  CHECK(usbhHidGetMouseDiag(0, &d) && d.is_report && d.desc_len == sizeof(desc_12bit) && d.raw_len == 8);

  // 끝내 답이 없는 장치 — 마우스가 멎으면 안 되고 모양으로 가려낸다
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  run(4000);
  CHECK(set_cnt == 5);
  RX(0, 0x08, 0x2C,0x01, 0,0, 0);
  run(3);
  CHECK(SEQ(8) && pc_x == 300);

  // 거절했고 boot 모양으로 계속 오는 장치
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  for (int i=0; i<5; i++) { run(310); tuh_hid_set_protocol_complete_cb(1, 0, HID_PROTOCOL_BOOT); }
  RX(0, 0x01, 0xFE, 2);
  run(3);
  CHECK(SEQ(1) && pc_x == -2 && pc_y == 2);
}

static void testFlow(void)
{
  int32_t sx = 0;

  printf("4. 1000Hz · core0 이 50ms 멈춰도 이동과 버튼이 안 사라진다\n");
  boot();
  itf_protocol[0] = HID_ITF_PROTOCOL_NONE;
  itf_protocol[1] = HID_ITF_PROTOCOL_KEYBOARD;
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  tuh_hid_mount_cb(1, 1, NULL, 0);

  for (int t=0; t<500; t++)
  {
    int16_t x = 400;
    RX(0, (t < 260) ? 1 : 0, x & 0xFF, x >> 8, 0,0, 0);
    sx += x;
    if (t == 230) RX(1, 0,0,4,0,0,0,0,0);
    if (t == 235) RX(1, 0,0,0,0,0,0,0,0);
    now_us += 1000; pc_ready = true;
    usbhHidTask();
    if (t < 200 || t >= 250) core0();      // 200~249 는 플래시를 쓰는 중
  }
  run(50);
  CHECK(pc_x == sx);
  CHECK(SEQ(1, 0) && movedX(1) == 260*400);
  CHECK(usbhHidGetDropCount() == 0);
  {
    usbh_hid_report_t r;
    CHECK(usbhHidGetReport(&r) && r.data[2] == 4);
    CHECK(usbhHidGetReport(&r) && r.data[2] == 0);
  }

  printf("5. 누르기 전 이동과 누른 뒤 이동이 안 섞인다\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  RX(0, 0, 10,0, 0,0, 0); RX(0, 0, 10,0, 0,0, 0);
  RX(0, 1, 5,0, 0,0, 0);
  RX(0, 0, 0,0, 0,0, 0);
  run(20);
  CHECK(SEQ(0, 1, 0) && pc_log[0].x == 20 && movedX(1) == 5 && pc_x == 25);

  printf("6. 누른 채 뽑으면 버튼이 떨어진다 · 두 대는 합쳐진다\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  tuh_hid_mount_cb(2, 2, desc_3btn, sizeof(desc_3btn));
  RX(0, 1, 0,0, 0,0, 0);
  run(3);
  RX(2, 2, 1, 0);
  run(3);
  CHECK(pc_log[pc_cnt-1].buttons == 3);
  RX(0, 5, 0,0, 0,0, 0);                   // 큐에 남은 채로 뽑힌다
  tuh_hid_umount_cb(1, 0);
  run(5);
  CHECK(pc_log[pc_cnt-1].buttons == 2);

  printf("7. PC 가 자는 동안의 이동은 버린다\n");
  RX(2, 0, 0, 0);
  run(3);
  pcReset(); pc_suspend = true; pc_ready = false;
  for (int i=0; i<200; i++) { RX(2, 0, 9, 0); run(1); }
  pc_suspend = false;
  run(20);
  CHECK(pc_x == 0);
}

static void testMap(void)
{
  int n;

  printf("8. 버튼을 다른 키로 · 빠른 클릭\n");
  boot();
  itf_protocol[0] = HID_ITF_PROTOCOL_NONE;
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  keymap[0xD4] = 0x04;                                  // 버튼 4 -> A
  is_scan = false;                                      // QMK 가 바쁜 동안 누름 · 뗌이 다 온다
  RX(0, 8, 0,0, 0,0, 0); RX(0, 0, 0,0, 0,0, 0);
  run(5);
  is_scan = true;
  run(5);
  CHECK(key_down[0xD4] == 1 && key_up[0xD4] == 1);
  for (int i=0; i<pc_cnt; i++) CHECK(pc_log[i].buttons == 0);

  {
    uint8_t b, c[LINK_MOUSE_COUNT_MAX], c2[LINK_MOUSE_COUNT_MAX];
    linkMouseGetState(&b, c);
    RX(0, 0x10, 0,0, 0,0, 2); RX(0, 0, 0,0, 0,0, 0xFF); RX(0, 1, 0,0, 0,0, 0);
    run(5);
    linkMouseGetState(&b, c2);
    CHECK(b == 1 && (uint8_t)(c2[4]-c[4]) == 1 && (uint8_t)(c2[0]-c[0]) == 1 && c2[3] == c[3]);
    CHECK((uint8_t)(c2[8]-c[8]) == 2 && (uint8_t)(c2[9]-c[9]) == 1);
  }

  printf("9. 키보드로 누른 마우스 버튼으로 끌기\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  keymap[0x04] = 0xD1;                                  // 키보드 A -> 버튼 1
  { const uint8_t k[8] = { 0,0,4 }; linkSetKeyboardReport(5, k, 8); }
  run(3);
  n = pc_cnt;
  RX(0, 0, 9,0, 0,0, 0);
  run(3);
  CHECK(pc_cnt == n + 1 && pc_log[n].buttons == 1 && pc_log[n].x == 9);
  { const uint8_t k[8] = { 0 }; linkSetKeyboardReport(5, k, 8); }
  run(3);
  CHECK(pc_log[pc_cnt-1].buttons == 0);

  printf("10. 휠 — 그대로 · 방향 뒤집기 · 키로 바꾸기\n");
  pcReset();
  RX(0, 0, 0,0, 0,0, 100);
  run(3);
  CHECK(pc_v == 100 && key_down[0xD9] == 0);            // 칸 수가 그대로 간다
  keymap[0xD9] = 0xDA; keymap[0xDA] = 0xD9;
  RX(0, 0, 0,0, 0,0, 3);
  run(3);
  CHECK(pc_v == 97);
  keymap[0xD9] = 0xA9; keymap[0xDA] = 0xAA;             // 볼륨
  RX(0, 0, 0,0, 0,0, 1); RX(0, 0, 0,0, 0,0, 1); RX(0, 0, 0,0, 0,0, 1);
  run(100);
  CHECK(key_down[0xD9] == 3 && key_up[0xD9] == 3 && key_hold_min >= 8000);
  CHECK(pc_v == 97);
  for (int i=0; i<200; i++) RX(0, 0, 0,0, 0,0, 1);      // 무한 휠
  run(20);
  RX(0, 0, 0,0, 0,0, 0xFF);                             // 거꾸로 한 칸
  run(300);
  CHECK(key_down[0xD9] - 3 <= 9 && key_down[0xDA] == 1);
  CHECK(key_down[0xD9] == key_up[0xD9] && key_down[0xDA] == key_up[0xDA]);

  printf("10b. 확인 모드 — 클릭 · 휠만 막는다\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  {
    uint8_t b, c[LINK_MOUSE_COUNT_MAX], c2[LINK_MOUSE_COUNT_MAX];

    RX(0, 2, 0,0, 0,0, 0);                              // 막기 전부터 누르던 버튼 2
    run(3);
    linkMouseGetState(&b, c);
    linkMouseMute(true);
    RX(0, 2|8, 5,0, 0,0, 3);
    run(3);
    linkMouseGetState(&b, c2);
    CHECK(b == 10 && (uint8_t)(c2[3]-c[3]) == 1 && (uint8_t)(c2[8]-c[8]) == 3);
    CHECK(movedX(2) == 5 && pc_v == 0 && SEQ(2));       // 이동만 간다
    RX(0, 8, 0,0, 0,0, 0);
    run(3);
    CHECK(SEQ(2, 0));                                   // 누르던 것의 뗌은 간다
    linkMouseMute(false);
    RX(0, 8, 1,0, 0,0, 0);
    run(3);
    CHECK(SEQ(2, 0));                                   // 풀려도 계속 누르던 것은 안 간다
    RX(0, 0, 0,0, 0,0, 0); RX(0, 8, 0,0, 0,0, 0);
    run(5);
    CHECK(SEQ(2, 0, 8));
    RX(0, 0, 0,0, 0,0, 0);
    linkMouseMute(true);
    run(1100);                                          // 저절로 풀린다
    RX(0, 1, 0,0, 0,0, 1);
    run(5);
    CHECK(SEQ(2, 0, 8, 0, 1) && pc_v == 1);
  }

  printf("10c. 드래그 스크롤\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  keymap[0xD4] = 0x7E00;                                // 버튼 4 = 누르는 동안
  keymap[0xD5] = 0x7E01;                                // 버튼 5 = 켜고 끄기
#define MOVE(b, x, y) RX(0, b, (x)&0xFF,((x)>>8)&0xFF, (y)&0xFF,((y)>>8)&0xFF, 0)
  MOVE(0, 7, 0); MOVE(8, 0, 0);
  for (int i=0; i<100; i++) { MOVE(8, 1, 4); run(1); }  // 400 아래, 옆으로 100 샘
  run(5);
  CHECK(pc_x == 7 && pc_y == 0 && pc_v == -10 && pc_h == 0 && SEQ(0));
  for (int i=0; i<10; i++) MOVE(8, -40, 0);
  run(5);
  CHECK(pc_h == -10 && pc_v == -10);
  MOVE(9, 0, -80);                                      // 스크롤 중에도 클릭은 된다
  run(5);
  CHECK(pc_v == -8 && SEQ(0, 1));
  MOVE(0, 0, 0); MOVE(0, 5, 6); run(5);                 // 떼면 커서로 돌아온다
  CHECK(pc_x == 12 && pc_y == 6 && pc_v == -8);

  pcReset();
  MOVE(16, 0, 0); MOVE(0, 0, 0); MOVE(0, 0, 400); run(5);
  CHECK(pc_v == -10 && pc_y == 0 && linkMouseIsDrag());
  cfg.drag_flag = LINK_DRAG_INVERT | LINK_DRAG_NO_PAN;
  MOVE(0, 400, 0); MOVE(0, 0, 400); run(5);
  CHECK(pc_v == 0 && pc_h == 0 && pc_x == 0);
  cfg.drag_flag = 0;
  drag_speed = 9; MOVE(0, 0, 30000); run(60);           // 한 리포트에 못 담는 양
  CHECK(pc_v == -3000);
  drag_speed = 5;
  linkMouseMute(true); MOVE(0, 9, 0); run(3);           // 확인 모드에서는 커서가 움직인다
  CHECK(pc_x == 9);
  linkMouseMute(false);
  MOVE(8, 0, 0); MOVE(0, 0, 0); run(5);                 // 누르는 키로도 토글이 풀린다
  CHECK(linkMouseIsDrag() == false);
  MOVE(16, 0, 0); MOVE(0, 0, 0); run(5);
  CHECK(linkMouseIsDrag());
  is_pass = true; run(2);                               // 패스스루로 가면 꺼진다
  CHECK(linkMouseIsDrag() == false);
  is_pass = false; run(2);
  MOVE(8, 0, 0); run(3);
  CHECK(linkMouseIsDrag());
  tuh_hid_umount_cb(1, 0); run(5);                      // 누른 채 뽑아도 풀린다
  CHECK(linkMouseIsDrag() == false);

  printf("11. 누른 채 패스스루를 켜고 끈다\n");
  boot();
  tuh_hid_mount_cb(1, 0, desc_16bit, sizeof(desc_16bit));
  RX(0, 1, 0,0, 0,0, 0);
  run(3);
  is_pass = true;
  run(3);
  CHECK(linkGetKeyCount() == 0);
  RX(0, 2, 4,0, 0,0, 0);
  run(3);
  CHECK(pc_log[pc_cnt-1].buttons == 2 && linkGetKeyCount() == 0);
  RX(0, 0, 0,0, 0,0, 0);
  run(3);
  CHECK(pc_log[pc_cnt-1].buttons == 0);
  is_pass = false;
  mk_buttons = 0;
  run(3);
}

int main(void)
{
  usbdHidInit();
  testParse();
  testFuzz();
  for (int i=0; i<2; i++)
  {
    is_qmk_on = i;
    printf(i ? "-- QMK 를 거칠 때\n" : "-- 바로 넘길 때 (패스스루)\n");
    testSwitch();
    testFlow();
  }
  testMap();
  printf(fail_cnt ? "마우스 시험 : 실패 %d\n" : "마우스 시험 : 모두 통과\n", fail_cnt);
  return fail_cnt != 0;
}
