/* Stick drift / spike filter. Pure C, no Windows or proxy dependencies.
 *
 * Works on the four 8-bit stick axes in report order: LX, LY, RX, RY (0..255, 128 = center).
 * Call stick_filter_apply() once for EVERY input report: the spike logic relies on timing. */
#ifndef STICK_FILTER_H
#define STICK_FILTER_H

#include <stdint.h>
#include <stdbool.h>

#define STICK_AXES 4

typedef struct {
    int   spike_enable;
    int   spike_base;          /* a jump is suspicious above base + slew * dt (axis units) */
    float spike_slew_per_ms;
    int   spike_hold_ms;       /* how long a suspicious value is withheld = longest spike removed */

    /* Worn track: bursts of jumps on almost every report while the stick moves. The window and the
     * smoothing only kick in as far as the signal is actually noisy, a clean one gets a median of
     * three reports and nothing else. */
    int   noise_enable;
    int   noise_window_ms;     /* median over this time at full strength */
    int   noise_low;           /* back-and-forth travel within the window where filtering starts... */
    int   noise_high;          /* ...and where it reaches full strength */
    int   noise_decay_ms;      /* how slowly the filter relaxes after a burst */
    int   noise_smooth_ms;     /* low-pass time constant at full strength */

    int   center_auto;         /* slowly learn the resting position */
    int   center_max;          /* the learned center never leaves 128 +/- this */
    int   center_rest_ms;      /* the stick must be still this long before learning starts */
    float center[STICK_AXES];  /* starting center, 128 if unknown */

    int   deadzone;            /* radial, axis units; 0 = off */
} stick_filter_cfg_t;

#define STICK_HISTORY 32

typedef struct {
    /* spike rejection */
    uint8_t  good;             /* last value passed on */
    bool     holding;
    uint64_t hold_since;
    uint8_t  origin;           /* value before the last accepted jump */
    bool     origin_valid;
    uint64_t origin_until;
    /* noise */
    uint8_t  hist[STICK_HISTORY];   /* ring buffer, hist_pos = newest */
    uint64_t hist_us[STICK_HISTORY];
    int      hist_pos, hist_len;
    float    noise_level;
    float    smooth;
    /* resting center */
    float    center;
    float    rest_ref;
    uint64_t rest_since;
} stick_axis_state_t;

typedef struct {
    bool               primed;
    uint64_t           last_us;
    stick_axis_state_t ax[STICK_AXES];
    uint32_t           spikes_removed[STICK_AXES];
    uint32_t           jumps_delayed[STICK_AXES];
} stick_filter_t;

void stick_filter_defaults(stick_filter_cfg_t *cfg);
void stick_filter_init(stick_filter_t *f, const stick_filter_cfg_t *cfg);

/* now_us: monotonic microseconds, preferably the pad's own sensor clock (Bluetooth delivers reports
 * in bursts, so arrival time is jittery). Rewrites axes[] in place. */
void stick_filter_apply(stick_filter_t *f, const stick_filter_cfg_t *cfg, uint64_t now_us,
                        uint8_t axes[STICK_AXES]);

/* Largest change between two reports dt_us apart that still counts as normal movement. */
int stick_filter_jump_limit(const stick_filter_cfg_t *cfg, uint64_t dt_us);

#endif
