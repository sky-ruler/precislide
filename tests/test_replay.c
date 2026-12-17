#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"
#include "precislide/curve.h"
#include "precislide/gesture.h"
#include "precislide/input.h"

#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern PsOsdBackend ps_osd_wob;

static void push_ev(PsTouchpadDevice *tp, uint16_t type, uint16_t code, int32_t val,
                    long long ms, PsInputFrame *out, int *nf, int cap) {
    struct input_event ev = {.type = type, .code = code, .value = val};
    *nf += ps_input_process_event(tp, 0, &ev, ms, out + *nf, cap - *nf);
}

static void init_vendor_pad(PsTouchpadDevice *tp, const char *name,
                            int max_x, int max_y, int res_x, int res_y,
                            int semi_mt, int bt, int buttonpad) {
    memset(tp, 0, sizeof(*tp));
    snprintf(tp->name, sizeof(tp->name), "%s", name);
    tp->fd = -1;
    tp->max_x = max_x;
    tp->max_y = max_y;
    tp->res_x = res_x;
    tp->res_y = res_y;
    tp->is_semi_mt = semi_mt;
    tp->is_bluetooth = bt;
    tp->is_buttonpad = buttonpad;
}

static void emit_syn_fingers(PsTouchpadDevice *tp, int n_fingers,
                             const double xs_mm[], const double ys_mm[],
                             int base_id, long long ms,
                             PsInputFrame *out, int *nf, int cap) {
    static const uint16_t tools[5] = {
        BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP,
        BTN_TOOL_QUADTAP, BTN_TOOL_QUINTTAP
    };
    for (int i = 0; i < n_fingers; i++) {
        int ux = (int)llround(xs_mm[i] * (tp->res_x > 0 ? tp->res_x : 30));
        int uy = (int)llround(ys_mm[i] * (tp->res_y > 0 ? tp->res_y : 30));
        push_ev(tp, EV_ABS, ABS_MT_SLOT, i, ms, out, nf, cap);
        push_ev(tp, EV_ABS, ABS_MT_TRACKING_ID, base_id + i, ms, out, nf, cap);
        push_ev(tp, EV_ABS, ABS_MT_POSITION_X, ux, ms, out, nf, cap);
        push_ev(tp, EV_ABS, ABS_MT_POSITION_Y, uy, ms, out, nf, cap);
    }
    for (int t = 1; t <= 5; t++) {
        push_ev(tp, EV_KEY, tools[t - 1], (t == n_fingers) ? 1 : 0, ms, out, nf, cap);
    }
    push_ev(tp, EV_SYN, SYN_REPORT, 0, ms, out, nf, cap);
}

static void emit_lift_slots(PsTouchpadDevice *tp, int from_slot, int to_slot,
                            int remaining_tool, long long ms,
                            PsInputFrame *out, int *nf, int cap) {
    static const uint16_t tools[5] = {
        BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP,
        BTN_TOOL_QUADTAP, BTN_TOOL_QUINTTAP
    };
    for (int i = from_slot; i <= to_slot; i++) {
        push_ev(tp, EV_ABS, ABS_MT_SLOT, i, ms, out, nf, cap);
        push_ev(tp, EV_ABS, ABS_MT_TRACKING_ID, -1, ms, out, nf, cap);
    }
    for (int t = 1; t <= 5; t++) {
        push_ev(tp, EV_KEY, tools[t - 1], (t == remaining_tool) ? 1 : 0, ms, out, nf, cap);
    }
    push_ev(tp, EV_SYN, SYN_REPORT, 0, ms, out, nf, cap);
}

