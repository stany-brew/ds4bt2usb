#include "stick_filter.h"
#include <string.h>
#include <math.h>

#define GAP_RESET_US      100000u  /* no reports for this long: start over instead of comparing */
#define ORIGIN_MEMORY_US  200000u  /* after an accepted jump, going back is never delayed */
#define REST_TOLERANCE    3        /* resting stick may wobble by this much */
#define CENTER_TAU_S      1.0f     /* time constant of center learning */

static int iabs(int v) { return v < 0 ? -v : v; }

void stick_filter_defaults(stick_filter_cfg_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->spike_enable = 1;
    cfg->spike_base = 40;
    cfg->spike_slew_per_ms = 4.0f;
    cfg->spike_hold_ms = 12;
    cfg->noise_enable = 1;
    cfg->noise_window_ms = 20;
    cfg->noise_low = 4;
    cfg->noise_high = 14;
    cfg->noise_decay_ms = 60;
    cfg->noise_smooth_ms = 7;
    cfg->center_auto = 1;
    cfg->center_max = 24;
    cfg->center_rest_ms = 1500;
    for (int i = 0; i < STICK_AXES; i++) cfg->center[i] = 128.0f;
    cfg->deadzone = 6;
}

void stick_filter_init(stick_filter_t *f, const stick_filter_cfg_t *cfg) {
    memset(f, 0, sizeof(*f));
    for (int i = 0; i < STICK_AXES; i++) f->ax[i].center = cfg->center[i];
}

int stick_filter_jump_limit(const stick_filter_cfg_t *cfg, uint64_t dt_us) {
    float lim = (float)cfg->spike_base + cfg->spike_slew_per_ms * (float)dt_us / 1000.0f;
    return lim > 255.0f ? 255 : (int)lim;
}

/* A worn potentiometer jumps and comes back. So a jump that is too fast for a thumb is withheld for
 * up to spike_hold_ms: if the axis returns meanwhile it was a spike, otherwise it was real. */
static uint8_t reject_spike(stick_filter_t *f, int i, const stick_filter_cfg_t *cfg, uint64_t now,
                            uint64_t dt, uint8_t x) {
    stick_axis_state_t *a = &f->ax[i];

    if (a->origin_valid && now >= a->origin_until) a->origin_valid = false;

    if (a->holding) {
        uint64_t held = now - a->hold_since;
        /* The base limit only: time spent holding must not widen what counts as "came back". */
        if (iabs((int)x - a->good) <= cfg->spike_base) {
            a->holding = false;
            f->spikes_removed[i]++;
            a->good = x;
        } else if (held >= (uint64_t)cfg->spike_hold_ms * 1000u) {
            a->holding = false;
            f->jumps_delayed[i]++;
            a->origin = a->good;
            a->origin_valid = true;
            a->origin_until = now + ORIGIN_MEMORY_US;
            a->good = x;
        }
        return a->good;
    }

    if (iabs((int)x - a->good) <= stick_filter_jump_limit(cfg, dt)) {
        a->good = x;
    } else if (a->origin_valid && iabs((int)x - a->origin) <= cfg->spike_base) {
        /* End of a spike longer than the hold time: delaying the return would only prolong it. */
        a->origin_valid = false;
        a->good = x;
    } else {
        a->holding = true;
        a->hold_since = now;
    }
    return a->good;
}

static float median(uint8_t *v, int n) {
    for (int i = 1; i < n; i++) {
        uint8_t x = v[i];
        int j = i;
        for (; j > 0 && v[j - 1] > x; j--) v[j] = v[j - 1];
        v[j] = x;
    }
    return n & 1 ? (float)v[n / 2] : ((float)v[n / 2 - 1] + (float)v[n / 2]) / 2.0f;
}

/* A thumb moves one way for at least tens of milliseconds, so within a short window the distance
 * travelled equals the net displacement. Whatever is left over is noise, and that measure does not
 * react to speed: fast flicks stay fast. */
