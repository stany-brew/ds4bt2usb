/* Turns the sensor clock inside USB-style DualSense / DualShock 4 input reports into monotonic
 * microseconds. Bluetooth delivers reports in bursts, so arrival time alone is too jittery. */
#ifndef REPORT_CLOCK_H
#define REPORT_CLOCK_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    bool     has_ticks;
    uint32_t last_ticks;
    uint64_t last_host_us;
    uint64_t us_x3;      /* DualSense ticks are 1/3 us: counting thirds avoids rounding drift */
} report_clock_t;

/* usb: 64-byte report 0x01. full = false for the short Bluetooth report, which has no clock.
 * host_us: arrival time, used when the clock is missing or clearly wrong. */
uint64_t report_clock_us(report_clock_t *c, const uint8_t *usb, bool ds5, bool full, uint64_t host_us);

#endif
