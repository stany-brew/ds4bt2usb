#include "stick_report.h"
#include <stdlib.h>
#include <string.h>

static const char k_report_html[] = {
#embed "report.html"
    , 0
};
#define REPORT_MARKER "/*DATA*/"

bool stick_samples_push(stick_samples_t *s, stick_sample_t v) {
    if (s->n == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 65536;
        stick_sample_t *p = realloc(s->v, cap * sizeof(*p));
        if (!p) return false;
        s->v = p;
        s->cap = cap;
    }
    s->v[s->n++] = v;
    return true;
}

void stick_csv_read(FILE *f, stick_samples_t *s) {
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        int ph, a, b, c, d;
        unsigned long long t;
        if (sscanf(line, "%d,%llu,%*u,%d,%d,%d,%d", &ph, &t, &a, &b, &c, &d) != 6) continue;
        if (ph < 0 || ph >= PHASE_COUNT || ((a | b | c | d) & ~255)) continue;
        if (!stick_samples_push(s, (stick_sample_t){ t, (uint8_t)ph, { (uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d } })) break;
    }
}

void stick_csv_write(FILE *f, const stick_samples_t *s) {
    fputs("phase,t_us,host_us,lx,ly,rx,ry\n", f);
    for (size_t i = 0; i < s->n; i++) {
        const stick_sample_t *v = &s->v[i];
        fprintf(f, "%d,%llu,0,%d,%d,%d,%d\n", v->phase, (unsigned long long)v->t_us, v->ax[0], v->ax[1], v->ax[2], v->ax[3]);
    }
}

bool stick_report_write(const stick_analysis_t *a, FILE *f) {
    const char *mark = strstr(k_report_html, REPORT_MARKER);
    if (!mark) return false;
    fwrite(k_report_html, 1, (size_t)(mark - k_report_html), f);
    stick_analysis_write_json(a, f);
    fputs(mark + strlen(REPORT_MARKER), f);
    return !ferror(f);
}
