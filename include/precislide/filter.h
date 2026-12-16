#ifndef PRECISLIDE_FILTER_H
#define PRECISLIDE_FILTER_H

typedef enum {
    PS_FILTER_NONE = 0,
    PS_FILTER_ONE_EURO
} PsFilterMode;

typedef struct {
    PsFilterMode mode;
    double min_cutoff_hz;
    double beta;
    double d_cutoff_hz;
    int initialized;
    long long last_ms;
    double x_hat;
    double y_hat;
    double dx_hat;
    double dy_hat;
    double prev_raw_x;
    double prev_raw_y;
    double vel_ema;
} PsOneEuroFilter;

void ps_filter_init(PsOneEuroFilter *f, PsFilterMode mode, double min_cutoff_hz, double beta);
void ps_filter_reset(PsOneEuroFilter *f, double x, double y, long long t_ms);

/* Smooth sample (x, y) at monotonic time t_ms. Handles anchor seeding & mid-swipe reversals. */
void ps_filter_step(PsOneEuroFilter *f, double x, double y, long long t_ms,
                    double *out_x, double *out_y, double *out_dt_sec);

double ps_filter_smooth_vel(PsOneEuroFilter *f, double raw_vel);

#endif
