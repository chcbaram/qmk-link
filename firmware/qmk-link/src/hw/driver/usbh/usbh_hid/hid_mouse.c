#include "hid_mouse.h"
#include <string.h>


#define USAGE_MAX         32      // 한 항목에 붙는 usage. 넘는 것은 모르는 것으로 친다
#define REPORT_ID_MAX     16      // 한 인터페이스가 쓰는 리포트 ID 개수
#define GLOBAL_STACK_MAX  4       // Push / Pop

#define USAGE(page, id)   (((uint32_t)(page) << 16) | (id))

#define USAGE_MOUSE       USAGE(0x01, 0x02)
#define USAGE_X           USAGE(0x01, 0x30)
#define USAGE_Y           USAGE(0x01, 0x31)
#define USAGE_WHEEL       USAGE(0x01, 0x38)
#define USAGE_AC_PAN      USAGE(0x0C, 0x0238)
#define USAGE_BUTTON_1    USAGE(0x09, 1)

#define INPUT_CONSTANT    (1<<0)
#define INPUT_VARIABLE    (1<<1)
#define INPUT_RELATIVE    (1<<2)


typedef struct
{
  uint16_t usage_page;
  uint8_t  report_id;
  uint32_t report_size;
  uint32_t report_count;
} global_t;

typedef struct
{
  uint32_t usage[USAGE_MAX];
  uint8_t  usage_cnt;
  bool     is_over;               // USAGE_MAX 를 넘겼다
  uint32_t usage_min;
} local_t;

typedef struct
{
  uint8_t  id;
  uint32_t bits;
} report_t;


static uint32_t localUsage(const local_t *p_local, uint32_t index)
{
  if (index < p_local->usage_cnt) return p_local->usage[index];

  // 항목이 usage 보다 많으면 마지막 usage 가 되풀이된다 (HID 1.11 6.2.2.8)
  if (p_local->usage_cnt == 0 || p_local->is_over) return 0;
  return p_local->usage[p_local->usage_cnt - 1];
}

static void localAdd(local_t *p_local, uint32_t usage)
{
  if (p_local->usage_cnt >= USAGE_MAX)
  {
    p_local->is_over = true;
    return;
  }
  p_local->usage[p_local->usage_cnt++] = usage;
}

static void setField(hid_mouse_field_t *p_field, uint8_t id, uint32_t offset, uint32_t size)
{
  if (p_field->size != 0) return;             // 먼저 나온 것을 쓴다
  if (size == 0 || size > 32) return;
  if (offset > UINT16_MAX) return;

  p_field->report_id = id;
  p_field->offset    = (uint16_t)offset;
  p_field->size      = (uint8_t)size;
}

static void addInput(hid_mouse_layout_t *p_layout, const global_t *p_global,
                     const local_t *p_local, uint32_t offset, uint32_t flags)
{
  uint8_t  id   = p_global->report_id;
  uint32_t size = p_global->report_size;

  if (flags & INPUT_CONSTANT) return;
  if ((flags & INPUT_VARIABLE) == 0) return;

  // usage 가 끝나면 볼 것이 없다. 엉터리 count 에 오래 묶이지 않게 한다.
  for (uint32_t i=0; i<p_global->report_count && i<USAGE_MAX; i++)
  {
    uint32_t usage = localUsage(p_local, i);
    uint32_t bit   = offset + i*size;

    if ((usage >> 16) == 0x09 && size == 1)
    {
      hid_mouse_field_t *p_btn = &p_layout->button;

      if (usage == USAGE_BUTTON_1)
      {
        if (p_btn->size == 0) p_layout->button_all = 1;
        setField(p_btn, id, bit, 1);
      }
      else if (p_btn->size > 0 && p_layout->button_all < 32 &&
               p_btn->report_id == id &&
               usage == USAGE_BUTTON_1 + p_layout->button_all &&
               bit == (uint32_t)p_btn->offset + p_layout->button_all)
      {
        p_layout->button_all++;               // 바로 이어지는 버튼만 묶는다
        if (p_btn->size < 8) p_btn->size++;   // 쓰는 것은 8개까지
      }
      continue;
    }

    // 절대 좌표(태블릿 · 터치)는 마우스 이동이 아니다.
    if ((flags & INPUT_RELATIVE) == 0) continue;

    if (usage == USAGE_X)      setField(&p_layout->x,     id, bit, size);
    if (usage == USAGE_Y)      setField(&p_layout->y,     id, bit, size);
    if (usage == USAGE_WHEEL)  setField(&p_layout->wheel, id, bit, size);
    if (usage == USAGE_AC_PAN) setField(&p_layout->pan,   id, bit, size);
  }
}

