#include "ds4_protocol.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

static void test_crc32(void) {
    uint8_t pkt[DS4_BT_OUTPUT_LEN];
    ds4_build_bt_output(0x40, 0x80, 0, 180, 255, 0, 0, 0x03, pkt);
    assert(pkt[0] == 0x11);
    assert(pkt[1] == 0xC0);
    assert(pkt[2] == 0x00);
    assert(pkt[3] == 0x03);
    assert(pkt[6] == 0x40);
    assert(pkt[7] == 0x80);
    assert(pkt[8] == 0);
    assert(pkt[9] == 180);
    assert(pkt[10] == 255);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_OUTPUT, pkt, DS4_BT_OUTPUT_LEN));
    printf("[OK] CRC-32 & BT output 0x11 build\n");
}

static void test_input_bt11_to_usb01(void) {
    uint8_t bt[DS4_BT_INPUT_FULL_LEN];
    uint8_t usb[DS4_USB_INPUT_LEN];
    memset(bt, 0, sizeof(bt));
    bt[0] = 0x11;
    bt[1] = 0xC0;
    bt[2] = 0x00;
    bt[3] = 0x7F; /* LX */
    bt[4] = 0x81; /* LY */
    bt[7] = 0x28; /* Cross + neutral dpad */
    bt[10] = 0xAA; /* L2 */
    bt[11] = 0xBB; /* R2 */

    assert(ds4_bt_input_to_usb(bt, sizeof(bt), usb));
    assert(usb[0] == 0x01);
    assert(usb[1] == 0x7F);
    assert(usb[2] == 0x81);
    assert(usb[5] == 0x28);
    assert(usb[8] == 0xAA);
    assert(usb[9] == 0xBB);
    printf("[OK] BT 0x11 -> USB 0x01 input translation\n");
}

static void test_input_bt01_to_usb01(void) {
    uint8_t bt[DS4_BT_INPUT_SHORT_LEN] = { 0x01, 0x10, 0x20, 0x30, 0x40, 0x08, 0x01, 0x00, 0xFF, 0x55 };
    uint8_t usb[DS4_USB_INPUT_LEN];
    assert(ds4_bt_input_to_usb(bt, sizeof(bt), usb));
    assert(usb[0] == 0x01);
    assert(usb[1] == 0x10);
    assert(usb[8] == 0xFF);
    assert(usb[9] == 0x55);
    printf("[OK] BT 0x01 short -> USB 0x01 input translation\n");
}

static void test_output_usb05_to_bt11(void) {
    uint8_t usb[DS4_USB_OUTPUT_LEN];
    uint8_t bt[DS4_BT_OUTPUT_LEN];
    memset(usb, 0, sizeof(usb));
    usb[0] = 0x05;
    usb[1] = 0x07; /* flags */
    usb[4] = 0x11; /* right rumble */
    usb[5] = 0x22; /* left rumble */
    usb[6] = 0xAA; /* R */
    usb[7] = 0xBB; /* G */
    usb[8] = 0xCC; /* B */
    usb[9] = 0x10; /* flash on */
    usb[10] = 0x20;/* flash off */

    assert(ds4_usb_output_to_bt(usb, sizeof(usb), bt));
    assert(bt[0] == 0x11);
    assert(bt[3] == 0x07);
    assert(bt[6] == 0x11);
    assert(bt[7] == 0x22);
    assert(bt[8] == 0xAA);
    assert(bt[9] == 0xBB);
    assert(bt[10] == 0xCC);
    assert(bt[11] == 0x10);
    assert(bt[12] == 0x20);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_OUTPUT, bt, DS4_BT_OUTPUT_LEN));
    printf("[OK] USB 0x05 -> BT 0x11 output translation\n");
}

static void test_calib_bt05_to_usb02(void) {
    uint8_t bt[41];
    uint8_t usb[37];
    memset(bt, 0, sizeof(bt));
    bt[0] = 0x05;
    /* BT order: P+, Y+, R+, P-, Y-, R- at 7,9,11,13,15,17 */
    bt[7] = 1;  /* P+ */
    bt[9] = 2;  /* Y+ */
    bt[11] = 3; /* R+ */
    bt[13] = 4; /* P- */
    bt[15] = 5; /* Y- */
    bt[17] = 6; /* R- */

    assert(ds4_bt_calib_to_usb(bt, sizeof(bt), usb, sizeof(usb)));
    assert(usb[0] == 0x02);
    /* USB order: P+, P-, Y+, Y-, R+, R- */
    assert(usb[7] == 1 && usb[9] == 4);
    assert(usb[11] == 2 && usb[13] == 5);
    assert(usb[15] == 3 && usb[17] == 6);
    printf("[OK] BT 0x05 -> USB 0x02 calibration reordering\n");
}

