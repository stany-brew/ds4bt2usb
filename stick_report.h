/* Stick recordings as CSV and the HTML report. */
#ifndef STICK_REPORT_H
#define STICK_REPORT_H

#include "stick_analysis.h"

typedef struct { stick_sample_t *v; size_t n, cap; } stick_samples_t;   /* free(v) */

bool stick_samples_push(stick_samples_t *s, stick_sample_t v);

/* Columns: phase, t_us, host_us, lx, ly, rx, ry, then anything. Lines that do not fit are skipped. */
void stick_csv_read(FILE *f, stick_samples_t *s);
void stick_csv_write(FILE *f, const stick_samples_t *s);

bool stick_report_write(const stick_analysis_t *a, FILE *f);

#endif