static void test_elan_fast_vs_slow_precision(void) {
    PrecislideConfig cfg;
    ps_config_defaults(&cfg);
    ps_config_load(&cfg, NULL, 1); /* default rules include vol_4f_default */

    PsTouchpadDevice tp;
    init_vendor_pad(&tp, "ELAN06FA:00 04F3:327E Touchpad", 3679, 2261, 31, 31, 0, 0, 1);

    /* 1. Fast 42 mm upward flick over 96 ms (~437 mm/s) -> sweeps near 0..100% */
    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {0};
    PsInputFrame frames[64];
    int nf = 0;
    for (int k = 0; k <= 12; k++) {
        double y = 58.0 - (42.0 * (double)k / 12.0);
        double xs[4] = {35.0, 48.0, 61.0, 74.0};
        double ys[4] = {y, y - 1.0, y + 1.0, y + 2.0};
        emit_syn_fingers(&tp, 4, xs, ys, 100, 1000LL + k * 8, frames, &nf, 64);
    }
    emit_lift_slots(&tp, 0, 3, 0, 1104, frames, &nf, 64);

    double total_fast = 0.0;
    int started = 0, ended = 0;
    PsGestureOutput gout[16];
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START) started++;
            if (gout[g].kind == PS_GEV_SLIDER_DELTA) {
                total_fast += ps_curve_apply(&cfg.curve, gout[g].norm_d, gout[g].dt_sec, NULL);
            }
            if (gout[g].kind == PS_GEV_END) ended++;
        }
    }
    assert(started == 1 && ended == 1 && total_fast >= 85.0);

    /* 2. Slow 12 mm glide over 960 ms (~12.5 mm/s) -> stays gentle/micro (~10..20%) */
    init_vendor_pad(&tp, "ELAN06FA:00 04F3:327E Touchpad", 3679, 2261, 31, 31, 0, 0, 1);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    for (int k = 0; k <= 24; k++) {
        double y = 45.0 - (12.0 * (double)k / 24.0);
        double xs[4] = {35.0, 48.0, 61.0, 74.0};
        double ys[4] = {y, y, y, y};
        emit_syn_fingers(&tp, 4, xs, ys, 200, 3000LL + k * 40, frames, &nf, 64);
    }
    emit_lift_slots(&tp, 0, 3, 0, 4000, frames, &nf, 64);

    double total_slow = 0.0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_DELTA) {
                total_slow += ps_curve_apply(&cfg.curve, gout[g].norm_d, gout[g].dt_sec, NULL);
            }
        }
    }
    assert(total_slow > 5.0 && total_slow < 25.0);
}

