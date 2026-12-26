/* Finds spikes and resting drift in a stick recording and replays it through stick_filter. */
#ifndef STICK_ANALYSIS_H
#define STICK_ANALYSIS_H

#include <stdio.h>
#include <stddef.h>
#include "stick_filter.h"

enum { PHASE_FREE = 0, PHASE_REST = 1, PHASE_CIRCLES = 2, PHASE_FLICKS = 3, PHASE_COUNT = 4 };

#define STICK_GAP_US 100000u  /* a longer pause between samples splits the recording */

typedef struct {
    uint64_t t_us;            /* monotonic */
    uint8_t  phase;
    uint8_t  ax[STICK_AXES];
} stick_sample_t;

typedef struct {
    int    axis, phase;
    size_t first, last;       /* samples [first, last) are off the baseline */
    int    baseline;
    int    amplitude;         /* signed, largest deviation from the baseline */
    float  ms;
    bool   removed;           /* nothing of it is left after the filter */
} stick_event_t;

typedef struct {
    int   rest_count;                 /* how many times the stick came to rest near the center */
    float rest_min, rest_max, rest_mid;
    int   noise;                      /* peak-to-peak wobble in the hands-off phase, spikes excluded; -1 = no data */
    int   events, events_rest, removed;
    float longest_ms;
    int   largest;
    int   jerks_out;                  /* jerks still present after the filter */
    int   delayed;                    /* jumps the filter let through late: real flicks or long spikes */
} stick_axis_report_t;

typedef struct {
    const stick_sample_t *s;
    size_t               n;
    uint8_t            (*out)[STICK_AXES];   /* the recording after the filter */
    double              *play_s;             /* time without the pauses between phases */
    stick_event_t       *ev;
    size_t               ev_count, ev_cap;
    float                report_ms;          /* median interval between samples */
    stick_filter_cfg_t   cfg;                /* recommended settings, used for out[] */
    int                  hold_floor_ms;      /* spikes seen hands-off need at least this hold time */
    float                peaks_per_min;      /* noise while moving, all axes */
    bool                 healthy;            /* no noise worth smoothing */
    float                lag_ms;             /* delay the chosen settings add on this recording */
    stick_axis_report_t  axis[STICK_AXES];
} stick_analysis_t;

bool stick_analyze(stick_analysis_t *a, const stick_sample_t *s, size_t n);
void stick_analysis_free(stick_analysis_t *a);

/* Data object for report.html. */
void stick_analysis_write_json(const stick_analysis_t *a, FILE *f);

#endif