bool hidMouseParse(hid_mouse_layout_t *p_layout, const uint8_t *p_desc, uint16_t len)
{
  global_t global = {0, };
  global_t stack[GLOBAL_STACK_MAX];
  uint8_t  stack_cnt = 0;
  local_t  local;
  report_t report[REPORT_ID_MAX];
  uint8_t  report_cnt = 0;
  uint32_t depth      = 0;
  bool     is_mouse   = false;                // Mouse 컬렉션 안인가
  uint16_t pos        = 0;

  memset(p_layout, 0, sizeof(*p_layout));
  memset(&local, 0, sizeof(local));

  if (p_desc == NULL) return false;

  while (pos < len)
  {
    uint8_t  head = p_desc[pos++];
    uint8_t  size = head & 0x03;
    uint8_t  type = (head >> 2) & 0x03;
    uint8_t  tag  = head >> 4;
    uint32_t data = 0;

    if (head == 0xFE)                         // long item. 쓰는 곳이 없다. 건너뛴다
    {
      if (pos >= len) break;
      pos += 2 + p_desc[pos];
      continue;
    }

    if (size == 3) size = 4;
    if (pos + size > len) break;              // 잘린 디스크립터
    for (int i=0; i<size; i++) data |= (uint32_t)p_desc[pos + i] << (8*i);
    pos += size;

    if (type == 0)                            // Main
    {
      if (tag == 0x0A)                        // Collection
      {
        if (depth == 0) is_mouse = (localUsage(&local, 0) == USAGE_MOUSE);
        depth++;
      }
      else if (tag == 0x0C)                   // End Collection
      {
        if (depth > 0) depth--;
        if (depth == 0) is_mouse = false;
      }
      else if (tag == 0x08)                   // Input
      {
        report_t *p_report = NULL;

        // 비트 위치는 리포트 ID 마다 따로 센다.
        for (int i=0; i<report_cnt; i++)
        {
          if (report[i].id == global.report_id) p_report = &report[i];
        }
        if (p_report == NULL && report_cnt < REPORT_ID_MAX)
        {
          p_report = &report[report_cnt++];
          p_report->id   = global.report_id;
          p_report->bits = 0;
        }
        if (p_report != NULL)
        {
          if (is_mouse) addInput(p_layout, &global, &local, p_report->bits, data);
          p_report->bits += global.report_size * global.report_count;
        }
      }
      memset(&local, 0, sizeof(local));       // Local 은 Main 하나에만 붙는다
    }
    else if (type == 1)                       // Global
    {
      switch (tag)
      {
        case 0x00: global.usage_page   = (uint16_t)data; break;
        case 0x07: global.report_size  = data;           break;
        case 0x08: global.report_id    = (uint8_t)data;  break;
        case 0x09: global.report_count = data;           break;
        case 0x0A: if (stack_cnt < GLOBAL_STACK_MAX) stack[stack_cnt++] = global; break;
        case 0x0B: if (stack_cnt > 0) global = stack[--stack_cnt]; break;
        default: break;
      }
    }
    else if (type == 2)                       // Local
    {
      // 4바이트 usage 는 위쪽 절반이 페이지다.
      uint32_t usage = (size == 4) ? data : USAGE(global.usage_page, data);

      if (tag == 0x00) localAdd(&local, usage);
      if (tag == 0x01) local.usage_min = usage;
      if (tag == 0x02)
      {
        for (uint32_t u=local.usage_min; u<=usage && local.is_over == false; u++)
        {
          localAdd(&local, u);
        }
      }
    }
  }

  p_layout->is_valid = (p_layout->x.size > 0 && p_layout->y.size > 0);

  for (int i=0; i<report_cnt; i++)
  {
    if (report[i].id == p_layout->x.report_id) p_layout->report_bits = (uint16_t)report[i].bits;
  }

  return p_layout->is_valid;
}


