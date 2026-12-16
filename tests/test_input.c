#include "precislide/gesture.h"
#include "precislide/input.h"
#include "precislide/ipc.h"
#include "precislide/actions.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void feed_ev(PsTouchpadDevice *tp, uint16_t type, uint16_t code, int32_t val,
                    long long ms, PsInputFrame *out, int *n_out) {
    struct input_event ev = {.type = type, .code = code, .value = val};
    *n_out += ps_input_process_event(tp, 0, &ev, ms, out + *n_out, 16 - *n_out);
}

static void init_pad(PsTouchpadDevice *tp, int semi_mt, int buttonpad) {
    memset(tp, 0, sizeof(*tp));
    snprintf(tp->name, sizeof(tp->name), "TestTouchpad");
    tp->min_x = 0; tp->max_x = 3679; tp->res_x = 31;
    tp->min_y = 0; tp->max_y = 2261; tp->res_y = 31;
    tp->is_semi_mt = semi_mt;
    tp->is_buttonpad = buttonpad;
}

static void set_4f(PsTouchpadDevice *tp, double cx_mm, double cy_mm, double spread_mm,
                   long long ms, PsInputFrame *frames, int *nf) {
    int cx = (int)llround(cx_mm * 31.0);
    int cy = (int)llround(cy_mm * 31.0);
    int d = (int)llround(spread_mm * 31.0);
    int dx[4] = {-d, d, -d, d}, dy[4] = {-d, -d, d, d};
    for (int i = 0; i < 4; i++) {
        feed_ev(tp, EV_ABS, ABS_MT_SLOT, i, ms, frames, nf);
        feed_ev(tp, EV_ABS, ABS_MT_TRACKING_ID, 10 + i, ms, frames, nf);
        feed_ev(tp, EV_ABS, ABS_MT_POSITION_X, cx + dx[i], ms, frames, nf);
        feed_ev(tp, EV_ABS, ABS_MT_POSITION_Y, cy + dy[i], ms, frames, nf);
    }
    feed_ev(tp, EV_KEY, BTN_TOOL_QUADTAP, 1, ms, frames, nf);
    feed_ev(tp, EV_SYN, SYN_REPORT, 0, ms, frames, nf);
}

static void lift_all(PsTouchpadDevice *tp, long long ms, PsInputFrame *frames, int *nf) {
    for (int i = 0; i < 4; i++) {
        feed_ev(tp, EV_ABS, ABS_MT_SLOT, i, ms, frames, nf);
        feed_ev(tp, EV_ABS, ABS_MT_TRACKING_ID, -1, ms, frames, nf);
    }
    feed_ev(tp, EV_KEY, BTN_TOOL_QUADTAP, 0, ms, frames, nf);
    feed_ev(tp, EV_SYN, SYN_REPORT, 0, ms, frames, nf);
}

