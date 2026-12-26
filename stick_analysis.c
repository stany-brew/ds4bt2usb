#include "stick_analysis.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define REST_EXCURSION     10      /* hands off: any deviation above this is a fault, however slow */
#define RETURN_TOLERANCE   15
#define JERK               10      /* while moving: this far from the reference is a jerk */
#define REF_HALF_US        16000u
#define FILTER_LAG_US      25000u  /* the filtered signal may trail the reference by this much */
#define MOTION_SPIKE_US    100000u /* while moving: a jump that comes back within this looks like a spike */
#define REST_SEGMENT_US    400000u
#define REST_WOBBLE        3
#define REST_MAX_OFFSET    40
#define HOLD_MIN_MS        8
#define HOLD_MAX_MS        24
#define PEAK               8
#define HEALTHY_PEAKS      12.0f   /* per minute, all four axes together */
#define TUNE_MAX_LAG       16      /* reports */
#define TUNE_LAG_WEIGHT    2.0f    /* 1 ms of delay is worth this many percent of noise */
#define TUNE_MAX_SAMPLES   150000u /* minutes of play are enough to choose from */
#define MAX_JSON_EVENTS    200
#define EVENT_CONTEXT_US   150000u
#define OVERVIEW_BUCKETS   900

static int iabs(int v) { return v < 0 ? -v : v; }

