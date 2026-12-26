#include "stick_filter.h"
#include "stick_analysis.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("  FAIL %s:%d: %s\n", __func__, __LINE__, #cond); g_failed++; } } while (0)

#define STEP_US 4000u

typedef struct { stick_filter_cfg_t cfg; stick_filter_t f; uint64_t t; } rig_t;

/* Everything off except spike rejection, so that outputs can be compared exactly. */
static rig_t rig(void) {
    rig_t r;
    stick_filter_defaults(&r.cfg);
    r.cfg.center_auto = 0;
    r.cfg.noise_enable = 0;
    r.cfg.deadzone = 0;
    r.t = 1000000;
    stick_filter_init(&r.f, &r.cfg);
    return r;
}

static uint8_t feed_lx(rig_t *r, int v) {
    uint8_t ax[4] = { (uint8_t)v, 128, 128, 128 };
    r->t += STEP_US;
    stick_filter_apply(&r->f, &r->cfg, r->t, ax);
    return ax[0];
}

static void test_neutral_filter_changes_nothing(void) {
    rig_t r = rig();
    r.cfg.spike_enable = 0;
    for (int v = 0; v < 256; v++) CHECK(feed_lx(&r, v) == v);
}

static void test_short_spike_removed(void) {
    rig_t r = rig();
    for (int i = 0; i < 20; i++) feed_lx(&r, 128);
    CHECK(feed_lx(&r, 255) == 128);
    CHECK(feed_lx(&r, 250) == 128);
    CHECK(feed_lx(&r, 130) == 130);
    CHECK(r.f.spikes_removed[0] == 1);
    CHECK(r.f.jumps_delayed[0] == 0);
}

static void test_spike_on_held_stick_removed(void) {
    rig_t r = rig();
    for (int i = 0; i < 20; i++) feed_lx(&r, 255);
    CHECK(feed_lx(&r, 100) == 255);
    CHECK(feed_lx(&r, 254) == 254);
}

static void test_fast_flick_not_delayed(void) {
    static const int flick[] = { 128, 130, 145, 175, 210, 240, 255, 255 };
    rig_t r = rig();
    for (size_t i = 0; i < sizeof(flick) / sizeof(*flick); i++) CHECK(feed_lx(&r, flick[i]) == flick[i]);
}

static void test_real_jump_passes_after_hold(void) {
    rig_t r = rig();
    for (int i = 0; i < 20; i++) feed_lx(&r, 128);
    uint64_t start = r.t + STEP_US;
    while (feed_lx(&r, 255) != 255 && r.t < start + 100000) {}
    CHECK(r.t - start == (uint64_t)r.cfg.spike_hold_ms * 1000);
    CHECK(r.f.jumps_delayed[0] == 1);
}

static void test_long_spike_not_prolonged(void) {
    rig_t r = rig();
    for (int i = 0; i < 20; i++) feed_lx(&r, 128);
    for (int i = 0; i < 10; i++) feed_lx(&r, 255);
    CHECK(feed_lx(&r, 129) == 129);
}

static void test_lost_reports_are_not_a_spike(void) {
    rig_t r = rig();
    feed_lx(&r, 128);
    r.t += 40000;
    CHECK(feed_lx(&r, 250) == 250);
    r.t += 5000000; /* reconnect */
    CHECK(feed_lx(&r, 0) == 0);
}

static void test_other_axes_not_held(void) {
    rig_t r = rig();
    for (int i = 0; i < 20; i++) feed_lx(&r, 128);
    uint8_t ax[4] = { 255, 140, 90, 131 };
    r.t += STEP_US;
    stick_filter_apply(&r.f, &r.cfg, r.t, ax);
    CHECK(ax[0] == 128 && ax[1] == 140 && ax[2] == 90 && ax[3] == 131);
}

static void test_center_learned_and_range_kept(void) {
    rig_t r = rig();
    r.cfg.center_auto = 1;
    int v = 0;
    for (int i = 0; i < 2000; i++) v = feed_lx(&r, 140);
    CHECK(v >= 127 && v <= 129);
    for (int x = 140; x < 255; x += 10) feed_lx(&r, x);
    CHECK(feed_lx(&r, 255) == 255);
    for (int x = 255; x > 0; x -= 10) feed_lx(&r, x);
    CHECK(feed_lx(&r, 0) == 0);
}

static void test_center_not_learned_from_held_stick(void) {
    rig_t r = rig();
    r.cfg.center_auto = 1;
    int v = 0;
    for (int i = 0; i < 2000; i++) v = feed_lx(&r, 190); /* far from the center */
    CHECK(v == 190);
    /* X rests at 128+12 but Y is pushed: a thumb is on the stick */
    for (int i = 0; i < 2000; i++) {
        uint8_t ax[4] = { 140, 0, 128, 128 };
        r.t += STEP_US;
        stick_filter_apply(&r.f, &r.cfg, r.t, ax);
        v = ax[0];
    }
    CHECK(v == 140);
}

static void test_deadzone(void) {
    rig_t r = rig();
    r.cfg.deadzone = 10;
    CHECK(feed_lx(&r, 136) == 128);
    CHECK(feed_lx(&r, 120) == 128);
    CHECK(feed_lx(&r, 150) > 128);
    for (int x = 150; x < 255; x += 20) feed_lx(&r, x);
    CHECK(feed_lx(&r, 255) == 255);
}

