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

int main(void) {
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