// 비트열에서 값을 꺼낸다 (LSB 먼저). 리포트가 짧으면 false.
static bool getBits(const uint8_t *p_data, uint8_t len, const hid_mouse_field_t *p_field,
                    uint32_t *p_value)
{
  uint32_t value = 0;

  if (p_field->size == 0) return false;
  if ((uint32_t)p_field->offset + p_field->size > (uint32_t)len*8) return false;

  for (int i=0; i<p_field->size; i++)
  {
    uint32_t bit = (uint32_t)p_field->offset + i;

    if (p_data[bit >> 3] & (1U << (bit & 7))) value |= (1UL << i);
  }
  *p_value = value;
  return true;
}

static bool getSigned(const uint8_t *p_data, uint8_t len, uint8_t id,
                      const hid_mouse_field_t *p_field, int16_t *p_value)
{
  uint32_t raw;
  int32_t  value;

  if (p_field->report_id != id) return false;
  if (getBits(p_data, len, p_field, &raw) != true) return false;

  if (p_field->size < 32 && (raw & (1UL << (p_field->size - 1))))
  {
    raw |= ~((1UL << p_field->size) - 1);     // 부호 확장. 12비트 X/Y 가 흔하다
  }
  value = (int32_t)raw;
  if (value >  INT16_MAX) value =  INT16_MAX;
  if (value < -INT16_MAX) value = -INT16_MAX;

  *p_value = (int16_t)value;
  return true;
}

bool hidMouseDecode(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len,
                    hid_mouse_event_t *p_event)
{
  uint8_t  id  = 0;
  bool     ret = false;
  uint32_t value;

  if (p_layout->is_valid != true || len == 0) return false;

  p_event->x     = 0;
  p_event->y     = 0;
  p_event->wheel = 0;
  p_event->pan   = 0;

  // ID 는 인터페이스 전체가 쓰거나 전체가 안 쓴다.
  if (p_layout->x.report_id != 0)
  {
    id = p_data[0];
    p_data++;
    len--;
  }

  if (p_layout->button.report_id == id &&
      getBits(p_data, len, &p_layout->button, &value) == true)
  {
    p_event->buttons = (uint8_t)value;
    ret = true;
  }
  if (getSigned(p_data, len, id, &p_layout->x,     &p_event->x))     ret = true;
  if (getSigned(p_data, len, id, &p_layout->y,     &p_event->y))     ret = true;
  if (getSigned(p_data, len, id, &p_layout->wheel, &p_event->wheel)) ret = true;
  if (getSigned(p_data, len, id, &p_layout->pan,   &p_event->pan))   ret = true;

  return ret;
}

uint32_t hidMouseGetRawButtons(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len)
{
  hid_mouse_field_t field = p_layout->button;
  uint32_t          value = 0;

  if (p_layout->is_valid != true || len == 0) return 0;

  if (p_layout->x.report_id != 0)
  {
    if (p_data[0] != field.report_id) return 0;
    p_data++;
    len--;
  }
  field.size = p_layout->button_all;
  getBits(p_data, len, &field, &value);
  return value;
}

bool hidMouseDecodeBoot(const uint8_t *p_data, uint8_t len, hid_mouse_event_t *p_event)
{
  if (len < 3) return false;

  p_event->buttons = p_data[0];
  p_event->x       = (int8_t)p_data[1];
  p_event->y       = (int8_t)p_data[2];
  p_event->wheel   = (len >= 4) ? (int8_t)p_data[3] : 0;
  p_event->pan     = 0;
  return true;
}

bool hidMouseIsMatch(const hid_mouse_layout_t *p_layout, const uint8_t *p_data, uint8_t len)
{
  uint32_t bytes = ((uint32_t)p_layout->report_bits + 7) / 8;

  if (p_layout->is_valid != true || len == 0) return false;

  if (p_layout->x.report_id != 0)
  {
    return p_data[0] == p_layout->x.report_id && len == bytes + 1;
  }
  return len == bytes;
}

int16_t hidMouseAdd(int16_t a, int16_t b)
{
  int32_t sum = (int32_t)a + b;

  if (sum >  INT16_MAX) sum =  INT16_MAX;
  if (sum < -INT16_MAX) sum = -INT16_MAX;
  return (int16_t)sum;
}