static void test_noise_burst_smoothed(void) {
    /* Shape taken from a real recording: a slow move with the track lifting every other report. */
    static const int burst[] = { 0, 45, 0, 12, 38, 0, 0, 50, 21, 0, 47, 0, 0, 30, 0, 42 };
    rig_t r = rig();
    r.cfg.noise_enable = 1;
    int prev = 0, worst = 0, back = 0;
    for (int i = 0; i < 400; i++) {
        int truth = 200 - i / 4, noise = i > 100 ? burst[i % 16] : 0;
        uint8_t ax[4] = { (uint8_t)(truth + noise), 128, 128, 128 };
        r.t += 1800;
        stick_filter_apply(&r.f, &r.cfg, r.t, ax);
        if (i > 130) {
            if (abs(ax[0] - truth) > worst) worst = abs(ax[0] - truth);
            if (abs(ax[0] - prev) > back) back = abs(ax[0] - prev);
        }
        prev = ax[0];
    }
    CHECK(worst <= 20);   /* 50 before the filter */
    CHECK(back <= 5);
}

static void test_noise_filter_keeps_clean_flicks_fast(void) {
    rig_t r = rig();
    r.cfg.noise_enable = 1;
    int in[60], out[60];
    for (int i = 0; i < 60; i++) {
        in[i] = i < 10 ? 128 : i < 20 ? 128 + (i - 10) * 13 : i < 40 ? 255 : i < 50 ? 255 - (i - 40) * 13 : 128;
        out[i] = feed_lx(&r, in[i]);
        /* median of three: exactly one report behind */
        if (i > 0) CHECK(abs(out[i] - in[i - 1]) <= 1);
    }
}

static void test_analysis(void) {
    enum { N = 5000 };
    stick_sample_t *s = calloc(N, sizeof(*s));
    for (int i = 0; i < N; i++) {
        s[i].t_us = 1000 + (uint64_t)i * STEP_US;
        s[i].phase = PHASE_REST;
        s[i].ax[0] = (uint8_t)(134 + i % 2);
        s[i].ax[1] = s[i].ax[2] = s[i].ax[3] = 128;
    }
    s[1000].ax[0] = 255;                                   /* 4 ms, removable */
    for (int i = 2000; i < 2003; i++) s[i].ax[1] = 0;      /* 12 ms, removable */
    for (int i = 3000; i < 3050; i++) s[i].ax[1] = 255;    /* 200 ms, too long */

    stick_analysis_t a;
    CHECK(stick_analyze(&a, s, N));
    CHECK(a.ev_count == 3);
    CHECK(a.axis[0].events == 1 && a.axis[0].removed == 1);
    CHECK(a.axis[1].events == 2 && a.axis[1].removed == 1);
    CHECK(a.axis[1].longest_ms > 199 && a.axis[1].longest_ms < 201);
    CHECK(a.axis[2].events == 0 && a.axis[2].noise == 0);
    CHECK(a.cfg.center[0] > 133 && a.cfg.center[0] < 136);
    CHECK(a.cfg.spike_hold_ms == 16);
    CHECK(a.out[1000][0] == 128);
    CHECK(a.out[4999][0] == 128);
    stick_analysis_free(&a);

    /* The same shape while moving: a slow sweep must produce no events, a spike on it must. */
    for (int i = 0; i < N; i++) {
        s[i].phase = PHASE_CIRCLES;
        int v = i % 1000 < 500 ? (i % 1000) / 2 : 250 - (i % 1000 - 500) / 2;
        s[i].ax[0] = (uint8_t)v;
        s[i].ax[1] = 128;
    }
    CHECK(stick_analyze(&a, s, N));
    CHECK(a.ev_count == 0);
    CHECK(a.healthy && !a.cfg.noise_enable && a.cfg.noise_window_ms == 0);
    stick_analysis_free(&a);
    s[400].ax[0] = 20;
    CHECK(stick_analyze(&a, s, N));
    CHECK(a.ev_count == 1 && a.ev[0].removed);
    stick_analysis_free(&a);
    free(s);
}

static void test_tuning_on_noisy_stick(void) {
    static const int burst[] = { 0, 45, 0, 12, 38, 0, 0, 50, 21, 0, 47, 0, 0, 30, 0, 42 };
    enum { N = 12000 };
    stick_sample_t *s = calloc(N, sizeof(*s));
    for (int i = 0; i < N; i++) {
        int v = i % 1000 < 500 ? (i % 1000) / 3 : 166 - (i % 1000 - 500) / 3;
        s[i] = (stick_sample_t){ 1000 + (uint64_t)i * 1800, PHASE_CIRCLES, { (uint8_t)(v + burst[i % 16]), (uint8_t)v, 128, 128 } };
    }
    stick_analysis_t a;
    CHECK(stick_analyze(&a, s, N));
    CHECK(!a.healthy && a.cfg.noise_enable && a.cfg.noise_window_ms >= 10);
    CHECK(a.lag_ms > 0 && a.lag_ms < 15);
    CHECK(a.axis[0].events > 500 && a.axis[0].removed > a.axis[0].events * 9 / 10);
    CHECK(a.axis[1].events == 0);
    stick_analysis_free(&a);
    free(s);
}

int main(void) {
    test_neutral_filter_changes_nothing();
    test_short_spike_removed();
    test_spike_on_held_stick_removed();
    test_fast_flick_not_delayed();
    test_real_jump_passes_after_hold();
    test_long_spike_not_prolonged();
    test_lost_reports_are_not_a_spike();
    test_other_axes_not_held();
    test_center_learned_and_range_kept();
    test_center_not_learned_from_held_stick();
    test_deadzone();
    test_noise_burst_smoothed();
    test_noise_filter_keeps_clean_flicks_fast();
    test_analysis();
    test_tuning_on_noisy_stick();
    printf(g_failed ? "%d check(s) FAILED\n" : "All stick filter tests passed\n", g_failed);
    return g_failed ? 1 : 0;
}