static void test_synaptics_semimt_and_apple_bt_burst(void) {
    PrecislideConfig cfg;
    ps_config_defaults(&cfg);
    cfg.mode = PS_MODE_STANDALONE;
    cfg.allow_two_finger = 1;
    cfg.click_stabilize_ms = 50;

    /* 3. Synaptics semi-MT suppresses invalid 2F rotate & >2F pinch while handling 3F swipe */
    PsGestureRule *rr = &cfg.gestures[cfg.gesture_count++];
    rr->enabled = 1; rr->type = PS_GESTURE_ROTATE; rr->fingers = 2; rr->direction = PS_DIR_CW_CCW;
    rr->action = PS_ACTION_KEY; rr->keys[0] = KEY_R; rr->key_count = 1;
    snprintf(rr->id, sizeof(rr->id), "rotate_blocked_semimt");

    PsGestureRule *rp = &cfg.gestures[cfg.gesture_count++];
    rp->enabled = 1; rp->type = PS_GESTURE_PINCH; rp->fingers = 3; rp->direction = PS_DIR_IN_OUT;
    rp->action = PS_ACTION_SLIDER; rp->target_kind = PS_TARGET_ZOOM;
    snprintf(rp->id, sizeof(rp->id), "pinch3f_blocked_semimt");

    PsGestureRule *rs = &cfg.gestures[cfg.gesture_count++];
    rs->enabled = 1; rs->type = PS_GESTURE_SWIPE; rs->fingers = 3; rs->direction = PS_DIR_LEFT_RIGHT;
    rs->action = PS_ACTION_SLIDER; rs->target_kind = PS_TARGET_BRIGHT;
    snprintf(rs->id, sizeof(rs->id), "syn_3f_horiz");

    PsTouchpadDevice syn;
    init_vendor_pad(&syn, "SynPS/2 Synaptics TouchPad", 4200, 3100, 42, 42, 1, 0, 1);
    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {0};
    PsInputFrame frames[64];
    PsGestureOutput gout[16];
    int nf = 0;

    double rx0[2] = {30.0, 50.0}, ry0[2] = {35.0, 35.0};
    double rx1[2] = {40.0, 40.0}, ry1[2] = {25.0, 45.0};
    emit_syn_fingers(&syn, 2, rx0, ry0, 10, 1000, frames, &nf, 64);
    emit_syn_fingers(&syn, 2, rx1, ry1, 10, 1050, frames, &nf, 64);
    for (int i = 0; i < nf; i++) {
        assert(frames[i].valid_spread == 0);
        int ng = ps_gesture_feed_frame(&ge, &cfg, &syn, &frames[i], &ctx, gout, 16);
        assert(ng == 0); /* semi-mt must never fire 2F rotate */
    }
    nf = 0;
    emit_lift_slots(&syn, 0, 1, 0, 1070, frames, &nf, 64);
    for (int i = 0; i < nf; i++) ps_gesture_feed_frame(&ge, &cfg, &syn, &frames[i], &ctx, gout, 16);

    nf = 0;
    double px0[3] = {30.0, 40.0, 50.0}, py0[3] = {35.0, 35.0, 35.0};
    double px1[3] = {15.0, 40.0, 65.0}, py1[3] = {35.0, 35.0, 35.0};
    emit_syn_fingers(&syn, 3, px0, py0, 14, 1500, frames, &nf, 64);
    emit_syn_fingers(&syn, 3, px1, py1, 14, 1550, frames, &nf, 64);
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &syn, &frames[i], &ctx, gout, 16);
        assert(ng == 0); /* semi-mt must never fire >2F pinch */
    }
    nf = 0;
    emit_lift_slots(&syn, 0, 2, 0, 1570, frames, &nf, 64);
    for (int i = 0; i < nf; i++) ps_gesture_feed_frame(&ge, &cfg, &syn, &frames[i], &ctx, gout, 16);

    /* 4. Bluetooth burst gap + clickpad suppression + 3F horizontal swipe */
    nf = 0;
    double sx0[3] = {30.0, 42.0, 54.0}, sy0[3] = {30.0, 30.0, 30.0};
    double sx1[3] = {45.0, 57.0, 69.0}, sy1[3] = {30.0, 30.0, 30.0};
    emit_syn_fingers(&syn, 3, sx0, sy0, 20, 2000, frames, &nf, 64);
    push_ev(&syn, EV_KEY, BTN_LEFT, 1, 2010, frames, &nf, 64); /* click wobble suppressed cleanly */
    emit_syn_fingers(&syn, 3, sx1, sy1, 20, 2320, frames, &nf, 64); /* 320 ms gap -> clamped */
    int saw_swipe = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &syn, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START && strcmp(gout[g].rule->id, "syn_3f_horiz") == 0) {
                saw_swipe = 1;
            }
            if (gout[g].kind == PS_GEV_SLIDER_DELTA) {
                double vel = 0.0;
                double pct_delta = ps_curve_apply(&cfg.curve, gout[g].norm_d, gout[g].dt_sec, &vel);
                assert(isfinite(pct_delta) && pct_delta > 0.0);
                assert(vel >= (fabs(gout[g].norm_d) / cfg.curve.dt_max_sec) - 1e-6);
            }
        }
    }
    assert(saw_swipe == 1);
}

