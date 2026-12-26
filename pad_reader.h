/* Reads input reports straight from a DualSense / DualShock 4, over Bluetooth or USB.
 * Never writes to the pad: calibration, lightbar and rumble are left alone. */
#ifndef PAD_READER_H
#define PAD_READER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include "ds4_protocol.h"
#include "report_clock.h"

typedef enum { PAD_OK, PAD_NOT_FOUND, PAD_BUSY } pad_status_t;

typedef struct {
    HANDLE   h, ev;
    DWORD    error;              /* why it could not be opened, for PAD_BUSY */
    bool     bt, ds5;
    USHORT   pid;
    uint8_t  raw[DS4_BT_MAX_REPORT_LEN];
    report_clock_t clock;
} pad_t;

pad_status_t pad_open(pad_t *p);     /* the first pad found, a DualSense before a DualShock 4 */
void pad_close(pad_t *p);
void pad_flush(pad_t *p);            /* drop reports that queued up while nobody was reading */

/* Fills a USB-style report 0x01. full = false: short Bluetooth report without a sensor clock.
 * 1 = report, 0 = nothing within the timeout, -1 = pad gone. */
int  pad_read(pad_t *p, uint8_t usb[DS4_USB_INPUT_LEN], bool *full, DWORD timeout_ms);

bool pad_cross_pressed(const pad_t *p, const uint8_t *usb, bool full);

#endif
