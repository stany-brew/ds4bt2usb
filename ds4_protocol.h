#ifndef DS4_PROTOCOL_H
#define DS4_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DS4_VID          0x054C
#define DS4_PID_V1       0x05C4
#define DS4_PID_V2       0x09CC
#define DS5_PID          0x0CE6
#define DS5_EDGE_PID     0x0DF2

#define DS4_USB_INPUT_LEN     64
#define DS4_USB_OUTPUT_LEN    32
#define DS4_USB_FEATURE_LEN   64
#define DS5_USB_OUTPUT_LEN    48

#define DS4_BT_INPUT_SHORT_LEN 10
#define DS4_BT_INPUT_FULL_LEN  78
#define DS4_BT_OUTPUT_LEN      78
#define DS4_BT_MAX_REPORT_LEN  547

#define DS4_REPORT_USB_INPUT       0x01
#define DS4_REPORT_USB_OUTPUT      0x05
#define DS4_REPORT_USB_CALIB       0x02
#define DS4_REPORT_USB_MAC         0x12

#define DS4_REPORT_BT_INPUT_SHORT  0x01
#define DS4_REPORT_BT_INPUT_FULL   0x11
#define DS4_REPORT_BT_OUTPUT       0x11
#define DS4_REPORT_BT_CALIB        0x05
#define DS4_REPORT_BT_MAC          0x09

#define DS5_REPORT_USB_INPUT       0x01
#define DS5_REPORT_USB_OUTPUT      0x02
#define DS5_REPORT_BT_INPUT_FULL   0x31
#define DS5_REPORT_BT_OUTPUT       0x31
#define DS5_OUTPUT_TAG             0x10

#define DS4_BT_CRC_SEED_INPUT      0xA1
#define DS4_BT_CRC_SEED_OUTPUT     0xA2
#define DS4_BT_CRC_SEED_FEATURE    0xA3

/* Standard IEEE 802.3 CRC-32 with a single leading BT HID header byte. */
uint32_t ds4_crc32_with_seed(uint8_t seed_byte, const uint8_t *data, size_t len);

/* Verify CRC-32 at the end of a BT report (last 4 bytes, little-endian). */
bool ds4_verify_bt_crc(uint8_t seed_byte, const uint8_t *report, size_t report_len);

/* Translate DS4 BT input report (0x11 78-byte OR 0x01 10-byte) -> USB 0x01 64-byte report. */
bool ds4_bt_input_to_usb(const uint8_t *bt_buf, size_t bt_len, uint8_t usb_out[DS4_USB_INPUT_LEN]);

/* Translate DS4 USB output report (0x05, >=11 bytes) -> BT 0x11 78-byte report with CRC-32. */
bool ds4_usb_output_to_bt(const uint8_t *usb_buf, size_t usb_len, uint8_t bt_out[DS4_BT_OUTPUT_LEN]);

/* Build a DS4 BT output report (0x11, 78 bytes) directly from rumble/LED parameters. */
void ds4_build_bt_output(
    uint8_t rumble_right,
    uint8_t rumble_left,
    uint8_t led_r,
    uint8_t led_g,
    uint8_t led_b,
    uint8_t flash_on,
    uint8_t flash_off,
    uint8_t flags,
    uint8_t bt_out[DS4_BT_OUTPUT_LEN]);

/* Translate DS4 BT calibration feature report (0x05, 41 bytes) -> USB 0x02 (37 bytes). */
bool ds4_bt_calib_to_usb(const uint8_t *bt_calib, size_t bt_len, uint8_t *usb_out, size_t usb_len);

/* Translate DS4 BT MAC feature report (0x09, >=7 bytes) -> USB 0x12 (16 bytes). */
bool ds4_bt_mac_to_usb(const uint8_t *bt_mac, size_t bt_len, uint8_t *usb_out, size_t usb_len);

/* Translate DualSense BT input report (0x31 78-byte OR 0x01 10-byte) -> USB 0x01 64-byte report. */
bool ds5_bt_input_to_usb(const uint8_t *bt_buf, size_t bt_len, uint8_t usb_out[DS4_USB_INPUT_LEN]);

/* Translate DualSense USB output report (0x02, up to 48 bytes) -> BT 0x31 78-byte report with CRC-32. */
bool ds5_usb_output_to_bt(const uint8_t *usb_buf, size_t usb_len, uint8_t seq_no, uint8_t bt_out[DS4_BT_OUTPUT_LEN]);

/* Build a DualSense BT output report (0x31, 78 bytes) directly from rumble/LED parameters. */
void ds5_build_bt_output(
    uint8_t rumble_right,
    uint8_t rumble_left,
    uint8_t led_r,
    uint8_t led_g,
    uint8_t led_b,
    uint8_t seq_no,
    uint8_t bt_out[DS4_BT_OUTPUT_LEN]);

/* ---- DualSense presented as a DualShock 4 (USB layouts on both sides) ---- */
#define DS4_USB_CALIB_LEN    37
#define DS4_USB_FIRMWARE_LEN 49

/* DualSense USB input 0x01 -> DS4 USB input 0x01. full = false: made from the short Bluetooth report,
 * which has the same layout on both pads and carries only sticks, buttons and triggers. */
void ds5_input_to_ds4(const uint8_t ds5[DS4_USB_INPUT_LEN], bool full, uint8_t ds4[DS4_USB_INPUT_LEN]);

/* DS4 USB output 0x05 (>= 11 bytes) -> DualSense USB output 0x02. */
bool ds4_output_to_ds5(const uint8_t *ds4, size_t len, uint8_t ds5[DS5_USB_OUTPUT_LEN]);

/* The same for a game that knows the pad is on Bluetooth. DS4 USB input 0x01 -> Bluetooth input 0x11 with CRC-32. */
void ds4_usb_input_to_bt(const uint8_t usb[DS4_USB_INPUT_LEN], uint8_t bt[DS4_BT_INPUT_FULL_LEN]);

/* DS4 Bluetooth output 0x11 (>= 13 bytes) -> DS4 USB output 0x05. */
bool ds4_bt_output_to_usb(const uint8_t *bt, size_t len, uint8_t usb[DS4_USB_OUTPUT_LEN]);

/* DualSense feature 0x05 (calibration) -> DS4 USB feature 0x02. */
bool ds5_calib_to_ds4(const uint8_t *ds5, size_t len, uint8_t ds4[DS4_USB_CALIB_LEN]);

extern const uint8_t ds4_firmware_report[DS4_USB_FIRMWARE_LEN];   /* DS4 USB feature 0xA3 */

static inline bool ds4_is_vid_pid(uint16_t vid, uint16_t pid) {
    return vid == DS4_VID && (pid == DS4_PID_V1 || pid == DS4_PID_V2);
}

static inline bool ds5_is_vid_pid(uint16_t vid, uint16_t pid) {
    return vid == DS4_VID && (pid == DS5_PID || pid == DS5_EDGE_PID);
}

static inline bool sony_is_vid_pid(uint16_t vid, uint16_t pid) {
    return ds4_is_vid_pid(vid, pid) || ds5_is_vid_pid(vid, pid);
}

#ifdef __cplusplus
}
#endif

#endif /* DS4_PROTOCOL_H */
