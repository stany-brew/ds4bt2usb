#include "ds4_proxy.h"
#include "stick_fix.h"

static uint64_t now_us(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000u + (uint64_t)(c.QuadPart % f.QuadPart) * 1000000u / (uint64_t)f.QuadPart;
}

void stick_fix_apply(stick_fix_t *st, uint8_t *usb, bool ds5, bool full) {
    if (!g_cfg.stick_fix) return;
    if (!st->ready) {
        st->ready = true;
        stick_filter_init(&st->filter, &g_cfg.stick);
        static LONG s_logged = 0;                    /* a game may open the pad again and again */
        if (InterlockedIncrement(&s_logged) <= 60) ds4_log("Stick filter on: hold=%dms noise window=%dms smooth=%dms center=%.0f/%.0f %.0f/%.0f auto=%d deadzone=%d",
                g_cfg.stick.spike_enable ? g_cfg.stick.spike_hold_ms : 0,
                g_cfg.stick.noise_enable ? g_cfg.stick.noise_window_ms : 0, g_cfg.stick.noise_smooth_ms,
                g_cfg.stick.center[0], g_cfg.stick.center[1], g_cfg.stick.center[2], g_cfg.stick.center[3],
                g_cfg.stick.center_auto, g_cfg.stick.deadzone);
    }
    stick_filter_apply(&st->filter, &g_cfg.stick, report_clock_us(&st->clock, usb, ds5, full, now_us()), usb + 1);
}
