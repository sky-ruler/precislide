#ifndef PRECISLIDE_CURVE_H
#define PRECISLIDE_CURVE_H

typedef enum {
    CURVE_UNITS_AUTO = 0,
    CURVE_UNITS_MM,
    CURVE_UNITS_PAD
} CurveUnitsMode;

typedef struct {
    CurveUnitsMode units_mode;
    double ref_span_mm;
    double v_low;
    double v_high;
    double gain_min;
    double gain_max;
    double dt_min_sec;
    double dt_max_sec;
} CurveConfig;

void curve_config_defaults(CurveConfig *cfg);
CurveUnitsMode curve_parse_units_mode(const char *str);

/*
 * Computes delta percentage from normalized displacement norm_d (1.0 = full span)
 * over dt_sec using the C1 cubic smoothstep precision velocity curve.
 */
double curve_apply_delta(const CurveConfig *cfg, double norm_d, double dt_sec, double *vel_out);

/*
 * Converts raw axis delta into normalized span units:
 * uses physical units/mm (`resolution / ref_span_mm`) when resolution > 0
 * and units_mode != CURVE_UNITS_PAD, else falls back to raw axis span.
 */
double curve_normalize_delta(const CurveConfig *cfg, double delta_units, int axis_span, int resolution_units_per_mm);

#endif
