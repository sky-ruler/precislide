#include "curve.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int approx(double a, double b, double eps) {
    return fabs(a - b) <= eps;
}

int main(void) {
    CurveConfig cfg;
    curve_config_defaults(&cfg);

    /* Slow glide (vel <= v_low=0.20) must use gain_min = 0.65 */
    double vel = 0.0;
    double slow = curve_apply_delta(&cfg, 0.01, 0.10, &vel); /* vel = 0.10 */
    assert(approx(vel, 0.10, 1e-6));
    assert(approx(slow, 0.65, 1e-6));

    /* Fast flick (vel >= v_high=2.20) must use gain_max = 3.20 */
    double fast = curve_apply_delta(&cfg, 0.35, 0.10, &vel); /* vel = 3.50 */
    assert(approx(vel, 3.50, 1e-6));
    assert(fast >= 100.0); /* 0.35 * 3.20 * 100 = 112% -> full 0-100 in 35% travel */

    /* Downward / left swipe preserves exact negative symmetry */
    double neg = curve_apply_delta(&cfg, -0.35, 0.10, &vel);
    assert(approx(neg, -fast, 1e-6));

    /* Monotonicity check across velocities */
    double prev_gain = 0.0;
    for (double v = 0.05; v <= 3.0; v += 0.15) {
        double dt = 0.05;
        double nd = v * dt;
        double dp = curve_apply_delta(&cfg, nd, dt, NULL);
        double gain = dp / (nd * 100.0);
        assert(gain + 1e-9 >= prev_gain);
        prev_gain = gain;
    }

    /* Physical mm/s normalization vs pad-fraction fallback */
    double mm_norm = curve_normalize_delta(&cfg, 2325.0, 3679, 31); /* 31 * 75 = 2325 */
    assert(approx(mm_norm, 1.0, 1e-6));
    double pad_norm = curve_normalize_delta(&cfg, 1839.5, 3679, 0); /* resolution=0 -> fallback */
    assert(approx(pad_norm, 0.5, 1e-6));

    printf("test_curve: all assertions passed\n");
    return 0;
}
