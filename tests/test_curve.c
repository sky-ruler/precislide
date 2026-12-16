#include "precislide/curve.h"
#include "precislide/filter.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int approx(double a, double b, double eps) {
    return fabs(a - b) <= eps;
}

int main(void) {
    PsCurveConfig cfg;
    ps_curve_defaults(&cfg);

    /* Smoothstep slow/fast + symmetry */
    double vel = 0.0;
    double slow = ps_curve_apply(&cfg, 0.01, 0.10, &vel);
    assert(approx(vel, 0.10, 1e-6));
    assert(approx(slow, 0.65, 1e-6));

    double fast = ps_curve_apply(&cfg, 0.35, 0.10, &vel);
    assert(fast >= 100.0);
    assert(approx(ps_curve_apply(&cfg, -0.35, 0.10, &vel), -fast, 1e-6));

    /* NaN / Inf / invalid divisor resilience */
    assert(ps_curve_apply(&cfg, NAN, 0.01, NULL) == 0.0);
    assert(ps_curve_apply(&cfg, 0.1, INFINITY, NULL) == 0.0);
    assert(ps_curve_normalize(&cfg, 100.0, 0, 0) == 0.0);
    assert(approx(ps_curve_normalize(&cfg, 2325.0, 3679, 31), 1.0, 1e-6));
    /* Bogus kernel resolution (2/mm or 999/mm) safely falls back to axis span */
    assert(approx(ps_curve_normalize(&cfg, 1000.0, 2000, 2), 0.5, 1e-6));
    assert(approx(ps_curve_normalize(&cfg, 1000.0, 2000, 999), 0.5, 1e-6));

    /* Monotonicity across smoothstep, linear, exponential, and piecewise LUT */
    PsCurveShape shapes[] = {CURVE_TYPE_SMOOTHSTEP, CURVE_TYPE_LINEAR, CURVE_TYPE_EXPONENTIAL};
    for (size_t s = 0; s < 3; s++) {
        cfg.shape = shapes[s];
        double prev_gain = 0.0;
        for (double v = 0.05; v <= 3.0; v += 0.15) {
            double dt = 0.05;
            double nd = v * dt;
            double dp = ps_curve_apply(&cfg, nd, dt, NULL);
            double g = dp / (nd * 100.0);
            assert(g + 1e-9 >= prev_gain);
            prev_gain = g;
        }
    }

    cfg.shape = CURVE_TYPE_PIECEWISE;
    cfg.point_count = 3;
    cfg.points[0][0] = 0.2; cfg.points[0][1] = 0.5;
    cfg.points[1][0] = 1.0; cfg.points[1][1] = 1.5;
    cfg.points[2][0] = 2.0; cfg.points[2][1] = 3.0;
    assert(approx(ps_curve_apply(&cfg, 0.06, 0.10, NULL), 6.0, 1e-6)); /* vel=0.6 -> gain=1.0 -> 6.0 */

    /* Perceptual scale roundtrip & monotonic quantization */
    double dev = ps_scale_to_device(50.0, 100.0, SCALE_PERCEPTUAL, 1.8);
    assert(dev < 50.0 && dev > 10.0);
    assert(approx(ps_scale_from_device(dev, 100.0, SCALE_PERCEPTUAL, 1.8), 50.0, 1e-6));
    assert(ps_quantize_step(23.2, 20, 5.0, 0.0, 100.0, 0) == 25);
    assert(ps_quantize_step(104.0, 99, 0.0, 0.0, 100.0, 1) == 4);

    /* One-Euro filter zero-spike anchor seeding & monotonic no-glitch tremor guard */
    PsOneEuroFilter f;
    ps_filter_init(&f, PS_FILTER_ONE_EURO, 12.0, 0.15);
    ps_filter_reset(&f, 55.0, 60.0, 1000);
    double ox = 0.0, oy = 0.0, dt = 0.0;
    double prev_y = 60.0;
    /* Smooth upward sweep in 0.8mm steps */
    for (int k = 1; k <= 5; k++) {
        ps_filter_step(&f, 55.0, 60.0 - 0.8 * (double)k, 1000 + k * 7, &ox, &oy, &dt);
        assert(oy <= prev_y);
        prev_y = oy;
    }
    /* Inject tiny +0.25mm downward sensor tremor while trailing: filtered output must stay bounded between oy and raw y, never jump wildly */
    double raw_tremor_y = (60.0 - 4.0) + 0.25;
    double before_y = prev_y;
    ps_filter_step(&f, 55.0, raw_tremor_y, 1042, &ox, &oy, &dt);
    assert(fabs(oy - before_y) < 1.0);

    /* ps_curve_normalize_mm uses pad axis span in AUTO/PAD and ref_span_mm in MM */
    ps_curve_defaults(&cfg);
    assert(approx(ps_curve_normalize_mm(&cfg, 59.34, 118.68), 0.5, 1e-6));
    cfg.units_mode = CURVE_UNITS_PAD;
    assert(approx(ps_curve_normalize_mm(&cfg, 36.47, 72.94), 0.5, 1e-6));
    cfg.units_mode = CURVE_UNITS_MM;
    assert(approx(ps_curve_normalize_mm(&cfg, 37.5, 118.68), 0.5, 1e-6));

    printf("test_curve: all assertions passed\n");
    return 0;
}