static void test_staggered_lift_syndrop_and_wob(void) {
    PrecislideConfig cfg;
    ps_config_defaults(&cfg);
    cfg.mode = PS_MODE_STANDALONE;
    cfg.tap_lift_grace_ms = 55;

    PsGestureRule *rt = &cfg.gestures[cfg.gesture_count++];
    rt->enabled = 1; rt->type = PS_GESTURE_TAP; rt->fingers = 4; rt->action = PS_ACTION_MPRIS;
    snprintf(rt->target_str, sizeof(rt->target_str), "PlayPause");
    snprintf(rt->id, sizeof(rt->id), "tap_4f");

    /* 5. Staggered 4 -> 3 -> 1 -> 0 finger lift fires 4F tap reliably */
    PsTouchpadDevice apple;
    init_vendor_pad(&apple, "Apple Inc. Magic Trackpad 2", 4800, 3400, 44, 44, 0, 1, 1);
    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {0};
    PsInputFrame frames[64];
    PsGestureOutput gout[16];
    int nf = 0;

    double xs[4] = {20.0, 32.0, 44.0, 56.0}, ys[4] = {30.0, 30.0, 30.0, 30.0};
    emit_syn_fingers(&apple, 4, xs, ys, 30, 5000, frames, &nf, 64);
    emit_lift_slots(&apple, 3, 3, 3, 5030, frames, &nf, 64);
    emit_lift_slots(&apple, 1, 2, 1, 5042, frames, &nf, 64);
    emit_lift_slots(&apple, 0, 0, 0, 5055, frames, &nf, 64);

    int tap_fired = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &apple, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_TRIGGER && strcmp(gout[g].rule->id, "tap_4f") == 0) {
                tap_fired = 1;
            }
        }
    }
    assert(tap_fired == 1);

    /* 6. SYN_DROPPED resets slots cleanly + emits PS_INPUT_EV_DROP_RESET */
    nf = 0;
    push_ev(&apple, EV_SYN, SYN_DROPPED, 0, 5200, frames, &nf, 64);
    assert(nf == 1 && frames[0].kind == PS_INPUT_EV_DROP_RESET);

    /* 7. 3F IPC touchdown sets anchor_pending & emits PS_INPUT_EV_TOOL_LIFT on release */
    nf = 0;
    emit_syn_fingers(&apple, 3, xs, ys, 50, 6000, frames, &nf, 64);
    assert(apple.anchor_valid == 1);
    emit_lift_slots(&apple, 0, 2, 0, 6050, frames, &nf, 64);
    int saw_tool_lift = 0;
    for (int i = 0; i < nf; i++) {
        if (frames[i].kind == PS_INPUT_EV_TOOL_LIFT) saw_tool_lift = 1;
    }
    assert(saw_tool_lift == 1);

    /* 8. Real POSIX FIFO verification of Wob Wayland overlay bar OSD */
    const char *fifo = "/tmp/precislide-wob-test.fifo";
    unlink(fifo);
    assert(mkfifo(fifo, 0600) == 0);
    int rd_fd = open(fifo, O_RDONLY | O_NONBLOCK);
    assert(rd_fd >= 0);
    setenv("WOBSOCK", fifo, 1);

    PsOsdBackend wob = ps_osd_wob;
    assert(wob.init(&wob, &cfg) == 0);
    wob.show_volume(&wob, 73, NULL, NULL);
    wob.show_brightness(&wob, 19, NULL, NULL);
    char buf[64] = {0};
    ssize_t n = read(rd_fd, buf, sizeof(buf) - 1);
    assert(n > 0);
    buf[n] = '\0';
    assert(strstr(buf, "73\n") != NULL && strstr(buf, "19\n") != NULL);
    wob.destroy(&wob);
    unsetenv("WOBSOCK");
    close(rd_fd);
    unlink(fifo);
}

int main(void) {
    test_elan_fast_vs_slow_precision();
    test_synaptics_semimt_and_apple_bt_burst();
    test_staggered_lift_syndrop_and_wob();
    printf("test_replay: all assertions passed\n");
    return 0;
}
