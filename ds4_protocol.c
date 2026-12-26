#include "ds4_protocol.h"
#include <string.h>

static uint32_t g_crc_table[256];
static bool g_crc_init = false;

static void init_crc_table(void) {
    if (g_crc_init) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++) {
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        g_crc_table[i] = c;
    }
    g_crc_init = true;
}

uint32_t ds4_crc32_with_seed(uint8_t seed_byte, const uint8_t *data, size_t len) {
    init_crc_table();
    uint32_t crc = 0xFFFFFFFFu;
    crc = g_crc_table[(crc ^ seed_byte) & 0xFFu] ^ (crc >> 8);
    for (size_t i = 0; i < len; i++) {
        crc = g_crc_table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

bool ds4_verify_bt_crc(uint8_t seed_byte, const uint8_t *report, size_t report_len) {
    if (!report || report_len < 5) return false;
    uint32_t expected = read_le32(report + report_len - 4);
    uint32_t actual = ds4_crc32_with_seed(seed_byte, report, report_len - 4);
    return expected == actual;
}

bool ds4_bt_input_to_usb(const uint8_t *bt_buf, size_t bt_len, uint8_t usb_out[DS4_USB_INPUT_LEN]) {
    if (!bt_buf || !usb_out || bt_len < DS4_BT_INPUT_SHORT_LEN) {
        return false;
    }

    uint8_t id = bt_buf[0];
    memset(usb_out, 0, DS4_USB_INPUT_LEN);

    if (id == DS4_REPORT_BT_INPUT_FULL) {
        /* BT 0x11:
         *   [0]    = 0x11 (Report ID)
         *   [1]    = hw_control / flags (e.g., 0xC0)
         *   [2]    = reserved / audio flags (0x00)
         *   [3..65] = identical to USB 0x01 payload [1..63]
         *   [74..77] = CRC-32 (seed 0xA1)
         */
        if (bt_len < 66) return false;
        usb_out[0] = DS4_REPORT_USB_INPUT;
        memcpy(usb_out + 1, bt_buf + 3, 63);
        return true;
    }

    if (id == DS4_REPORT_BT_INPUT_SHORT) {
        /* Short BT fallback report 0x01 (10 bytes): sticks, buttons, triggers only. */
        size_t copy_len = bt_len < DS4_BT_INPUT_SHORT_LEN ? bt_len : DS4_BT_INPUT_SHORT_LEN;
        memcpy(usb_out, bt_buf, copy_len);
        usb_out[0] = DS4_REPORT_USB_INPUT;
        /* Neutral neutral-ish defaults for missing fields */
        return true;
    }

    return false;
}

void ds4_build_bt_output(
    uint8_t rumble_right,
    uint8_t rumble_left,
    uint8_t led_r,
    uint8_t led_g,
    uint8_t led_b,
    uint8_t flash_on,
    uint8_t flash_off,
    uint8_t flags,
    uint8_t bt_out[DS4_BT_OUTPUT_LEN])
{
    memset(bt_out, 0, DS4_BT_OUTPUT_LEN);
    bt_out[0]  = DS4_REPORT_BT_OUTPUT; /* 0x11 */
    bt_out[1]  = 0xC0;                 /* enable CRC + standard poll rate */
    bt_out[2]  = 0x00;                 /* audio control */
    bt_out[3]  = flags;                /* valid_flag0 (0x01 rumble, 0x02 LED, 0x04 flash) */
    bt_out[4]  = 0x00;                 /* valid_flag1 */
    bt_out[5]  = 0x00;                 /* reserved */
    bt_out[6]  = rumble_right;
    bt_out[7]  = rumble_left;
    bt_out[8]  = led_r;
    bt_out[9]  = led_g;
    bt_out[10] = led_b;
    bt_out[11] = flash_on;
    bt_out[12] = flash_off;

    uint32_t crc = ds4_crc32_with_seed(DS4_BT_CRC_SEED_OUTPUT, bt_out, DS4_BT_OUTPUT_LEN - 4);
    write_le32(bt_out + DS4_BT_OUTPUT_LEN - 4, crc);
}

bool ds4_usb_output_to_bt(const uint8_t *usb_buf, size_t usb_len, uint8_t bt_out[DS4_BT_OUTPUT_LEN]) {
    if (!usb_buf || !bt_out || usb_len < 11) {
        return false;
    }

    if (usb_buf[0] != DS4_REPORT_USB_OUTPUT) {
        return false;
    }

    /* USB 0x05 layout:
     *   [0]    = 0x05
     *   [1..10] = struct dualshock4_output_report_common
     * BT 0x11 layout:
     *   [0]    = 0x11
     *   [1]    = 0xC0 (hw_control)
     *   [2]    = 0x00 (audio_control)
     *   [3..12] = struct dualshock4_output_report_common
     *   [74..77] = CRC-32 (seed 0xA2)
     */
    memset(bt_out, 0, DS4_BT_OUTPUT_LEN);
    bt_out[0] = DS4_REPORT_BT_OUTPUT;
    bt_out[1] = 0xC0;
    bt_out[2] = 0x00;
    size_t copy_len = (usb_len - 1 < 10) ? (usb_len - 1) : 10;
    memcpy(bt_out + 3, usb_buf + 1, copy_len);

    /* Ensure rumble enable bit (0x01) is set when motor values are non-zero. */
    if (bt_out[6] != 0 || bt_out[7] != 0) {
        bt_out[3] |= 0x01;
    }

    uint32_t crc = ds4_crc32_with_seed(DS4_BT_CRC_SEED_OUTPUT, bt_out, DS4_BT_OUTPUT_LEN - 4);
    write_le32(bt_out + DS4_BT_OUTPUT_LEN - 4, crc);
    return true;
}

bool ds4_bt_calib_to_usb(const uint8_t *bt_calib, size_t bt_len, uint8_t *usb_out, size_t usb_len) {
    /* BT feature report 0x05 is 41 bytes:
     *   [0]     = 0x05
     *   [1..6]  = gyro bias (pitch, yaw, roll) - 3x int16
     *   [7..12] = gyro plus (pitch+, yaw+, roll+) - 3x int16
     *   [13..18]= gyro minus (pitch-, yaw-, roll-) - 3x int16
     *   [19..22]= gyro speed (plus, minus) - 2x int16
     *   [23..34]= accel (x+, x-, y+, y-, z+, z-) - 6x int16
     *   [35..36]= reserved
     *   [37..40]= CRC-32
     *
     * USB feature report 0x02 is 37 bytes:
     *   [0]     = 0x02
     *   [1..6]  = gyro bias (pitch, yaw, roll) - 3x int16
     *   [7..8]  = pitch+, [9..10] = pitch-
     *   [11..12]= yaw+,   [13..14]= yaw-
     *   [15..16]= roll+,  [17..18]= roll-
     *   [19..22]= gyro speed (plus, minus) - 2x int16
     *   [23..34]= accel (x+, x-, y+, y-, z+, z-) - 6x int16
     *   [35..36]= padding (0)
     */
    if (!bt_calib || !usb_out || bt_len < 35 || usb_len < 35) {
        return false;
    }

    size_t out_clear = usb_len < 37 ? usb_len : 37;
    memset(usb_out, 0, out_clear);
    usb_out[0] = DS4_REPORT_USB_CALIB;

    /* Bias: pitch, yaw, roll */
    memcpy(usb_out + 1, bt_calib + 1, 6);

    /* Reorder gyro plus/minus from BT [P+,Y+,R+,P-,Y-,R-] -> USB [P+,P-,Y+,Y-,R+,R-] */
    memcpy(usb_out + 7,  bt_calib + 7,  2); /* pitch+ */
    memcpy(usb_out + 9,  bt_calib + 13, 2); /* pitch- */
    memcpy(usb_out + 11, bt_calib + 9,  2); /* yaw+   */
    memcpy(usb_out + 13, bt_calib + 15, 2); /* yaw-   */
    memcpy(usb_out + 15, bt_calib + 11, 2); /* roll+  */
    memcpy(usb_out + 17, bt_calib + 17, 2); /* roll-  */

    /* Gyro speed + Accel X/Y/Z */
    memcpy(usb_out + 19, bt_calib + 19, 16);
    return true;
}

bool ds4_bt_mac_to_usb(const uint8_t *bt_mac, size_t bt_len, uint8_t *usb_out, size_t usb_len) {
    /* BT feature report 0x09: [0]=0x09, [1..6]=device MAC (LE), [7..9]=hw/reserved, [10..15]=host MAC (LE)
     * USB feature report 0x12: [0]=0x12, [1..6]=device MAC (LE), [7]=0x08, [8]=0x25, [9]=0x00, [10..15]=host MAC (LE)
     */
    if (!bt_mac || !usb_out || bt_len < 7 || usb_len < 7) {
        return false;
    }
    size_t copy_len = usb_len < 16 ? usb_len : 16;
    memset(usb_out, 0, copy_len);
    usb_out[0] = DS4_REPORT_USB_MAC;
    memcpy(usb_out + 1, bt_mac + 1, 6);
    if (copy_len >= 10) {
        usb_out[7] = 0x08;
        usb_out[8] = 0x25;
        usb_out[9] = 0x00;
    }
    if (copy_len >= 16 && bt_len >= 16) {
        memcpy(usb_out + 10, bt_mac + 10, 6);
    }
    return true;
}

bool ds5_bt_input_to_usb(const uint8_t *bt_buf, size_t bt_len, uint8_t usb_out[DS4_USB_INPUT_LEN]) {
    if (!bt_buf || !usb_out || bt_len < DS4_BT_INPUT_SHORT_LEN) {
        return false;
    }

    uint8_t id = bt_buf[0];
    memset(usb_out, 0, DS4_USB_INPUT_LEN);

    if (id == DS5_REPORT_BT_INPUT_FULL) {
        /* DualSense BT 0x31:
         *   [0]     = 0x31 (Report ID)
         *   [1]     = seq/tag byte (e.g., 0xE1)
         *   [2..64] = identical to USB 0x01 payload [1..63]
         *   [74..77]= CRC-32 (seed 0xA1)
         */
        if (bt_len < 65) return false;
        usb_out[0] = DS5_REPORT_USB_INPUT;
        memcpy(usb_out + 1, bt_buf + 2, 63);
        return true;
    }

    if (id == DS4_REPORT_BT_INPUT_SHORT) {
        size_t copy_len = bt_len < DS4_BT_INPUT_SHORT_LEN ? bt_len : DS4_BT_INPUT_SHORT_LEN;
        memcpy(usb_out, bt_buf, copy_len);
        usb_out[0] = DS5_REPORT_USB_INPUT;
        return true;
    }

    return false;
}

void ds5_build_bt_output(
    uint8_t rumble_right,
    uint8_t rumble_left,
    uint8_t led_r,
    uint8_t led_g,
    uint8_t led_b,
    uint8_t seq_no,
    uint8_t bt_out[DS4_BT_OUTPUT_LEN])
{
    memset(bt_out, 0, DS4_BT_OUTPUT_LEN);
    bt_out[0]  = DS5_REPORT_BT_OUTPUT;              /* 0x31 */
    bt_out[1]  = (uint8_t)((seq_no & 0x0Fu) << 4);  /* upper 4 bits: rolling sequence */
    bt_out[2]  = DS5_OUTPUT_TAG;                    /* 0x10 */
    /* common payload starts at [3]: */
    bt_out[3]  = 0x03; /* valid_flag0: compat rumble + motor enable */
    bt_out[4]  = 0x04; /* valid_flag1: lightbar control enable */
    bt_out[5]  = rumble_right;
    bt_out[6]  = rumble_left;
    bt_out[47] = led_r;
    bt_out[48] = led_g;
    bt_out[49] = led_b;

    uint32_t crc = ds4_crc32_with_seed(DS4_BT_CRC_SEED_OUTPUT, bt_out, DS4_BT_OUTPUT_LEN - 4);
    write_le32(bt_out + DS4_BT_OUTPUT_LEN - 4, crc);
}

bool ds5_usb_output_to_bt(const uint8_t *usb_buf, size_t usb_len, uint8_t seq_no, uint8_t bt_out[DS4_BT_OUTPUT_LEN]) {
    if (!usb_buf || !bt_out || usb_len < 2) {
        return false;
    }
    if (usb_buf[0] != DS5_REPORT_USB_OUTPUT) {
        return false;
    }

    /* USB 0x02 layout (48B): [0]=0x02, [1..47]=common payload (47B)
     * BT  0x31 layout (78B): [0]=0x31, [1]=seq_tag, [2]=0x10, [3..49]=common payload, [74..77]=CRC-32 (seed 0xA2)
     */
    memset(bt_out, 0, DS4_BT_OUTPUT_LEN);
    bt_out[0] = DS5_REPORT_BT_OUTPUT;
    bt_out[1] = (uint8_t)((seq_no & 0x0Fu) << 4);
    bt_out[2] = DS5_OUTPUT_TAG;
    size_t copy_len = (usb_len - 1 < 47) ? (usb_len - 1) : 47;
    memcpy(bt_out + 3, usb_buf + 1, copy_len);

    /* DualSense over BT needs BOTH COMPATIBLE_VIBRATION (0x01) and HAPTICS_SELECT (0x02)
     * for classic rumble motors to engage. libScePad in USB mode often sets only 0x01. */
    if ((bt_out[3] & 0x01) != 0) {
        bt_out[3] |= 0x02;
    }
    if (bt_out[5] != 0 || bt_out[6] != 0) {
        bt_out[3] |= 0x03;
    }

    uint32_t crc = ds4_crc32_with_seed(DS4_BT_CRC_SEED_OUTPUT, bt_out, DS4_BT_OUTPUT_LEN - 4);
    write_le32(bt_out + DS4_BT_OUTPUT_LEN - 4, crc);
    return true;
}

/* ---- DualSense presented as a DualShock 4 ---- */

/* 0xA3 of a CUH-ZCT2 pad: build date and time, hardware 0xB408, firmware 0xA007. */
const uint8_t ds4_firmware_report[DS4_USB_FIRMWARE_LEN] = {
    0xA3, 'S', 'e', 'p', ' ', '2', '1', ' ', '2', '0', '1', '8', 0, 0, 0, 0, 0,
    '0', '4', ':', '5', '0', ':', '5', '1', 0, 0, 0, 0, 0, 0, 0, 0,
    0x00, 0x01, 0x08, 0xB4, 0x01, 0x00, 0x00, 0x00, 0x07, 0xA0, 0x10, 0x20, 0x00, 0xA0, 0x02, 0x00
};

/* 4 bytes: contact, then x and y of 12 bits each. The DualSense pad is 1920x1080, the DS4 one 1920x942. */
static void touch_to_ds4(const uint8_t *in, uint8_t *out) {
    uint32_t y = ((uint32_t)in[2] >> 4) | ((uint32_t)in[3] << 4);
    y = y * 942 / 1080;
    out[0] = in[0];
    out[1] = in[1];
    out[2] = (uint8_t)((in[2] & 0x0F) | (y & 0x0F) << 4);
    out[3] = (uint8_t)(y >> 4);
}

void ds5_input_to_ds4(const uint8_t ds5[DS4_USB_INPUT_LEN], bool full, uint8_t ds4[DS4_USB_INPUT_LEN]) {
    /* DS4: [1..4] sticks, [5..6] buttons, [7] PS / touchpad / counter, [8..9] triggers, [10..11] time,
     *      [13..18] gyro, [19..24] accelerometer, [30] battery, [33] touch packets, [34] packet time,
     *      [35..42] two fingers. */
    uint8_t out[DS4_USB_INPUT_LEN] = { DS4_REPORT_USB_INPUT };
    out[30] = 0x08;                                  /* battery full, no cable */
    out[33] = 1;
    out[35] = out[39] = 0x80;                        /* no fingers */
    out[44] = out[48] = out[53] = out[57] = 0x80;    /* the two unused touch packets */
    if (!full) {
        memcpy(out + 1, ds5 + 1, 9);
        memcpy(ds4, out, sizeof(out));
        return;
    }
    /* DualSense: [1..4] sticks, [5..6] triggers, [7] counter, [8..10] buttons, [16..21] gyro,
     *            [22..27] accelerometer, [28..31] time, [33..40] two fingers, [53] battery. */
    memcpy(out + 1, ds5 + 1, 4);
    out[5] = ds5[8];
    out[6] = ds5[9];
    out[7] = (uint8_t)((ds5[10] & 0x03) | (ds5[7] & 0x3F) << 2);
    out[8] = ds5[5];
    out[9] = ds5[6];
    uint32_t time = read_le32(ds5 + 28) / 16;        /* 1/3 us -> 16/3 us */
    out[10] = (uint8_t)time;
    out[11] = (uint8_t)(time >> 8);
    memcpy(out + 13, ds5 + 16, 12);
    uint8_t level = ds5[53] & 0x0F, state = ds5[53] >> 4;
    if (level > 10) level = 10;
    if (state == 0) out[30] = (uint8_t)(level * 8 / 10);
    else out[30] = (uint8_t)(0x10 | (state == 2 ? 11 : level));    /* on a cable: 11 = charged */
    out[34] = ds5[7];
    touch_to_ds4(ds5 + 33, out + 35);
    touch_to_ds4(ds5 + 37, out + 39);
    memcpy(ds4, out, sizeof(out));
}

bool ds4_output_to_ds5(const uint8_t *ds4, size_t len, uint8_t ds5[DS5_USB_OUTPUT_LEN]) {
    if (!ds4 || len < 11 || ds4[0] != DS4_REPORT_USB_OUTPUT) return false;
    memset(ds5, 0, DS5_USB_OUTPUT_LEN);
    ds5[0] = DS5_REPORT_USB_OUTPUT;
    if ((ds4[1] & 0x01) || ds4[4] || ds4[5]) {
        ds5[1] |= 0x03;                              /* classic rumble */
        ds5[3] = ds4[4];                             /* right, weak */
        ds5[4] = ds4[5];                             /* left, strong */
    }
    if (ds4[1] & 0x02) {
        ds5[2] |= 0x04;                              /* lightbar */
        memcpy(ds5 + 45, ds4 + 6, 3);
    }
    return true;
}

void ds4_usb_input_to_bt(const uint8_t usb[DS4_USB_INPUT_LEN], uint8_t bt[DS4_BT_INPUT_FULL_LEN]) {
    memset(bt, 0, DS4_BT_INPUT_FULL_LEN);
    bt[0] = DS4_REPORT_BT_INPUT_FULL;
    bt[1] = 0xC0;                                    /* HID data with a CRC */
    memcpy(bt + 3, usb + 1, DS4_USB_INPUT_LEN - 1);
    write_le32(bt + DS4_BT_INPUT_FULL_LEN - 4, ds4_crc32_with_seed(DS4_BT_CRC_SEED_INPUT, bt, DS4_BT_INPUT_FULL_LEN - 4));
}

bool ds4_bt_output_to_usb(const uint8_t *bt, size_t len, uint8_t usb[DS4_USB_OUTPUT_LEN]) {
    if (!bt || len < 13 || bt[0] != DS4_REPORT_BT_OUTPUT) return false;
    memset(usb, 0, DS4_USB_OUTPUT_LEN);
    usb[0] = DS4_REPORT_USB_OUTPUT;
    memcpy(usb + 1, bt + 3, 10);
    return true;
}

bool ds5_calib_to_ds4(const uint8_t *ds5, size_t len, uint8_t ds4[DS4_USB_CALIB_LEN]) {
    /* Bias, gyro ranges, speeds and accelerometer ranges stand in the order of the DS4 USB report. */
    if (!ds5 || len < 35 || ds5[0] != 0x05) return false;
    memset(ds4, 0, DS4_USB_CALIB_LEN);
    ds4[0] = DS4_REPORT_USB_CALIB;
    memcpy(ds4 + 1, ds5 + 1, 34);
    return true;
}
