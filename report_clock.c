#include "report_clock.h"

uint64_t report_clock_us(report_clock_t *c, const uint8_t *usb, bool ds5, bool full, uint64_t host_us) {
    if (!c->last_host_us) {
        c->last_host_us = host_us;
        c->us_x3 = 3000000;
    }
    uint64_t host_step = host_us - c->last_host_us, step_x3 = host_step * 3;
    if (full) {
        uint32_t ticks;
        uint64_t dev_x3;
        if (ds5) {
            ticks = (uint32_t)usb[28] | (uint32_t)usb[29] << 8 | (uint32_t)usb[30] << 16 | (uint32_t)usb[31] << 24;
            dev_x3 = (uint32_t)(ticks - c->last_ticks);
        } else {
            ticks = (uint32_t)usb[10] | (uint32_t)usb[11] << 8;
            dev_x3 = (uint64_t)((ticks - c->last_ticks) & 0xFFFF) * 16; /* 5.33 us */
        }
        if (c->has_ticks && dev_x3 > 0 && dev_x3 / 3 < host_step + 200000) step_x3 = dev_x3;
        c->last_ticks = ticks;
    }
    c->has_ticks = full;
    c->last_host_us = host_us;
    c->us_x3 += step_x3;
    return c->us_x3 / 3;
}