static void test_ds5_input_bt31_to_usb01(void) {
    uint8_t bt[DS4_BT_INPUT_FULL_LEN];
    uint8_t usb[DS4_USB_INPUT_LEN];
    memset(bt, 0, sizeof(bt));
    bt[0] = 0x31;
    bt[1] = 0xE1;
    bt[2] = 0x7D; /* LX */
    bt[3] = 0x82; /* LY */
    bt[6] = 0xAA; /* L2 */
    bt[7] = 0xBB; /* R2 */
    bt[9] = 0x28; /* Cross + neutral D-pad */

    assert(ds5_bt_input_to_usb(bt, sizeof(bt), usb));
    assert(usb[0] == 0x01);
    assert(usb[1] == 0x7D);
    assert(usb[2] == 0x82);
    assert(usb[5] == 0xAA);
    assert(usb[6] == 0xBB);
    assert(usb[8] == 0x28);
    printf("[OK] DS5 BT 0x31 -> USB 0x01 input translation\n");
}

static void test_ds5_output_usb02_to_bt31(void) {
    uint8_t usb[DS5_USB_OUTPUT_LEN];
    uint8_t bt[DS4_BT_OUTPUT_LEN];
    memset(usb, 0, sizeof(usb));
    usb[0] = 0x02;
    usb[1] = 0x03; /* valid_flag0 */
    usb[2] = 0x04; /* valid_flag1 */
    usb[3] = 0x11; /* right rumble */
    usb[4] = 0x22; /* left rumble */
    usb[45] = 0x30; /* R */
    usb[46] = 0xB4; /* G */
    usb[47] = 0xFF; /* B */

    assert(ds5_usb_output_to_bt(usb, sizeof(usb), 5, bt));
    assert(bt[0] == 0x31);
    assert(bt[1] == 0x50); /* seq 5 << 4 */
    assert(bt[2] == 0x10); /* DS5_OUTPUT_TAG */
    assert(bt[3] == 0x03);
    assert(bt[4] == 0x04);
    assert(bt[5] == 0x11);
    assert(bt[6] == 0x22);
    assert(bt[47] == 0x30);
    assert(bt[48] == 0xB4);
    assert(bt[49] == 0xFF);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_OUTPUT, bt, DS4_BT_OUTPUT_LEN));

    /* Verify USB f0=0x01 (libScePad style) gets promoted to 0x03 on BT */
    usb[1] = 0x01;
    usb[3] = 0;
    usb[4] = 127;
    assert(ds5_usb_output_to_bt(usb, sizeof(usb), 6, bt));
    assert(bt[3] == 0x03);
    assert(bt[6] == 127);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_OUTPUT, bt, DS4_BT_OUTPUT_LEN));
    printf("[OK] DS5 USB 0x02 -> BT 0x31 output translation (incl. f0=0x01->0x03)\n");
}

static void test_ds5_as_ds4_input(void) {
    uint8_t ds5[DS4_USB_INPUT_LEN] = { 0x01, 10, 20, 30, 40, 0xAA, 0xBB, 0x45 }, ds4[DS4_USB_INPUT_LEN];
    ds5[8] = 0x28;                                      /* Cross, d-pad neutral */
    ds5[9] = 0x21;                                      /* L1 + Options */
    ds5[10] = 0x07;                                     /* PS + touchpad + mute */
    for (int i = 0; i < 12; i++) ds5[16 + i] = (uint8_t)(0x50 + i);
    ds5[28] = 0x00; ds5[29] = 0x10; ds5[30] = 0x02;     /* 0x21000 / 16 = 0x2100 */
    ds5[33] = 0x05; ds5[34] = 0x7F; ds5[35] = 0x77; ds5[36] = 0x43;   /* x = 0x77F, y = 0x437 = 1079 */
    ds5[37] = 0x80;
    ds5[53] = 0x15;                                     /* charging, 50 % */
    ds5_input_to_ds4(ds5, true, ds4);
    assert(ds4[0] == 0x01 && ds4[1] == 10 && ds4[2] == 20 && ds4[3] == 30 && ds4[4] == 40);
    assert(ds4[5] == 0x28 && ds4[6] == 0x21 && (ds4[7] & 3) == 3 && ds4[7] >> 2 == 0x05);
    assert(ds4[8] == 0xAA && ds4[9] == 0xBB);
    assert(ds4[10] == 0x00 && ds4[11] == 0x21);
    assert(memcmp(ds4 + 13, ds5 + 16, 12) == 0);
    assert(ds4[30] == 0x15 && ds4[33] == 1);
    assert(ds4[35] == 0x05 && ds4[36] == 0x7F && (ds4[37] & 0x0F) == 0x07);
    assert(((ds4[37] >> 4) | ds4[38] << 4) == 941);     /* bottom edge stays the bottom edge */
    assert(ds4[39] & 0x80);
    ds5[53] = 0x0A;
    ds5_input_to_ds4(ds5, true, ds5);                   /* in place, on battery */
    assert(ds5[1] == 10 && ds5[5] == 0x28 && ds5[8] == 0xAA && ds5[30] == 0x08);

    uint8_t small[DS4_USB_INPUT_LEN] = { 0x01, 1, 2, 3, 4, 0x18, 0x02, 0x01, 0x11, 0x22 };
    ds5_input_to_ds4(small, false, small);              /* the short report already has the DS4 layout */
    assert(small[4] == 4 && small[5] == 0x18 && small[6] == 0x02 && small[7] == 0x01 && small[8] == 0x11 && small[9] == 0x22);
    assert(small[35] == 0x80 && small[39] == 0x80);
    printf("[OK] DualSense input shown as DualShock 4\n");
}