int main(void) {
    PrecislideConfig cfg;
    ps_config_load(&cfg, NULL, 1);
    cfg.allow_two_finger = 1;
    cfg.allow_cursor_passthrough = 1;

    /* Add test rules: 3F alt-tab hold, 3F tap, 3F pinch, 3F click, 2F rotate, 1F edge bright, app override */
    PsGestureRule *r;
    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_SWIPE; r->fingers = 3;
    r->direction = PS_DIR_LEFT_RIGHT; r->action = PS_ACTION_KEY_HOLD; r->step_mm = 10.0; r->repeat = 1;
    snprintf(r->id, sizeof(r->id), "alttab_3f");
    r->hold_keys[0] = KEY_LEFTALT; r->hold_key_count = 1;
    r->step_pos_keys[0] = KEY_TAB; r->step_pos_count = 1;

    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_PINCH; r->fingers = 3;
    r->direction = PS_DIR_IN_OUT; r->action = PS_ACTION_EXEC; snprintf(r->id, sizeof(r->id), "pinch_3f");

    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_CLICK; r->fingers = 3;
    r->action = PS_ACTION_KEY; snprintf(r->id, sizeof(r->id), "click_3f");

    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_TAP; r->fingers = 3;
    r->action = PS_ACTION_MPRIS; snprintf(r->id, sizeof(r->id), "tap_3f");

    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_ROTATE; r->fingers = 2;
    r->direction = PS_DIR_CW_CCW; r->action = PS_ACTION_REL_SCROLL; snprintf(r->id, sizeof(r->id), "rot_2f");

    r = &cfg.gestures[cfg.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_SWIPE; r->fingers = 1;
    r->zone = PS_ZONE_RIGHT_EDGE; r->direction = PS_DIR_UP_DOWN; r->action = PS_ACTION_SLIDER;
    r->target_kind = PS_TARGET_BRIGHT; snprintf(r->id, sizeof(r->id), "edge_1f");

    /* Trace 1: SYN_REPORT anchor latching when BTN_TOOL_QUADTAP precedes slot 3 */
    PsTouchpadDevice tp;
    init_pad(&tp, 0, 1);
    PsInputFrame frames[16];
    int nf = 0;
    for (int i = 0; i < 3; i++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, i, 100, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, i + 1, 100, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 900, 100, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 900, 100, frames, &nf);
    }
    feed_ev(&tp, EV_KEY, BTN_TOOL_QUADTAP, 1, 100, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 3, 100, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 4, 100, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1300, 100, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1300, 100, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 100, frames, &nf);
    assert(nf == 1 && tp.anchor_valid == 1);
    assert(fabs(tp.anchor_x - 1000.0 / 31.0) < 0.05);

    /* Trace 2: Staggered 4F vol swipe + staggered 4->3->0 lift emits PS_GEV_SLIDER_START/DELTA/END & no 3F tap */
    init_pad(&tp, 0, 1);
    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {0};
    PsGestureOutput gout[16];
    int saw_start = 0, saw_delta = 0, saw_end = 0, saw_3f_leak = 0;

    nf = 0;
    set_4f(&tp, 60.0, 55.0, 10.0, 1000, frames, &nf);
    set_4f(&tp, 60.0, 54.0, 10.0, 1035, frames, &nf); /* exits settle */
    set_4f(&tp, 60.0, 44.0, 10.0, 1050, frames, &nf); /* crosses swipe threshold UP */
    set_4f(&tp, 60.0, 30.0, 10.0, 1065, frames, &nf);
    /* Staggered drop to 3F then 0F */
    feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 3, 1080, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, -1, 1080, frames, &nf);
    feed_ev(&tp, EV_KEY, BTN_TOOL_QUADTAP, 0, 1080, frames, &nf);
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, 1080, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 1080, frames, &nf);
    lift_all(&tp, 1095, frames, &nf);
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 0, 1095, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 1095, frames, &nf);

    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START) saw_start = 1;
            if (gout[g].kind == PS_GEV_SLIDER_DELTA) saw_delta = 1;
            if (gout[g].kind == PS_GEV_END) saw_end = 1;
            if (gout[g].kind == PS_GEV_TRIGGER && gout[g].rule && strcmp(gout[g].rule->id, "tap_3f") == 0) {
                saw_3f_leak = 1;
            }
        }
    }
    assert(saw_start && saw_delta && saw_end && !saw_3f_leak);

    /* Trace 3: Semi-MT skips >2F pinch cleanly */
    init_pad(&tp, 1, 0);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    for (int s = 0; s < 2; s++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, 2000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, s + 1, 2000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, s == 0 ? 900 : 1200, 2000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1000, 2000, frames, &nf);
    }
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, 2000, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 2000, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 2035, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 0, 2050, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 500, 2050, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 1, 2050, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1600, 2050, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 2050, frames, &nf);
    int pinch_fired_semi_mt = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_TRIGGER && gout[g].rule && strcmp(gout[g].rule->id, "pinch_3f") == 0) {
                pinch_fired_semi_mt = 1;
            }
        }
    }
    assert(!pinch_fired_semi_mt);

    /* Trace 4: SYN_DROPPED mid key_hold immediately emits PS_GEV_END */
    init_pad(&tp, 0, 1);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    for (int step = 0; step < 3; step++) {
        long long ts = 3000 + step * 40;
        for (int s = 0; s < 3; s++) {
            feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, s + 20, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1000 + step * 400 + s * 100, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1000, ts, frames, &nf);
        }
        feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, ts, frames, &nf);
        feed_ev(&tp, EV_SYN, SYN_REPORT, 0, ts, frames, &nf);
    }
    feed_ev(&tp, EV_SYN, SYN_DROPPED, 0, 3120, frames, &nf);
    int hold_started = 0, hold_ended_on_drop = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_HOLD_START) hold_started = 1;
            if (gout[g].kind == PS_GEV_END) hold_ended_on_drop = 1;
        }
    }
    assert(hold_started && hold_ended_on_drop);

    /* Trace 5: Zero-delay single tap fires immediately on lift */
    init_pad(&tp, 0, 1);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    for (int s = 0; s < 3; s++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, 4000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, s + 30, 4000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1500 + s * 100, 4000, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1000, 4000, frames, &nf);
    }
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, 4000, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 4000, frames, &nf);
    for (int s = 0; s < 3; s++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, 4080, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, -1, 4080, frames, &nf);
    }
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 0, 4080, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 4080, frames, &nf);
    int immediate_tap = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_TRIGGER && gout[g].rule && strcmp(gout[g].rule->id, "tap_3f") == 0) {
                immediate_tap = 1;
            }
        }
    }
    assert(immediate_tap);

    /* Trace 6: 2F Rotation across +/- pi discontinuity */
    init_pad(&tp, 0, 0);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    double angles[4] = {2.95, 3.05, -3.10, -2.85}; /* crosses +pi -> -pi CCW/CW */
    for (int k = 0; k < 4; k++) {
        long long ts = 5000 + k * 40;
        int x1 = 1800 + (int)llround(900.0 * cos(angles[k]));
        int y1 = 1100 + (int)llround(900.0 * sin(angles[k]));
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 0, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 40, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1800, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1100, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 1, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 41, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, x1, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, y1, ts, frames, &nf);
        feed_ev(&tp, EV_KEY, BTN_TOOL_DOUBLETAP, 1, ts, frames, &nf);
        feed_ev(&tp, EV_SYN, SYN_REPORT, 0, ts, frames, &nf);
    }
    int rot_started = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START && gout[g].rule && strcmp(gout[g].rule->id, "rot_2f") == 0) {
                rot_started = 1;
            }
        }
    }
    assert(rot_started);

    /* Trace 7: 1F Right Edge Zone + Priority/Explain verification */
    assert(ps_gesture_classify_zone(114.0, 35.0, 118.0, 73.0, 10.0, 16.0) == PS_ZONE_RIGHT_EDGE);
    assert(ps_gesture_classify_zone(5.0, 5.0, 118.0, 73.0, 10.0, 16.0) == PS_ZONE_TOP_LEFT_CORNER);

    /* Trace 8: Single-instance flock() collision rejection + IPC parser */
    const char *lpath = "/tmp/precislide-test.lock";
    int lfd1 = ps_ipc_acquire_lock(lpath);
    assert(lfd1 >= 0);
    int lfd2 = ps_ipc_acquire_lock(lpath);
    assert(lfd2 < 0); /* Second instance MUST be rejected! */
    ps_ipc_release_lock(lfd1, lpath);

    PsIpcCommand cmd;
    assert(ps_ipc_parse_message("start bright dir=-1", &cmd) == 0 && cmd.target == PS_TARGET_BRIGHT && cmd.dir_override == -1);
    assert(ps_ipc_parse_message("explain", &cmd) == 0 && cmd.type == PS_IPC_EXPLAIN);
    assert(ps_ipc_parse_message("profile gaming", &cmd) == 0 && strcmp(cmd.arg, "gaming") == 0);

    /* Trace 9: Staggered 4F tap lift (4 -> 3 -> 0 within 40ms <= tap_lift_grace_ms) still fires 4F tap! */
    init_pad(&tp, 0, 1);
    ps_gesture_init(&ge, &cfg);
    nf = 0;
    set_4f(&tp, 60.0, 35.0, 10.0, 6000, frames, &nf);
    set_4f(&tp, 60.0, 35.0, 10.0, 6035, frames, &nf); /* exit settle cleanly */
    feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 3, 6050, frames, &nf);
    feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, -1, 6050, frames, &nf);
    feed_ev(&tp, EV_KEY, BTN_TOOL_QUADTAP, 0, 6050, frames, &nf);
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, 6050, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 6050, frames, &nf);
    for (int i = 0; i < 3; i++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, i, 6070, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, -1, 6070, frames, &nf);
    }
    feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 0, 6070, frames, &nf);
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 6070, frames, &nf);
    int staggered_4f_tap = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_TRIGGER && gout[g].rule &&
                gout[g].rule->type == PS_GESTURE_TAP && gout[g].rule->fingers == 4) {
                staggered_4f_tap = 1;
            }
        }
    }
    assert(staggered_4f_tap);

    /* Trace 10: Continuous Pinch -> PS_TARGET_ZOOM + Continuous Hold+Slide */
    PrecislideConfig cfg2;
    ps_config_defaults(&cfg2);
    cfg2.allow_two_finger = 1;
    cfg2.allow_edge_gestures = 1;
    cfg2.hold_ms = 200;
    r = &cfg2.gestures[cfg2.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_PINCH; r->fingers = 2;
    r->direction = PS_DIR_IN_OUT; r->action = PS_ACTION_SLIDER; r->target_kind = PS_TARGET_ZOOM;
    snprintf(r->id, sizeof(r->id), "pinch_zoom_2f");

    r = &cfg2.gestures[cfg2.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_HOLD; r->fingers = 3;
    r->action = PS_ACTION_SLIDER; r->target_kind = PS_TARGET_VOL; r->direction = PS_DIR_UP_DOWN;
    snprintf(r->id, sizeof(r->id), "hold_slide_3f");

    r = &cfg2.gestures[cfg2.gesture_count++];
    memset(r, 0, sizeof(*r)); r->enabled = 1; r->type = PS_GESTURE_SWIPE; r->fingers = 1;
    r->zone = PS_ZONE_RIGHT_EDGE; r->direction = PS_DIR_UP_DOWN;
    r->action = PS_ACTION_SLIDER; r->target_kind = PS_TARGET_BRIGHT;
    snprintf(r->id, sizeof(r->id), "edge1f_only");

    /* Verify continuous 2F pinch starts & streams delta */
    init_pad(&tp, 0, 0);
    ps_gesture_init(&ge, &cfg2);
    nf = 0;
    double spreads[4] = {15.0, 15.0, 21.0, 28.0};
    for (int k = 0; k < 4; k++) {
        long long ts = 7000 + k * 40;
        int d = (int)llround(spreads[k] * 31.0);
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 0, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 60, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1800 - d, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1100, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 1, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 61, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1800 + d, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1100, ts, frames, &nf);
        feed_ev(&tp, EV_KEY, BTN_TOOL_DOUBLETAP, 1, ts, frames, &nf);
        feed_ev(&tp, EV_SYN, SYN_REPORT, 0, ts, frames, &nf);
    }
    int pinch_start = 0, pinch_delta = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg2, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START && strcmp(gout[g].rule->id, "pinch_zoom_2f") == 0) pinch_start = 1;
            if (gout[g].kind == PS_GEV_SLIDER_DELTA && strcmp(gout[g].rule->id, "pinch_zoom_2f") == 0 && gout[g].norm_d > 0.0) pinch_delta = 1;
        }
    }
    assert(pinch_start && pinch_delta);

    /* Verify Hold+Slide activates via tick() and slides continuously */
    init_pad(&tp, 0, 0);
    ps_gesture_init(&ge, &cfg2);
    nf = 0;
    for (int k = 0; k < 2; k++) {
        long long ts = 8000 + k * 40;
        for (int s = 0; s < 3; s++) {
            feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 70 + s, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1600 + s * 200, ts, frames, &nf);
            feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1200, ts, frames, &nf);
        }
        feed_ev(&tp, EV_KEY, BTN_TOOL_TRIPLETAP, 1, ts, frames, &nf);
        feed_ev(&tp, EV_SYN, SYN_REPORT, 0, ts, frames, &nf);
    }
    for (int i = 0; i < nf; i++) ps_gesture_feed_frame(&ge, &cfg2, &tp, &frames[i], &ctx, gout, 16);
    int ng_hold = ps_gesture_tick(&ge, &cfg2, &tp, &ctx, 8260, gout, 16);
    assert(ng_hold == 1 && gout[0].kind == PS_GEV_SLIDER_START && strcmp(gout[0].rule->id, "hold_slide_3f") == 0);
    nf = 0;
    for (int s = 0; s < 3; s++) {
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, s, 8290, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 900, 8290, frames, &nf); /* move up cleanly */
    }
    feed_ev(&tp, EV_SYN, SYN_REPORT, 0, 8290, frames, &nf);
    int hold_delta = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg2, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_DELTA && gout[g].norm_d > 0.0) hold_delta = 1;
        }
    }
    assert(hold_delta);

    /* Verify independent 1F right-edge works with allow_cursor_passthrough = 0 */
    init_pad(&tp, 0, 0);
    ps_gesture_init(&ge, &cfg2);
    nf = 0;
    double ys[4] = {50.0, 50.0, 40.0, 28.0};
    for (int k = 0; k < 4; k++) {
        long long ts = 9000 + k * 40;
        feed_ev(&tp, EV_ABS, ABS_MT_SLOT, 0, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 80, ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_X, (int)llround(115.0 * 31.0), ts, frames, &nf);
        feed_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, (int)llround(ys[k] * 31.0), ts, frames, &nf);
        feed_ev(&tp, EV_KEY, BTN_TOOL_FINGER, 1, ts, frames, &nf);
        feed_ev(&tp, EV_SYN, SYN_REPORT, 0, ts, frames, &nf);
    }
    int edge1f_ok = 0;
    for (int i = 0; i < nf; i++) {
        int ng = ps_gesture_feed_frame(&ge, &cfg2, &tp, &frames[i], &ctx, gout, 16);
        for (int g = 0; g < ng; g++) {
            if (gout[g].kind == PS_GEV_SLIDER_START && strcmp(gout[g].rule->id, "edge1f_only") == 0) edge1f_ok = 1;
        }
    }
    assert(edge1f_ok);

    printf("test_input: all assertions passed\n");
    return 0;
}
