#include "precislide/curve.h"

#include <math.h>
#include <string.h>
#include <strings.h>

static double clamp_d(double v, double lo, double hi) {
    if (!isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void ps_curve_defaults(PsCurveConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->units_mode = CURVE_UNITS_AUTO;
    cfg->shape = CURVE_TYPE_SMOOTHSTEP;
    cfg->ref_span_mm = 75.0;
    cfg->v_low = 0.20;
    cfg->v_high = 2.20;
    cfg->gain_min = 0.65;
    cfg->gain_max = 3.20;
    cfg->exponent = 2.0;
    cfg->dt_min_sec = 0.004;
    cfg->dt_max_sec = 0.120;
}

PsCurveUnitsMode ps_curve_parse_units(const char *str) {
    if (!str) return CURVE_UNITS_AUTO;
    if (strcasecmp(str, "mm") == 0) return CURVE_UNITS_MM;
    if (strcasecmp(str, "pad") == 0) return CURVE_UNITS_PAD;
    return CURVE_UNITS_AUTO;
}

PsCurveShape ps_curve_parse_shape(const char *str) {
    if (!str) return CURVE_TYPE_SMOOTHSTEP;
    if (strcasecmp(str, "linear") == 0) return CURVE_TYPE_LINEAR;
    if (strcasecmp(str, "exponential") == 0 || strcasecmp(str, "exp") == 0) {
        return CURVE_TYPE_EXPONENTIAL;
    }
    if (strcasecmp(str, "piecewise") == 0 || strcasecmp(str, "lut") == 0) {
        return CURVE_TYPE_PIECEWISE;
    }
    return CURVE_TYPE_SMOOTHSTEP;
}

double ps_curve_normalize(const PsCurveConfig *cfg, double delta_units,
                          int axis_span, int res_units_per_mm) {
    if (!cfg || !isfinite(delta_units)) return 0.0;
    if (cfg->units_mode != CURVE_UNITS_PAD &&
        res_units_per_mm >= 5 && res_units_per_mm <= 200 &&
        cfg->ref_span_mm > 1.0) {
        double denom = (double)res_units_per_mm * cfg->ref_span_mm;
        return delta_units / denom;
    }
    if (axis_span <= 0) return 0.0;
    return delta_units / (double)axis_span;
}

double ps_curve_normalize_mm(const PsCurveConfig *cfg, double delta_mm, double pad_axis_mm) {
    if (!cfg || !isfinite(delta_mm)) return 0.0;
    if (cfg->units_mode != CURVE_UNITS_MM && isfinite(pad_axis_mm) && pad_axis_mm > 1.0) {
        return delta_mm / pad_axis_mm;
    }
    double ref = (cfg->ref_span_mm > 1.0) ? cfg->ref_span_mm : 75.0;
    return delta_mm / ref;
}

static double eval_piecewise(const PsCurveConfig *cfg, double vel) {
    int n = cfg->point_count;
    if (n <= 0) return cfg->gain_min;
    if (vel <= cfg->points[0][0]) return cfg->points[0][1];
    if (vel >= cfg->points[n - 1][0]) return cfg->points[n - 1][1];

    for (int i = 0; i < n - 1; i++) {
        double v0 = cfg->points[i][0];
        double v1 = cfg->points[i + 1][0];
        if (vel >= v0 && vel <= v1 && v1 > v0) {
            double f = (vel - v0) / (v1 - v0);
            return cfg->points[i][1] + f * (cfg->points[i + 1][1] - cfg->points[i][1]);
        }
    }
    return cfg->gain_max;
}

double ps_curve_apply(const PsCurveConfig *cfg, double norm_d, double dt_sec, double *vel_out) {
    if (!cfg || !isfinite(norm_d) || !isfinite(dt_sec)) return 0.0;

    double dt_lo = (cfg->dt_min_sec > 0.0005) ? cfg->dt_min_sec : 0.004;
    double dt_hi = (cfg->dt_max_sec > dt_lo) ? cfg->dt_max_sec : 0.120;
    dt_sec = clamp_d(dt_sec, dt_lo, dt_hi);

    double vel = fabs(norm_d) / dt_sec;
    if (vel_out) *vel_out = vel;

    double gain = cfg->gain_min;
    if (cfg->shape == CURVE_TYPE_PIECEWISE && cfg->point_count >= 2) {
        gain = eval_piecewise(cfg, vel);
        if (!isfinite(gain) || gain < 0.0) gain = 0.0;
        return norm_d * gain * 100.0;
    }

    double span = cfg->v_high - cfg->v_low;
    double t = (span > 1e-6) ? clamp_d((vel - cfg->v_low) / span, 0.0, 1.0) : 0.0;

    double factor = t;
    if (cfg->shape == CURVE_TYPE_SMOOTHSTEP) {
        factor = t * t * (3.0 - 2.0 * t);
    } else if (cfg->shape == CURVE_TYPE_EXPONENTIAL) {
        double exp_v = (cfg->exponent > 0.1) ? cfg->exponent : 2.0;
        factor = pow(t, exp_v);
    } /* CURVE_TYPE_LINEAR uses factor = t directly */

    gain = cfg->gain_min + (cfg->gain_max - cfg->gain_min) * factor;
    if (!isfinite(gain) || gain < 0.0) gain = 0.0;
    return norm_d * gain * 100.0;
}

double ps_scale_to_device(double linear_pct, double max_pct, PsPerceptualScale scale, double gamma) {
    if (!isfinite(linear_pct) || max_pct <= 0.0) return 0.0;
    double norm = clamp_d(linear_pct / max_pct, 0.0, 1.0);
    if (scale == SCALE_PERCEPTUAL && gamma > 0.2) {
        norm = pow(norm, gamma);
    }
    return norm * max_pct;
}

double ps_scale_from_device(double dev_pct, double max_pct, PsPerceptualScale scale, double gamma) {
    if (!isfinite(dev_pct) || max_pct <= 0.0) return 0.0;
    double norm = clamp_d(dev_pct / max_pct, 0.0, 1.0);
    if (scale == SCALE_PERCEPTUAL && gamma > 0.2) {
        norm = pow(norm, 1.0 / gamma);
    }
    return norm * max_pct;
}

int ps_quantize_step(double target_pct, int last_sent, double step_pct,
                     double min_pct, double max_pct, int wrap) {
    if (!isfinite(target_pct)) return last_sent;
    if (max_pct < min_pct) max_pct = min_pct;

    if (wrap && max_pct > min_pct) {
        double span = max_pct - min_pct;
        while (target_pct > max_pct) target_pct -= span;
        while (target_pct < min_pct) target_pct += span;
    } else {
        target_pct = clamp_d(target_pct, min_pct, max_pct);
    }

    if (step_pct > 0.5) {
        double snapped = round(target_pct / step_pct) * step_pct;
        int val = (int)llround(clamp_d(snapped, min_pct, max_pct));
        return val;
    }

    return (int)llround(target_pct);
}