static void test_ds5_as_ds4_output(void) {
    uint8_t ds4[DS4_USB_OUTPUT_LEN] = { 0x05, 0x03, 0, 0, 0x40, 0x80, 1, 2, 3 }, ds5[DS5_USB_OUTPUT_LEN], bt[DS4_BT_OUTPUT_LEN];
    assert(ds4_output_to_ds5(ds4, sizeof(ds4), ds5));
    assert(ds5[0] == 0x02 && (ds5[1] & 0x03) == 0x03 && ds5[2] == 0x04 && ds5[3] == 0x40 && ds5[4] == 0x80);
    assert(ds5_usb_output_to_bt(ds5, sizeof(ds5), 0, bt));
    assert(bt[0] == 0x31 && bt[5] == 0x40 && bt[6] == 0x80 && bt[47] == 1 && bt[48] == 2 && bt[49] == 3);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_OUTPUT, bt, sizeof(bt)));
    ds4[1] = 0x02; ds4[4] = ds4[5] = 0;                 /* light only: rumble must not be touched */
    assert(ds4_output_to_ds5(ds4, sizeof(ds4), ds5) && ds5[1] == 0 && ds5[2] == 0x04);
    ds4[0] = 0x02;
    assert(!ds4_output_to_ds5(ds4, sizeof(ds4), ds5));

    /* The same commands from a game that knows the pad is on Bluetooth. */
    uint8_t bt4[DS4_BT_OUTPUT_LEN] = { 0x11, 0x80, 0, 0xFF, 0, 0, 0x40, 0x80, 1, 2, 3 };
    assert(ds4_bt_output_to_usb(bt4, sizeof(bt4), ds4) && ds4[0] == 0x05 && ds4_output_to_ds5(ds4, sizeof(ds4), ds5));
    assert(ds5[3] == 0x40 && ds5[4] == 0x80 && ds5[45] == 1 && ds5[46] == 2 && ds5[47] == 3);
    assert(!ds4_bt_output_to_usb(ds4, sizeof(ds4), ds4));

    uint8_t in[DS4_USB_INPUT_LEN], back[DS4_USB_INPUT_LEN], bt_in[DS4_BT_INPUT_FULL_LEN];
    for (int i = 0; i < DS4_USB_INPUT_LEN; i++) in[i] = (uint8_t)(i + 1);
    ds4_usb_input_to_bt(in, bt_in);
    assert(ds4_verify_bt_crc(DS4_BT_CRC_SEED_INPUT, bt_in, sizeof(bt_in)));
    assert(ds4_bt_input_to_usb(bt_in, sizeof(bt_in), back) && memcmp(in, back, sizeof(in)) == 0);

    uint8_t calib[41] = { 0x05 }, out[DS4_USB_CALIB_LEN];
    for (int i = 1; i < 41; i++) calib[i] = (uint8_t)i;
    assert(ds5_calib_to_ds4(calib, sizeof(calib), out));
    assert(out[0] == 0x02 && out[1] == 1 && out[34] == 34 && out[35] == 0);
    assert(ds4_firmware_report[0] == 0xA3 && ds4_firmware_report[35] == 0x08 && ds4_firmware_report[36] == 0xB4);
    printf("[OK] DualShock 4 output and features for a DualSense\n");
}

int main(void) {
    test_ds5_as_ds4_input();
    test_ds5_as_ds4_output();
    test_crc32();
    test_input_bt11_to_usb01();
    test_input_bt01_to_usb01();
    test_output_usb05_to_bt11();
    test_calib_bt05_to_usb02();
    test_ds5_input_bt31_to_usb01();
    test_ds5_output_usb02_to_bt31();
    printf("All protocol tests passed.\n");
    return 0;
}
