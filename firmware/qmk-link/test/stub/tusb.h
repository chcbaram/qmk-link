#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// 시뮬레이터가 구현한다 (sim_main.c). 실제 TinyUSB 를 흉내낸다.
typedef enum { HID_REPORT_TYPE_INVALID = 0, HID_REPORT_TYPE_INPUT, HID_REPORT_TYPE_OUTPUT, HID_REPORT_TYPE_FEATURE } hid_report_type_t;
#define TUSB_DESC_STRING 3

bool tud_hid_n_ready(uint8_t itf);
bool tud_hid_n_report(uint8_t itf, uint8_t report_id, const void *report, uint16_t len);
bool tud_hid_n_mouse_report(uint8_t itf, uint8_t report_id, uint8_t buttons, int8_t x, int8_t y, int8_t v, int8_t h);
uint8_t tud_hid_n_get_protocol(uint8_t itf);
bool tud_mounted(void);
bool tud_suspended(void);
void tud_task(void);

const uint8_t *usbdHidGetReportDesc(uint8_t itf, uint16_t *p_len);

//-- HOST 쪽 (mouse_test 가 쓴다)
#define CFG_TUH_HID               12
#define CFG_TUH_DEVICE_MAX        6
#define HID_PROTOCOL_BOOT         0
#define HID_PROTOCOL_REPORT       1
#define HID_ITF_PROTOCOL_NONE     0
#define HID_ITF_PROTOCOL_KEYBOARD 1
#define HID_ITF_PROTOCOL_MOUSE    2
#define HID_USAGE_PAGE_CONSUMER   0x0C
#define XFER_RESULT_SUCCESS       0

typedef struct { uint8_t daddr; int result; uintptr_t user_data; } tuh_xfer_t;
typedef struct { uint8_t report_id; uint8_t usage; uint16_t usage_page; } tuh_hid_report_info_t;

bool tuh_descriptor_get_product_string(uint8_t daddr, uint16_t lang, void *p_buf, uint16_t len,
                                       void (*cb)(tuh_xfer_t *), uintptr_t user);
uint8_t tuh_hid_interface_protocol(uint8_t daddr, uint8_t idx);
bool tuh_vid_pid_get(uint8_t daddr, uint16_t *p_vid, uint16_t *p_pid);
uint8_t tuh_hid_parse_report_descriptor(tuh_hid_report_info_t *p_info, uint8_t cnt, const uint8_t *p_desc, uint16_t len);
bool tuh_hid_receive_report(uint8_t daddr, uint8_t idx);
bool tuh_hid_set_protocol(uint8_t daddr, uint8_t idx, uint8_t protocol);
uint32_t time_us_32(void);
