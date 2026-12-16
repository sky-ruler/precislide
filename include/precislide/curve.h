#ifndef PRECISLIDE_CURVE_H
#define PRECISLIDE_CURVE_H

#include "precislide/types.h"

typedef enum {
    CURVE_UNITS_AUTO = 0,
    CURVE_UNITS_MM,
    CURVE_UNITS_PAD
} PsCurveUnitsMode;

typedef enum {
    CURVE_TYPE_SMOOTHSTEP = 0,
    CURVE_TYPE_LINEAR,
    CURVE_TYPE_EXPONENTIAL,
    CURVE_TYPE_PIECEWISE
} PsCurveShape;

typedef enum {
    SCALE_LINEAR = 0,
    SCALE_PERCEPTUAL
} PsPerceptualScale;

typedef struct {
    PsCurveUnitsMode units_mode;
    PsCurveShape shape;
    double ref_span_mm;
    double v_low;
    double v_high;
    double gain_min;
    double gain_max;
    double exponent;
    double dt_min_sec;
    double dt_max_sec;
    int point_count;
    double points[PRECISLIDE_MAX_CURVE_POINTS][2]; /* (velocity, gain) pairs */
} PsCurveConfig;

void ps_curve_defaults(PsCurveConfig *cfg);
PsCurveUnitsMode ps_curve_parse_units(const char *str);
PsCurveShape ps_curve_parse_shape(const char *str);

/* Normalize raw delta into effective spans; returns 0.0 on invalid/NaN input. */
double ps_curve_normalize(const PsCurveConfig *cfg, double delta_units,
                          int axis_span, int res_units_per_mm);

/* Normalize delta in millimeters against axis width/height (AUTO/PAD) or ref_span_mm (MM). */
double ps_curve_normalize_mm(const PsCurveConfig *cfg, double delta_mm, double pad_axis_mm);

/* Apply velocity curve returning percentage delta; monotonic, NaN-safe, zero-alloc. */
double ps_curve_apply(const PsCurveConfig *cfg, double norm_d, double dt_sec, double *vel_out);

/* Perceptual audio/display conversions in [0.0 .. 1.0]. */
double ps_scale_to_device(double linear_pct, double max_pct, PsPerceptualScale scale, double gamma);
double ps_scale_from_device(double dev_pct, double max_pct, PsPerceptualScale scale, double gamma);

/* Quantize continuous accumulator with optional step_pct hysteresis. */
int ps_quantize_step(double target_pct, int last_sent, double step_pct, double min_pct, double max_pct, int wrap);

#endif
