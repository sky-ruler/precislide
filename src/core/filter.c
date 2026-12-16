#include "precislide/filter.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static double calc_alpha(double cutoff_hz, double dt_sec) {
    if (cutoff_hz <= 0.0 || dt_sec <= 0.0) return 1.0;
    double tau = 1.0 / (2.0 * M_PI * cutoff_hz);
    return 1.0 / (1.0 + (tau / dt_sec));
}

void ps_filter_init(PsOneEuroFilter *f, PsFilterMode mode, double min_cutoff_hz, double beta) {
    if (!f) return;
    memset(f, 0, sizeof(*f));
    f->mode = mode;
    f->min_cutoff_hz = (min_cutoff_hz > 0.1) ? min_cutoff_hz : 3.5;
    f->beta = (beta >= 0.0) ? beta : 0.08;
    f->d_cutoff_hz = 1.0;
}

void ps_filter_reset(PsOneEuroFilter *f, double x, double y, long long t_ms) {
    if (!f) return;
    if (!isfinite(x)) x = 0.0;
    if (!isfinite(y)) y = 0.0;
    f->initialized = 1;
    f->last_ms = t_ms;
    f->x_hat = x;
    f->y_hat = y;
    f->prev_raw_x = x;
    f->prev_raw_y = y;
    f->dx_hat = 0.0;
    f->dy_hat = 0.0;
    f->vel_ema = 0.0;
}

void ps_filter_step(PsOneEuroFilter *f, double x, double y, long long t_ms,
                    double *out_x, double *out_y, double *out_dt_sec) {
    if (!f || !isfinite(x) || !isfinite(y)) {
        if (out_x) *out_x = 0.0;
        if (out_y) *out_y = 0.0;
        if (out_dt_sec) *out_dt_sec = 0.008;
        return;
    }

    if (!f->initialized) {
        ps_filter_reset(f, x, y, t_ms);
        if (out_x) *out_x = x;
        if (out_y) *out_y = y;
        if (out_dt_sec) *out_dt_sec = 0.008;
        return;
    }

    double dt = (double)(t_ms - f->last_ms) / 1000.0;
    if (dt < 0.002) dt = 0.002;
    if (dt > 0.250) dt = 0.250;
    f->last_ms = t_ms;

    if (f->mode == PS_FILTER_NONE) {
        f->x_hat = x;
        f->y_hat = y;
        if (out_x) *out_x = x;
        if (out_y) *out_y = y;
        if (out_dt_sec) *out_dt_sec = dt;
        return;
    }

    double raw_dx = x - f->prev_raw_x;
    double raw_dy = y - f->prev_raw_y;
    f->prev_raw_x = x;
    f->prev_raw_y = y;

    /* Signed-reversal guard: snap derivative smoothly without overshoot on quick flips. */
    if ((raw_dx * f->dx_hat < 0.0 && fabs(raw_dx) > 0.15) ||
        (raw_dy * f->dy_hat < 0.0 && fabs(raw_dy) > 0.15)) {
        f->dx_hat = raw_dx / dt;
        f->dy_hat = raw_dy / dt;
        f->x_hat = x;
        f->y_hat = y;
        if (out_x) *out_x = x;
        if (out_y) *out_y = y;
        if (out_dt_sec) *out_dt_sec = dt;
        return;
    }

    double dx = (x - f->x_hat) / dt;
    double dy = (y - f->y_hat) / dt;
    double ad = calc_alpha(f->d_cutoff_hz, dt);
    f->dx_hat = ad * dx + (1.0 - ad) * f->dx_hat;
    f->dy_hat = ad * dy + (1.0 - ad) * f->dy_hat;

    double speed = hypot(f->dx_hat, f->dy_hat);
    double cutoff = f->min_cutoff_hz + f->beta * speed;
    double a = calc_alpha(cutoff, dt);

    f->x_hat = a * x + (1.0 - a) * f->x_hat;
    f->y_hat = a * y + (1.0 - a) * f->y_hat;

    if (out_x) *out_x = f->x_hat;
    if (out_y) *out_y = f->y_hat;
    if (out_dt_sec) *out_dt_sec = dt;
}

double ps_filter_smooth_vel(PsOneEuroFilter *f, double raw_vel) {
    if (!f || !isfinite(raw_vel)) return 0.0;
    if (f->vel_ema <= 0.0) {
        f->vel_ema = raw_vel;
    } else {
        f->vel_ema = 0.55 * raw_vel + 0.45 * f->vel_ema;
    }
    return f->vel_ema;
}