static int cmp_float(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

static bool continuous(const stick_sample_t *s, size_t i) {
    return i > 0 && s[i].phase == s[i - 1].phase && s[i].t_us >= s[i - 1].t_us &&
           s[i].t_us - s[i - 1].t_us <= STICK_GAP_US;
}

static bool add_event(stick_analysis_t *a, stick_event_t e) {
    if (a->ev_count == a->ev_cap) {
        size_t cap = a->ev_cap ? a->ev_cap * 2 : 64;
        stick_event_t *p = realloc(a->ev, cap * sizeof(*p));
        if (!p) return false;
        a->ev = p;
        a->ev_cap = cap;
    }
    a->ev[a->ev_count++] = e;
    return true;
}

/* Hands-off part [b, e): the median is the true position, everything far from it is a fault. */
static void scan_rest(stick_analysis_t *a, int ax, size_t b, size_t e) {
    const stick_sample_t *s = a->s;
    size_t hist[256] = { 0 }, half = (e - b) / 2, sum = 0;
    int median = 0;
    for (size_t i = b; i < e; i++) hist[s[i].ax[ax]]++;
    while (median < 255 && (sum += hist[median]) <= half) median++;

    int lo = 255, hi = 0;
    for (size_t i = b; i < e; i++) {
        int d = (int)s[i].ax[ax] - median;
        if (iabs(d) <= REST_EXCURSION) {
            if (s[i].ax[ax] < lo) lo = s[i].ax[ax];
            if (s[i].ax[ax] > hi) hi = s[i].ax[ax];
            continue;
        }
        size_t j = i;
        int peak = 0;
        for (; j < e && iabs((int)s[j].ax[ax] - median) > REST_EXCURSION; j++) {
            int dj = (int)s[j].ax[ax] - median;
            if (iabs(dj) > iabs(peak)) peak = dj;
        }
        uint64_t end = j < e ? s[j].t_us : s[e - 1].t_us;
        add_event(a, (stick_event_t){ ax, s[i].phase, i, j, median, peak, (float)(end - s[i].t_us) / 1000.0f, false });
        i = j - 1;
    }
    if (hi >= lo && hi - lo > a->axis[ax].noise) a->axis[ax].noise = hi - lo;
}

/* Best guess of the true position: median of the surrounding +/-16 ms. Needs the future, so it is
 * only available here, not in the live filter. */
static uint8_t *reference(const stick_analysis_t *a, int ax) {
    const stick_sample_t *s = a->s;
    uint8_t *ref = malloc(a->n);
    if (!ref) return NULL;
    for (size_t i = 0; i < a->n; i++) {
        uint8_t w[64];
        int n = 0;
        size_t b = i;
        while (b > 0 && continuous(s, b) && s[i].t_us - s[b - 1].t_us <= REF_HALF_US && i - b < 31) b--;
        for (size_t j = b; j < a->n && n < 63; j++) {
            if (j > i && (!continuous(s, j) || s[j].t_us - s[i].t_us > REF_HALF_US)) break;
            uint8_t x = s[j].ax[ax];
            int k = n++;
            for (; k > 0 && w[k - 1] > x; k--) w[k] = w[k - 1];
            w[k] = x;
        }
        ref[i] = w[n / 2];
    }
    return ref;
}

/* Moving part. Short jerks stand out from the reference. Longer ones pull the reference along, so
 * they are found as a jump faster than a thumb that returns to where it started. */
static void scan_motion(stick_analysis_t *a, int ax, const uint8_t *ref, size_t b, size_t e) {
    const stick_sample_t *s = a->s;
    for (size_t i = b; i < e; i++) {
        if (iabs((int)s[i].ax[ax] - ref[i]) > JERK) {
            size_t j = i;
            int peak = 0;
            for (; j < e && iabs((int)s[j].ax[ax] - ref[j]) > JERK; j++) {
                int d = (int)s[j].ax[ax] - ref[j];
                if (iabs(d) > iabs(peak)) peak = d;
            }
            uint64_t end = j < e ? s[j].t_us : s[e - 1].t_us;
            add_event(a, (stick_event_t){ ax, s[i].phase, i, j, ref[i], peak, (float)(end - s[i].t_us) / 1000.0f, false });
            i = j - 1;
            continue;
        }
        if (i == b) continue;
        int base = s[i - 1].ax[ax], peak = 0;
        if (iabs(base - ref[i - 1]) > JERK) continue;
        if (iabs((int)s[i].ax[ax] - base) <= stick_filter_jump_limit(&a->cfg, s[i].t_us - s[i - 1].t_us)) continue;
        for (size_t j = i; j < e && s[j].t_us - s[i].t_us <= MOTION_SPIKE_US; j++) {
            int d = (int)s[j].ax[ax] - base;
            if (iabs(d) <= RETURN_TOLERANCE) {
                if (s[j].t_us - s[i].t_us > REF_HALF_US)
                    add_event(a, (stick_event_t){ ax, s[i].phase, i, j, base, peak, (float)(s[j].t_us - s[i].t_us) / 1000.0f, false });
                i = j;
                break;
            }
            if (iabs(d) > iabs(peak)) peak = d;
        }
    }
}

/* Where each stick settles when released. Fills mid/min/max and returns the largest radial offset. */
static float find_rest_positions(stick_analysis_t *a, int stick) {
    const stick_sample_t *s = a->s;
    int x = stick * 2, y = x + 1;
    float *px = NULL, *py = NULL;
    size_t count = 0, cap = 0;
    for (size_t i = 0; i < a->n;) {
        size_t j = i + 1;
        double sx = s[i].ax[x], sy = s[i].ax[y];
        while (j < a->n && continuous(s, j) && iabs((int)s[j].ax[x] - s[i].ax[x]) <= REST_WOBBLE &&
               iabs((int)s[j].ax[y] - s[i].ax[y]) <= REST_WOBBLE) {
            sx += s[j].ax[x];
            sy += s[j].ax[y];
            j++;
        }
        float mx = (float)(sx / (double)(j - i)), my = (float)(sy / (double)(j - i));
        if (s[j - 1].t_us - s[i].t_us >= REST_SEGMENT_US && fabsf(mx - 128) <= REST_MAX_OFFSET && fabsf(my - 128) <= REST_MAX_OFFSET) {
            if (count == cap) {
                cap = cap ? cap * 2 : 64;
                float *nx = realloc(px, cap * sizeof(float));
                if (nx) px = nx;
                float *ny = realloc(py, cap * sizeof(float));
                if (ny) py = ny;
                if (!nx || !ny) break;
            }
            px[count] = mx;
            py[count] = my;
            count++;
        }
        i = j;
    }
    float far = 0;
    if (count) {
        float *sorted = malloc(count * sizeof(float));
        for (int k = 0; k < 2 && sorted; k++) {
            stick_axis_report_t *r = &a->axis[x + k];
            memcpy(sorted, k ? py : px, count * sizeof(float));
            qsort(sorted, count, sizeof(float), cmp_float);
            r->rest_count = (int)count;
            r->rest_min = sorted[0];
            r->rest_max = sorted[count - 1];
            r->rest_mid = sorted[count / 2];
        }
        free(sorted);
        for (size_t i = 0; i < count; i++) {
            float d = hypotf(px[i] - a->axis[x].rest_mid, py[i] - a->axis[y].rest_mid);
            if (d > far) far = d;
        }
    }
    free(px);
    free(py);
    return far;
}

static void recommend(stick_analysis_t *a, float rest_spread) {
    float *len = a->ev_count ? malloc(a->ev_count * sizeof(float)) : NULL;
    if (len) {
        /* Only jumps big enough to be held, and only hands-off ones: a released stick bounces on its
         * spring, and holding for that long would make real flicks late. */
        size_t big = 0;
        for (size_t i = 0; i < a->ev_count; i++)
            if (a->ev[i].phase == PHASE_REST && iabs(a->ev[i].amplitude) > a->cfg.spike_base) len[big++] = a->ev[i].ms;
        qsort(len, big, sizeof(float), cmp_float);
        /* Longest spike that still fits the hold limit, plus one report of slack. */
        float best = 0;
        for (size_t i = 0; i < big; i++) if (len[i] + a->report_ms <= HOLD_MAX_MS) best = len[i] + a->report_ms;
        int hold = (int)ceilf(best);
        if (big) a->cfg.spike_hold_ms = a->hold_floor_ms = hold < HOLD_MIN_MS ? HOLD_MIN_MS : hold;
        free(len);
    }
    for (int i = 0; i < STICK_AXES; i++) if (a->axis[i].rest_count) a->cfg.center[i] = a->axis[i].rest_mid;
    int dz = (int)ceilf(rest_spread) + 2;
    a->cfg.deadzone = dz < 4 ? 4 : dz > 30 ? 30 : dz;
}

/* Distance of a filtered value from the reference, forgiving the delay of the filter. */
static int off_reference(const stick_analysis_t *a, const uint8_t *ref, size_t i, int v) {
    int best = 255;
    for (size_t j = i;; j--) {
        int d = iabs(v - ref[j]);
        if (d < best) best = d;
        if (best == 0 || !continuous(a->s, j) || a->s[i].t_us - a->s[j - 1].t_us > FILTER_LAG_US) return best;
    }
}

/* Runs the recording through the filter without center correction and deadzone: they would shift the
 * output and hide the comparison with the reference. */
static void run_plain(const stick_filter_cfg_t *cfg, const stick_sample_t *s, size_t n, uint8_t (*v)[STICK_AXES],
                      stick_filter_t *f) {
    stick_filter_cfg_t only = *cfg;
    only.center_auto = 0;
    only.deadzone = 0;
    for (int i = 0; i < STICK_AXES; i++) only.center[i] = 128.0f;
    stick_filter_init(f, &only);
    for (size_t i = 0; i < n; i++) {
        memcpy(v[i], s[i].ax, STICK_AXES);
        stick_filter_apply(f, &only, s[i].t_us, v[i]);
    }
}

/* ---- Automatic tuning ---- */

typedef struct { float jerks, shake, lag_ms; } quality_t;

/* jerks: samples far from the reference. shake: back-and-forth travel, felt as trembling.
 * lag_ms: shift that lines the output up with the reference during fast movement. */
static quality_t measure(const stick_analysis_t *a, const stick_filter_cfg_t *cfg, uint8_t *const ref[STICK_AXES], uint8_t (*v)[STICK_AXES], size_t n) {
    const stick_sample_t *s = a->s;
    quality_t q = { 0, 0, 0 };
    double err[TUNE_MAX_LAG + 1] = { 0 };
    size_t fast = 0;
    for (int ax = 0; ax < STICK_AXES; ax++) {
        const uint8_t *r = ref[ax];
        for (size_t i = TUNE_MAX_LAG; i < n; i++) {
            if (s[i].phase == PHASE_REST || s[i].phase != s[i - TUNE_MAX_LAG].phase) continue;
            if (off_reference(a, r, i, v[i][ax]) > JERK) q.jerks++;
            int travel = 0;
            for (size_t k = i - 4; k <= i; k++) travel += iabs((int)v[k][ax] - v[k - 1][ax]);
            q.shake += (float)(travel - iabs((int)v[i][ax] - v[i - 5][ax]));
            /* Sustained movement only: noise makes the reference twitch, too. */
            if (iabs((int)r[i] - r[i - 12]) <= 24) continue;
            fast++;
            for (int l = 0; l <= TUNE_MAX_LAG; l++) {
                double d = (double)v[i][ax] - r[i - (size_t)l];
                err[l] += d * d;
            }
        }
    }
    if (fast < 50) {
        /* Nothing moved fast enough to time. The filter works at full strength only part of the time. */
        if (cfg && cfg->noise_enable) q.lag_ms = (float)(cfg->noise_window_ms / 2 + cfg->noise_smooth_ms) / 4.0f;
        return q;
    }
    int best = 0;
    for (int l = 1; l <= TUNE_MAX_LAG; l++) if (err[l] < err[best]) best = l;
    double at = best;
    if (best > 0 && best < TUNE_MAX_LAG) {      /* parabola through the minimum: finer than one report */
        double c = err[best - 1] - 2 * err[best] + err[best + 1];
        if (c > 0) at += (err[best - 1] - err[best + 1]) / (2 * c);
    }
    /* mean interval, not the median: Bluetooth intervals are uneven */
    q.lag_ms = (float)(at * a->play_s[n - 1] * 1000.0 / (double)(n - 1));
    return q;
}

static float cost(quality_t q, quality_t raw) {
    return 100.0f * q.jerks / raw.jerks + 100.0f * q.shake / raw.shake + TUNE_LAG_WEIGHT * q.lag_ms;
}

/* A real noise peak stands out from both neighbours. A stick bouncing on its spring after a release
 * does not do that, so a healthy pad scores next to nothing. */
static float peaks_per_minute(const stick_analysis_t *a, size_t n) {
    const stick_sample_t *s = a->s;
    size_t peaks = 0, moving = 0;
    for (size_t i = 1; i + 1 < n; i++) {
        if (s[i].phase == PHASE_REST || !continuous(s, i) || !continuous(s, i + 1)) continue;
        moving++;
        for (int ax = 0; ax < STICK_AXES; ax++) {
            int l = (int)s[i].ax[ax] - s[i - 1].ax[ax], r = (int)s[i].ax[ax] - s[i + 1].ax[ax];
            if ((l >= PEAK && r >= PEAK) || (l <= -PEAK && r <= -PEAK)) peaks++;
        }
    }
    return moving ? (float)peaks / ((float)moving * a->report_ms / 60000.0f) : 0.0f;
}

/* Tries the smoothing and timing settings on the recording itself. */
static bool tune(stick_analysis_t *a, uint8_t *const ref[STICK_AXES]) {
    static const int windows[] = { 10, 14, 18, 22, 26, 32 }, smooths[] = { 0, 4, 7, 10, 14, 20 }, holds[] = { 8, 12, 16 };
    size_t n = a->n < TUNE_MAX_SAMPLES ? a->n : TUNE_MAX_SAMPLES;
    uint8_t (*v)[STICK_AXES] = malloc(n * sizeof(*v));
    if (!v) return false;
    stick_filter_t f;

    for (size_t i = 0; i < n; i++) memcpy(v[i], a->s[i].ax, STICK_AXES);
    quality_t raw = measure(a, NULL, ref, v, n);
    a->peaks_per_min = peaks_per_minute(a, n);
    a->healthy = a->peaks_per_min < HEALTHY_PEAKS;
    if (a->healthy || raw.jerks < 1 || raw.shake < 1) {
        /* Nothing to smooth: do not pay for it with a delay. */
        a->cfg.noise_enable = 0;
        a->cfg.noise_window_ms = 0;
        run_plain(&a->cfg, a->s, n, v, &f);
        a->lag_ms = measure(a, &a->cfg, ref, v, n).lag_ms;
        free(v);
        return true;
    }

    stick_filter_cfg_t best = a->cfg;
    float best_cost = 1e9f;
    for (int stage = 0; stage < 2; stage++) {
        for (size_t i = 0; i < (stage ? 1 : sizeof(windows) / sizeof(*windows)); i++) {
            for (size_t k = 0; k < (stage ? sizeof(holds) / sizeof(*holds) : sizeof(smooths) / sizeof(*smooths)); k++) {
                stick_filter_cfg_t c = best;
                if (stage) {
                    c.spike_hold_ms = holds[k];
                    if (c.spike_hold_ms < a->hold_floor_ms) continue;
                } else {
                    c.noise_window_ms = windows[i];
                    c.noise_smooth_ms = smooths[k];
                }
                run_plain(&c, a->s, n, v, &f);
                quality_t q = measure(a, &c, ref, v, n);
                float score = cost(q, raw);
#ifdef TUNE_TRACE
                printf("win %2d smooth %2d hold %2d: jerks %5.1f%% shake %5.1f%% lag %4.1f -> %.1f\n", c.noise_window_ms,
                       c.noise_smooth_ms, c.spike_hold_ms, 100 * q.jerks / raw.jerks, 100 * q.shake / raw.shake, q.lag_ms, score);
#endif
                if (score < best_cost - 0.1f) { best_cost = score; best = c; a->lag_ms = q.lag_ms; }
            }
        }
    }
    a->cfg = best;
    free(v);
    return true;
}

static bool judge(stick_analysis_t *a, uint8_t *const ref[STICK_AXES]) {
    uint8_t (*v)[STICK_AXES] = malloc(a->n * sizeof(*v));
    if (!v) return false;
    stick_filter_t f;
    run_plain(&a->cfg, a->s, a->n, v, &f);
    for (int ax = 0; ax < STICK_AXES; ax++) {
        a->axis[ax].delayed = (int)f.jumps_delayed[ax];
        bool in = false;
        for (size_t i = 0; i < a->n; i++) {
            bool off = a->s[i].phase != PHASE_REST && off_reference(a, ref[ax], i, v[i][ax]) > JERK;
            if (off && !in) a->axis[ax].jerks_out++;
            in = off;
        }
    }
    for (size_t k = 0; k < a->ev_count; k++) {
        stick_event_t *e = &a->ev[k];
        bool from_base = e->phase == PHASE_REST || e->ms * 1000.0f > REF_HALF_US;
        int worst = 0;
        for (size_t i = e->first; i < e->last; i++) {
            int d = from_base ? iabs((int)v[i][e->axis] - e->baseline) : off_reference(a, ref[e->axis], i, v[i][e->axis]);
            if (d > worst) worst = d;
        }
        e->removed = worst <= (from_base ? RETURN_TOLERANCE : JERK);
    }
    free(v);
    return true;
}

static int cmp_event(const void *pa, const void *pb) {
    const stick_event_t *a = pa, *b = pb;
    if (a->first != b->first) return a->first < b->first ? -1 : 1;
    return a->axis - b->axis;
}

bool stick_analyze(stick_analysis_t *a, const stick_sample_t *s, size_t n) {
    memset(a, 0, sizeof(*a));
    a->s = s;
    a->n = n;
    stick_filter_defaults(&a->cfg);
    for (int i = 0; i < STICK_AXES; i++) a->axis[i].noise = -1;
    if (n < 2) return false;

    a->out = malloc(n * sizeof(*a->out));
    a->play_s = malloc(n * sizeof(double));
    float *dts = malloc(n * sizeof(float));
    if (!a->out || !a->play_s || !dts) { free(dts); stick_analysis_free(a); return false; }

    size_t nd = 0;
    a->play_s[0] = 0;
    for (size_t i = 1; i < n; i++) {
        double d = continuous(s, i) ? (double)(s[i].t_us - s[i - 1].t_us) / 1e6 : 0;
        a->play_s[i] = a->play_s[i - 1] + d;
        if (d > 0) dts[nd++] = (float)(d * 1000);
    }
    if (nd) { qsort(dts, nd, sizeof(float), cmp_float); a->report_ms = dts[nd / 2]; }
    free(dts);

    uint8_t *ref[STICK_AXES] = { 0 };
    bool ok = true;
    for (int i = 0; i < STICK_AXES; i++) if (!(ref[i] = reference(a, i))) ok = false;

    for (size_t b = 0; ok && b < n;) {
        size_t e = b + 1;
        while (e < n && continuous(s, e)) e++;
        for (int ax = 0; ax < STICK_AXES; ax++) {
            if (s[b].phase == PHASE_REST) scan_rest(a, ax, b, e);
            else scan_motion(a, ax, ref[ax], b, e);
        }
        b = e;
    }
    float far_l = find_rest_positions(a, 0), far_r = find_rest_positions(a, 1);
    recommend(a, far_l > far_r ? far_l : far_r);
    if (a->ev_count) qsort(a->ev, a->ev_count, sizeof(*a->ev), cmp_event);
    ok = ok && tune(a, ref) && judge(a, ref);
    for (int i = 0; i < STICK_AXES; i++) free(ref[i]);
    if (!ok) { stick_analysis_free(a); return false; }

    for (size_t k = 0; k < a->ev_count; k++) {
        const stick_event_t *e = &a->ev[k];
        stick_axis_report_t *r = &a->axis[e->axis];
        r->events++;
        if (e->phase == PHASE_REST) r->events_rest++;
        if (e->removed) r->removed++;
        if (e->ms > r->longest_ms) r->longest_ms = e->ms;
        if (iabs(e->amplitude) > r->largest) r->largest = iabs(e->amplitude);
    }

    stick_filter_t f;
    stick_filter_init(&f, &a->cfg);
    for (size_t i = 0; i < n; i++) {
        memcpy(a->out[i], s[i].ax, STICK_AXES);
        stick_filter_apply(&f, &a->cfg, s[i].t_us, a->out[i]);
    }
    return true;
}

void stick_analysis_free(stick_analysis_t *a) {
    free(a->out);
    free(a->play_s);
    free(a->ev);
    memset(a, 0, sizeof(*a));
}

/* ---- JSON ---- */

/* Not-removed events first, then the largest: those are the ones worth looking at. */
static int cmp_event_ptr(const void *pa, const void *pb) {
    const stick_event_t *a = *(const stick_event_t *const *)pa, *b = *(const stick_event_t *const *)pb;
    if (a->removed != b->removed) return a->removed ? 1 : -1;
    if (iabs(a->amplitude) != iabs(b->amplitude)) return iabs(b->amplitude) - iabs(a->amplitude);
    return a->first < b->first ? -1 : a->first > b->first;
}

static void json_event(const stick_analysis_t *a, const stick_event_t *e, FILE *f) {
    const stick_sample_t *s = a->s;
    size_t b = e->first, z = e->last < a->n ? e->last : a->n - 1;
    while (b > 0 && continuous(s, b) && s[e->first].t_us - s[b - 1].t_us <= EVENT_CONTEXT_US) b--;
    while (z + 1 < a->n && continuous(s, z + 1) && s[z + 1].t_us - s[e->last < a->n ? e->last : a->n - 1].t_us <= EVENT_CONTEXT_US) z++;
    size_t step = (z - b) / 600 + 1;
    fprintf(f, "{\"axis\":%d,\"phase\":%d,\"at\":%.3f,\"ms\":%.1f,\"amp\":%d,\"base\":%d,\"removed\":%s,\"t\":[",
            e->axis, e->phase, a->play_s[e->first], e->ms, e->amplitude, e->baseline, e->removed ? "true" : "false");
    for (size_t i = b; i <= z; i += step)
        fprintf(f, "%s%.1f", i == b ? "" : ",", (a->play_s[i] - a->play_s[e->first]) * 1000);
    fputs("],\"raw\":[", f);
    for (size_t i = b; i <= z; i += step) fprintf(f, "%s%d", i == b ? "" : ",", s[i].ax[e->axis]);
    fputs("],\"out\":[", f);
    for (size_t i = b; i <= z; i += step) fprintf(f, "%s%d", i == b ? "" : ",", a->out[i][e->axis]);
    fputs("]}", f);
}

void stick_analysis_write_json(const stick_analysis_t *a, FILE *f) {
    double total = a->play_s[a->n - 1];
    fprintf(f, "{\"seconds\":%.2f,\"samples\":%zu,\"reportMs\":%.2f,\"eventCount\":%zu,",
            total, a->n, a->report_ms, a->ev_count);
    fprintf(f, "\"cfg\":{\"window\":%d,\"smooth\":%d,\"lag\":%.1f,\"hold\":%d,\"base\":%d,\"slew\":%.1f,\"deadzone\":%d,\"center\":[%.1f,%.1f,%.1f,%.1f]},",
            a->cfg.noise_window_ms, a->cfg.noise_smooth_ms, a->lag_ms, a->cfg.spike_hold_ms, a->cfg.spike_base, a->cfg.spike_slew_per_ms, a->cfg.deadzone,
            a->cfg.center[0], a->cfg.center[1], a->cfg.center[2], a->cfg.center[3]);
    fputs("\"axes\":[", f);
    for (int i = 0; i < STICK_AXES; i++) {
        const stick_axis_report_t *r = &a->axis[i];
        fprintf(f, "%s{\"restCount\":%d,\"restMin\":%.1f,\"restMax\":%.1f,\"restMid\":%.1f,\"noise\":%d,"
                   "\"events\":%d,\"eventsRest\":%d,\"removed\":%d,\"longestMs\":%.1f,\"largest\":%d,\"jerksOut\":%d,\"delayed\":%d}",
                i ? "," : "", r->rest_count, r->rest_min, r->rest_max, r->rest_mid, r->noise,
                r->events, r->events_rest, r->removed, r->longest_ms, r->largest, r->jerks_out, r->delayed);
    }
    fputs("],\"phases\":[", f);
    bool first = true;
    for (size_t i = 0; i < a->n; i++) {
        if (i && a->s[i].phase == a->s[i - 1].phase) continue;
        fprintf(f, "%s{\"id\":%d,\"at\":%.3f}", first ? "" : ",", a->s[i].phase, a->play_s[i]);
        first = false;
    }
    /* Overview: min/max per time bucket, so that one-sample spikes stay visible. */
    fputs("],\"overview\":[", f);
    size_t i = 0;
    first = true;
    for (int b = 0; b < OVERVIEW_BUCKETS && i < a->n; b++) {
        double end = total * (b + 1) / OVERVIEW_BUCKETS;
        uint8_t lo[STICK_AXES], hi[STICK_AXES];
        size_t start = i;
        for (; i < a->n && (a->play_s[i] <= end || b == OVERVIEW_BUCKETS - 1); i++) {
            for (int k = 0; k < STICK_AXES; k++) {
                uint8_t v = a->s[i].ax[k];
                if (i == start || v < lo[k]) lo[k] = v;
                if (i == start || v > hi[k]) hi[k] = v;
            }
        }
        if (i == start) continue;
        fprintf(f, "%s[%.3f,%d,%d,%d,%d,%d,%d,%d,%d]", first ? "" : ",", a->play_s[start],
                lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], lo[3], hi[3]);
        first = false;
    }
    fputs("],\"events\":[", f);
    const stick_event_t **order = a->ev_count ? malloc(a->ev_count * sizeof(*order)) : NULL;
    if (order) {
        for (size_t k = 0; k < a->ev_count; k++) order[k] = &a->ev[k];
        qsort(order, a->ev_count, sizeof(*order), cmp_event_ptr);
        for (size_t k = 0; k < a->ev_count && k < MAX_JSON_EVENTS; k++) {
            if (k) fputc(',', f);
            json_event(a, order[k], f);
        }
        free(order);
    }
    fputs("]}", f);
}