static float reduce_noise(stick_axis_state_t *a, const stick_filter_cfg_t *cfg, uint64_t now, uint64_t dt, uint8_t x) {
    a->hist_pos = (a->hist_pos + 1) % STICK_HISTORY;
    a->hist[a->hist_pos] = x;
    a->hist_us[a->hist_pos] = now;
    if (a->hist_len < STICK_HISTORY) a->hist_len++;

    uint8_t w[STICK_HISTORY];   /* newest first */
    int n = 0, travel = 0;
    for (; n < a->hist_len; n++) {
        int p = (a->hist_pos - n + STICK_HISTORY) % STICK_HISTORY;
        if (n && now - a->hist_us[p] > (uint64_t)cfg->noise_window_ms * 1000u) break;
        w[n] = a->hist[p];
        if (n) travel += iabs((int)w[n] - w[n - 1]);
    }
    float excess = (float)(travel - iabs((int)w[0] - w[n - 1])) / 2.0f;
    a->noise_level *= expf(-(float)dt / 1000.0f / (float)cfg->noise_decay_ms);
    if (excess > a->noise_level) a->noise_level = excess;

    float k = (a->noise_level - (float)cfg->noise_low) / (float)(cfg->noise_high - cfg->noise_low);
    k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    uint8_t three[3] = { w[0], w[n > 1 ? 1 : 0], w[n > 2 ? 2 : 0] };
    float v = n > 2 ? median(three, 3) : (float)w[0];
    if (k > 0.0f) v += (median(w, n) - v) * k;

    float tau = (float)cfg->noise_smooth_ms * k;
    a->smooth = tau > 0.01f ? a->smooth + (v - a->smooth) * (1.0f - expf(-(float)dt / 1000.0f / tau)) : v;
    return a->smooth;
}

/* Both axes of a stick must rest, otherwise a thumb holding the stick straight up would teach the
 * filter a wrong X center. */
static void learn_center(stick_filter_t *f, int first, const stick_filter_cfg_t *cfg, uint64_t now,
                         uint64_t dt, const float v[STICK_AXES]) {
    bool rest = true;
    for (int i = first; i < first + 2; i++) {
        stick_axis_state_t *a = &f->ax[i];
        bool near_center = fabsf(v[i] - 128.0f) <= (float)cfg->center_max;
        if (!near_center || fabsf(v[i] - a->rest_ref) > REST_TOLERANCE) {
            a->rest_ref = v[i];
            a->rest_since = now;
        }
        if (!near_center || now - a->rest_since < (uint64_t)cfg->center_rest_ms * 1000u) rest = false;
    }
    if (!rest) return;
    float k = (float)dt / 1e6f / CENTER_TAU_S;
    if (k > 1.0f) k = 1.0f;
    for (int i = first; i < first + 2; i++) f->ax[i].center += (v[i] - f->ax[i].center) * k;
}

/* -1..+1 around the center, with both ends of travel still reachable. */
static float normalize(float v, float c) {
    float d = v - c;
    return d >= 0.0f ? d / (255.0f - c) : d / c;
}

static uint8_t to_axis(float n) {
    float v = n >= 0.0f ? 128.0f + n * 127.0f : 128.0f + n * 128.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 255.0f) v = 255.0f;
    return (uint8_t)(v + 0.5f);
}

void stick_filter_apply(stick_filter_t *f, const stick_filter_cfg_t *cfg, uint64_t now_us,
                        uint8_t axes[STICK_AXES]) {
    uint64_t dt = now_us - f->last_us;
    if (!f->primed || now_us < f->last_us || dt > GAP_RESET_US) {
        for (int i = 0; i < STICK_AXES; i++) {
            stick_axis_state_t *a = &f->ax[i];
            a->good = axes[i];
            a->holding = false;
            a->origin_valid = false;
            a->hist_len = 0;
            a->noise_level = 0.0f;
            a->smooth = axes[i];
            a->rest_ref = axes[i];
            a->rest_since = now_us;
        }
        f->primed = true;
        dt = 0;
    }
    f->last_us = now_us;

    float v[STICK_AXES];
    for (int i = 0; i < STICK_AXES; i++) {
        uint8_t x = cfg->spike_enable ? reject_spike(f, i, cfg, now_us, dt, axes[i]) : axes[i];
        v[i] = cfg->noise_enable ? reduce_noise(&f->ax[i], cfg, now_us, dt, x) : (float)x;
    }

    for (int s = 0; s < STICK_AXES; s += 2) {
        if (cfg->center_auto) learn_center(f, s, cfg, now_us, dt, v);

        float x = normalize(v[s], f->ax[s].center);
        float y = normalize(v[s + 1], f->ax[s + 1].center);
        if (cfg->deadzone > 0) {
            float dz = (float)cfg->deadzone / 127.0f;
            float r = sqrtf(x * x + y * y);
            float k = r <= dz || dz >= 1.0f ? 0.0f : (r - dz) / (1.0f - dz) / r;
            x *= k;
            y *= k;
        }
        axes[s] = to_axis(x);
        axes[s + 1] = to_axis(y);
    }
}
