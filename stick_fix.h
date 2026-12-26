/* Applies the stick filter to a USB-style input report on its way to the game. */
#ifndef STICK_FIX_H
#define STICK_FIX_H

#include "stick_filter.h"
#include "report_clock.h"

/* One per open pad. Zero it when the pad is opened. */
typedef struct {
    bool           ready;
    report_clock_t clock;
    stick_filter_t filter;
} stick_fix_t;

/* Call once for every report received from the pad, never for a report delivered twice. */
void stick_fix_apply(stick_fix_t *st, uint8_t *usb, bool ds5, bool full);

#endif
