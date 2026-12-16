#include "curve.h"

#include <math.h>
#include <strings.h>

void curve_config_defaults(CurveConfig *cfg) {
    if (!cfg) return;
    cfg->units_mode = CURVE_UNITS_AUTO;
    cfg->ref_span_mm = 75.0;
    cfg->v_low = 0.20;
    cfg->v_high = 2.20;
    cfg->gain_min = 0.65;
    cfg->gain_max = 3.20;
    cfg->dt_min_sec = 0.004;
    cfg->dt_max_sec = 0.120;
}

CurveUnitsMode curve_parse_units_mode(const char *str) {
    if (!str) return CURVE_UNITS_AUTO;
    if (strcasecmp(str, "mm") == 0) return CURVE_UNITS_MM;
    if (strcasecmp(str, "pad") == 0) return CURVE_UNITS_PAD;
    return CURVE_UNITS_AUTO;
}

double curve_normalize_delta(const CurveConfig *cfg, double delta_units, int axis_span, int resolution_units_per_mm) {
    if (!cfg) return 0.0;
    if (cfg->units_mode != CURVE_UNITS_PAD && resolution_units_per_mm > 0 && cfg->ref_span_mm > 1.0) {
        double denom = (double)resolution_units_per_mm * cfg->ref_span_mm;
        return delta_units / denom;
    }
    if (axis_span <= 0) return 0.0;
    return delta_units / (double)axis_span;
}

double curve_apply_delta(const CurveConfig *cfg, double norm_d, double dt_sec, double *vel_out) {
    if (!cfg) return 0.0;
    if (dt_sec < cfg->dt_min_sec) dt_sec = cfg->dt_min_sec;
    if (dt_sec > cfg->dt_max_sec) dt_sec = cfg->dt_max_sec;

    double vel = fabs(norm_d) / dt_sec;
    if (vel_out) *vel_out = vel;

    double span = cfg->v_high - cfg->v_low;
    double t = (span > 1e-6) ? (vel - cfg->v_low) / span : 0.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;

    double smooth = t * t * (3.0 - 2.0 * t);
    double gain = cfg->gain_min + (cfg->gain_max - cfg->gain_min) * smooth;
    return norm_d * gain * 100.0;
}
