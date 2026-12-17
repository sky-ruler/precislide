#define _POSIX_C_SOURCE 200809L
#include "precislide/gesture.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void rotate_vec(double dx, double dy, double rad, double *rx, double *ry) {
    if (fabs(rad) < 1e-6) {
        *rx = dx;
        *ry = dy;
        return;
    }
    double c = cos(rad);
    double s = sin(rad);
    *rx = dx * c - dy * s;
    *ry = dx * s + dy * c;
}

static double unwrap_angle_deg(double a_now, double a_prev) {
    double d = a_now - a_prev;
    while (d > M_PI) d -= 2.0 * M_PI;
    while (d <= -M_PI) d += 2.0 * M_PI;
    return d * (180.0 / M_PI);
}

static int rule_index(const PrecislideConfig *cfg, const PsGestureRule *r) {
    if (!cfg || !r) return -1;
    ptrdiff_t idx = r - cfg->gestures;
    return (idx >= 0 && idx < cfg->gesture_count) ? (int)idx : -1;
}

static int is_continuous_action(PsActionType act) {
    return (act == PS_ACTION_SLIDER || act == PS_ACTION_KEY_HOLD || act == PS_ACTION_REL_SCROLL);
}

static int should_invert_slider(const PrecislideConfig *cfg, const PsGestureRule *r) {
    int inv = r->invert ? 1 : 0;
    if (cfg && r->target_kind == PS_TARGET_VOL && cfg->invert_vol) inv = !inv;
    if (cfg && r->target_kind == PS_TARGET_BRIGHT && cfg->invert_bright) inv = !inv;
    return inv;
}

static int has_multitap_rule(const PrecislideConfig *cfg, const PsTouchpadDevice *tp,
                               const PsRuntimeContext *ctx, int fingers, PsPadZone zone,
                               long long now_ms) {
    if (ps_gesture_match_rule(cfg, tp, ctx, PS_GESTURE_DOUBLE_TAP,
                              fingers, PS_DIR_ANY, zone, now_ms, NULL, NULL, 0)) {
        return 1;
    }
    if (ps_gesture_match_rule(cfg, tp, ctx, PS_GESTURE_TRIPLE_TAP,
                              fingers, PS_DIR_ANY, zone, now_ms, NULL, NULL, 0)) {
        return 1;
    }
    return 0;
}

static int has_tap_hold_rule(const PrecislideConfig *cfg, const PsTouchpadDevice *tp,
                              const PsRuntimeContext *ctx, int fingers, PsPadZone zone,
                              long long now_ms) {
    return ps_gesture_match_rule(cfg, tp, ctx, PS_GESTURE_TAP_HOLD,
                                 fingers, PS_DIR_ANY, zone, now_ms, NULL, NULL, 0) != NULL;
}

static int has_1f_edge_rule(const PrecislideConfig *cfg, PsPadZone z0) {
    if (!cfg || !cfg->allow_edge_gestures || z0 == PS_ZONE_CENTER || z0 == PS_ZONE_FULL) return 0;
    for (int i = 0; i < cfg->gesture_count; i++) {
        const PsGestureRule *r = &cfg->gestures[i];
        if (!r->enabled || r->fingers != 1) continue;
        if (r->zone == z0) return 1;
    }
    return 0;
}

static void emit_out(PsGestureOutput *out, int *cnt, int cap, PsGestureOutput ev) {
    if (out && *cnt < cap) out[(*cnt)++] = ev;
}

static void compute_slider_delta(PsGestureEngine *ge, const PrecislideConfig *cfg,
                                 const PsTouchpadDevice *tp, const PsInputFrame *frame,
                                 const PsGestureRule *r, PsGestureOutput *out,
                                 int *n_out, int out_cap);

static void start_continuous_rule(PsGestureEngine *ge, const PrecislideConfig *cfg,
                                  const PsTouchpadDevice *tp, const PsInputFrame *frame,
                                  const PsGestureRule *r, long long now_ms,
                                  PsGestureOutput *out, int *n_out, int out_cap) {
    ge->state = PS_GSTATE_ACTIVE_CONTINUOUS;
    ge->active_rule = r;
    ge->last_tick_ms = now_ms;
    ge->prev_x_mm = ge->anchor_x_mm;
    ge->prev_y_mm = ge->anchor_y_mm;
    if (frame) {
        ge->prev_spread_mm = frame->spread_mm;
    } else {
        ge->prev_spread_mm = ge->anchor_spread_mm;
    }
    ps_filter_reset(&ge->filter, ge->anchor_x_mm, ge->anchor_y_mm, now_ms);
    if (r->action == PS_ACTION_SLIDER || r->action == PS_ACTION_REL_SCROLL) {
        emit_out(out, n_out, out_cap, (PsGestureOutput){
            .kind = PS_GEV_SLIDER_START,
            .rule = r,
            .dev_index = frame ? frame->dev_index : ge->active_dev
        });
        if (r->action == PS_ACTION_SLIDER && frame &&
            r->type != PS_GESTURE_PINCH && r->type != PS_GESTURE_ROTATE) {
            compute_slider_delta(ge, cfg, tp, frame, r, out, n_out, out_cap);
        }
    } else if (r->action == PS_ACTION_KEY_HOLD) {
        emit_out(out, n_out, out_cap, (PsGestureOutput){
            .kind = PS_GEV_HOLD_START,
            .rule = r,
            .dev_index = frame ? frame->dev_index : ge->active_dev
        });
    }
}

void ps_gesture_init(PsGestureEngine *ge, const PrecislideConfig *cfg) {
    if (!ge) return;
    memset(ge, 0, sizeof(*ge));
    ge->active_dev = -1;
    if (cfg) {
        ps_filter_init(&ge->filter, cfg->filter_mode, cfg->min_cutoff_hz, cfg->beta);
    } else {
        ps_filter_init(&ge->filter, PS_FILTER_NONE, 12.0, 0.15);
    }
}

void ps_gesture_reset(PsGestureEngine *ge, const PrecislideConfig *cfg) {
    if (!ge) return;
    ge->state = PS_GSTATE_IDLE;
    ge->active_dev = -1;
    ge->locked_fingers = 0;
    ge->click_fired = 0;
    ge->anchor_valid = 0;
    ge->finger_drop_ms = 0;
    ge->hold_active = 0;
    ge->pending_tap_hold = 0;
    ge->active_rule = NULL;
    ge->ipc_override_active = 0;
    ge->accum_rot_deg = 0.0;
    ge->accum_step_mm = 0.0;
    if (cfg) {
        ps_filter_init(&ge->filter, cfg->filter_mode, cfg->min_cutoff_hz, cfg->beta);
    }
}

static void finalize_active(PsGestureEngine *ge, const PrecislideConfig *cfg,
                            PsGestureOutput *out, int *n_out, int out_cap, int dev_index) {
    if (ge->state == PS_GSTATE_ACTIVE_CONTINUOUS || ge->state == PS_GSTATE_ACTIVE_DISCRETE) {
        emit_out(out, n_out, out_cap, (PsGestureOutput){
            .kind = PS_GEV_END,
            .rule = ge->active_rule,
            .dev_index = dev_index
        });
    }
    ge->active_rule = NULL;
    ge->state = (cfg && cfg->rearm_after_zero) ? PS_GSTATE_LOCKOUT : PS_GSTATE_IDLE;
    if (ge->state == PS_GSTATE_IDLE) ge->active_dev = -1;
}

static void begin_evaluation(PsGestureEngine *ge, const PrecislideConfig *cfg,
                             const PsTouchpadDevice *tp, const PsInputFrame *frame,
                             int keep_anchor) {
    ge->state = PS_GSTATE_EVALUATE;
    if (!keep_anchor) {
        ge->locked_fingers = frame->finger_count;
        ge->anchor_x_mm = frame->cx_mm;
        ge->anchor_y_mm = frame->cy_mm;
        ge->anchor_spread_mm = frame->spread_mm;
        ge->prev_spread_mm = frame->spread_mm;
        ge->anchor_angle_rad = frame->angle_rad;
        ge->prev_x_mm = frame->cx_mm;
        ge->prev_y_mm = frame->cy_mm;
        ge->prev_angle_rad = frame->angle_rad;
    }
    ge->accum_rot_deg = 0.0;
    ge->accum_step_mm = 0.0;
    ge->finger_drop_ms = 0;
    ge->hold_active = 0;
    ge->anchor_valid = 1;
    ge->start_zone = ps_gesture_classify_zone(ge->anchor_x_mm, ge->anchor_y_mm,
                                              frame->pad_w_mm, frame->pad_h_mm,
                                              cfg->edge_width_mm, cfg->corner_size_mm);
    ps_filter_reset(&ge->filter, ge->anchor_x_mm, ge->anchor_y_mm,
                    keep_anchor ? ge->start_ms : frame->timestamp_ms);
    (void)tp;
}

static void compute_slider_delta(PsGestureEngine *ge, const PrecislideConfig *cfg,
                                 const PsTouchpadDevice *tp, const PsInputFrame *frame,
                                 const PsGestureRule *r, PsGestureOutput *out,
                                 int *n_out, int out_cap) {
    double fx = 0.0, fy = 0.0, dt = 0.008;
    ps_filter_step(&ge->filter, frame->cx_mm, frame->cy_mm, frame->timestamp_ms, &fx, &fy, &dt);

    double dx = 0.0, dy = 0.0;
    rotate_vec(fx - ge->prev_x_mm, fy - ge->prev_y_mm, tp->angle_offset_rad, &dx, &dy);
    ge->prev_x_mm = fx;
    ge->prev_y_mm = fy;
    ge->last_tick_ms = frame->timestamp_ms;

    if (tp->is_buttonpad && (frame->timestamp_ms - tp->last_btn_ms) < cfg->click_stabilize_ms) {
        return;
    }

    int is_vertical = (r->direction == PS_DIR_UP_DOWN || r->direction == PS_DIR_UP ||
                       r->direction == PS_DIR_DOWN || r->target_kind == PS_TARGET_VOL ||
                       r->target_kind == PS_TARGET_MIC || r->target_kind == PS_TARGET_APP_VOL ||
                       r->target_kind == PS_TARGET_KBD_BRIGHT || r->target_kind == PS_TARGET_SCROLL_V);
    double d_mm = is_vertical ? -dy : dx;
    if (should_invert_slider(cfg, r)) d_mm = -d_mm;

    const PsCurveConfig *curve = r->has_curve_override ? &r->curve : &cfg->curve;
    double pad_axis_mm = is_vertical ? frame->pad_h_mm : frame->pad_w_mm;
    double norm_d = ps_curve_normalize_mm(curve, d_mm, pad_axis_mm);
    if (fabs(norm_d) <= cfg->min_step_norm) return;

    emit_out(out, n_out, out_cap, (PsGestureOutput){
        .kind = PS_GEV_SLIDER_DELTA,
        .rule = r,
        .norm_d = norm_d,
        .dt_sec = dt,
        .dev_index = frame->dev_index
    });
}

int ps_gesture_feed_frame(PsGestureEngine *ge, const PrecislideConfig *cfg,
                          const PsTouchpadDevice *tp, const PsInputFrame *frame,
                          const PsRuntimeContext *ctx,
                          PsGestureOutput *out, int out_cap) {
    if (!ge || !cfg || !tp || !frame) return 0;
    int n_out = 0;

    if (ctx && ctx->session_locked && cfg->ignore_when_locked) {
        finalize_active(ge, cfg, out, &n_out, out_cap, frame->dev_index);
        ge->state = PS_GSTATE_IDLE;
        ge->active_dev = -1;
        return n_out;
    }

    if (frame->kind == PS_INPUT_EV_DROP_RESET) {
        finalize_active(ge, cfg, out, &n_out, out_cap, frame->dev_index);
        ge->state = PS_GSTATE_IDLE;
        ge->active_dev = -1;
        return n_out;
    }

    if (frame->kind == PS_INPUT_EV_TOOL_LIFT) {
        if (ge->active_dev == frame->dev_index &&
            (ge->state == PS_GSTATE_ACTIVE_CONTINUOUS || ge->state == PS_GSTATE_ACTIVE_DISCRETE)) {
            finalize_active(ge, cfg, out, &n_out, out_cap, frame->dev_index);
        }
        return n_out;
    }

    if (frame->kind == PS_INPUT_EV_CLICK) {
        if (ge->active_dev >= 0 && ge->active_dev != frame->dev_index) return 0;
        const PsGestureRule *cr = ps_gesture_match_rule(
            cfg, tp, ctx, PS_GESTURE_CLICK, frame->finger_count, PS_DIR_ANY,
            ge->anchor_valid ? ge->start_zone : PS_ZONE_FULL,
            frame->timestamp_ms, ge->last_fired_ms, ge->last_explain, sizeof(ge->last_explain));
        if (cr) {
            int idx = rule_index(cfg, cr);
            if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;
            ge->click_fired = 1;
            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                .kind = PS_GEV_TRIGGER,
                .rule = cr,
                .dev_index = frame->dev_index
            });
            ge->state = PS_GSTATE_LOCKOUT;
        }
        return n_out;
    }

    if (frame->kind != PS_INPUT_EV_FRAME) return 0;
    if (ge->ipc_override_active) return 0;

    /* Single active touchpad mutex */
    if (ge->active_dev >= 0 && ge->active_dev != frame->dev_index) {
        return 0;
    }

    int fingers_now = frame->finger_count;
    int slots_now = frame->active_slots;

    /* Fingers lifted completely */
    if (slots_now == 0 && fingers_now == 0) {
        if (ge->state == PS_GSTATE_EVALUATE || ge->state == PS_GSTATE_SETTLE) {
            long long dur = frame->timestamp_ms - ge->start_ms;
            double dx = 0.0, dy = 0.0;
            rotate_vec(ge->prev_x_mm - ge->anchor_x_mm, ge->prev_y_mm - ge->anchor_y_mm,
                       tp->angle_offset_rad, &dx, &dy);
            double travel = hypot(dx, dy);

            if (!ge->click_fired && ge->locked_fingers > 0 &&
                dur <= cfg->tap_max_ms && travel <= cfg->tap_max_travel_mm) {
                int f = ge->locked_fingers;
                PsPadZone z = ge->start_zone;
                int wait_multi = has_multitap_rule(cfg, tp, ctx, f, z, frame->timestamp_ms);
                int wait_th = has_tap_hold_rule(cfg, tp, ctx, f, z, frame->timestamp_ms);
                if (wait_multi || wait_th) {
                    if (ge->waiting_multitap &&
                        ge->pending_tap_fingers == f && ge->pending_tap_zone == z &&
                        ge->pending_tap_mods == (ctx ? ctx->mod_mask : 0) &&
                        (frame->timestamp_ms - ge->pending_tap_ms) <= cfg->double_tap_window_ms) {
                        ge->pending_tap_count++;
                    } else {
                        ge->pending_tap_count = 1;
                    }
                    ge->pending_tap_fingers = f;
                    ge->pending_tap_zone = z;
                    ge->pending_tap_mods = ctx ? ctx->mod_mask : 0;
                    ge->pending_tap_ms = frame->timestamp_ms;
                    ge->waiting_multitap = 1;
                    ge->pending_tap_hold = wait_th;
                } else {
                    const PsGestureRule *tr = ps_gesture_match_rule(
                        cfg, tp, ctx, PS_GESTURE_TAP, f, PS_DIR_ANY, z,
                        frame->timestamp_ms, ge->last_fired_ms,
                        ge->last_explain, sizeof(ge->last_explain));
                    if (tr) {
                        int idx = rule_index(cfg, tr);
                        if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;
                        emit_out(out, &n_out, out_cap, (PsGestureOutput){
                            .kind = PS_GEV_TRIGGER,
                            .rule = tr,
                            .dev_index = frame->dev_index
                        });
                    }
                }
            }
        } else if (ge->state == PS_GSTATE_ACTIVE_CONTINUOUS || ge->state == PS_GSTATE_ACTIVE_DISCRETE) {
            finalize_active(ge, cfg, out, &n_out, out_cap, frame->dev_index);
        }
        ge->state = PS_GSTATE_IDLE;
        ge->active_dev = -1;
        ge->locked_fingers = 0;
        ge->click_fired = 0;
        ge->anchor_valid = 0;
        ge->finger_drop_ms = 0;
        ge->hold_active = 0;
        return n_out;
    }

    if (ge->state == PS_GSTATE_LOCKOUT) {
        return 0;
    }

    if (ge->state == PS_GSTATE_IDLE) {
        /* DWT keyboard guard (disabled while modifiers are explicitly held for chorded gestures) */
        if (ctx && cfg->typing_guard_ms > 0 && ctx->mod_mask == 0 && ctx->last_typing_ms > 0 &&
            (frame->timestamp_ms - ctx->last_typing_ms) < cfg->typing_guard_ms) {
            ge->state = PS_GSTATE_LOCKOUT;
            ge->active_dev = frame->dev_index;
            return 0;
        }
        const PsDeviceRule *dr = ps_config_find_device_rule(cfg, tp->name, tp->path);
        if (dr) {
            if (dr->deadzone_left_mm > 0.0 && frame->cx_mm < dr->deadzone_left_mm) return 0;
            if (dr->deadzone_right_mm > 0.0 && frame->cx_mm > frame->pad_w_mm - dr->deadzone_right_mm) return 0;
        }
        /* Edge guard when not starting inside an allowed edge zone rule */
        PsPadZone z0 = ps_gesture_classify_zone(frame->cx_mm, frame->cy_mm,
                                                frame->pad_w_mm, frame->pad_h_mm,
                                                cfg->edge_width_mm, cfg->corner_size_mm);
        if (fingers_now == 1 && !cfg->allow_cursor_passthrough && !has_1f_edge_rule(cfg, z0)) {
            return 0;
        }
        if (cfg->edge_guard_mm > 0.0 &&
            (frame->cx_mm < cfg->edge_guard_mm || frame->cx_mm > frame->pad_w_mm - cfg->edge_guard_mm ||
             frame->cy_mm < cfg->edge_guard_mm || frame->cy_mm > frame->pad_h_mm - cfg->edge_guard_mm)) {
            if (!cfg->allow_cursor_passthrough && fingers_now == 1 && !has_1f_edge_rule(cfg, z0)) {
                return 0;
            }
        }
        ge->active_dev = frame->dev_index;
        ge->state = PS_GSTATE_SETTLE;
        ge->start_ms = frame->timestamp_ms;
        ge->settle_ms = frame->timestamp_ms;
        ge->locked_fingers = fingers_now;
        ge->anchor_x_mm = frame->cx_mm;
        ge->anchor_y_mm = frame->cy_mm;
        ge->anchor_spread_mm = frame->spread_mm;
        ge->prev_spread_mm = frame->spread_mm;
        ge->anchor_angle_rad = frame->angle_rad;
        ge->prev_angle_rad = frame->angle_rad;
        ge->prev_x_mm = frame->cx_mm;
        ge->prev_y_mm = frame->cy_mm;
        return 0;
    }

    if (ge->state == PS_GSTATE_SETTLE) {
        int upgraded = 0;
        if (fingers_now > ge->locked_fingers) {
            ge->locked_fingers = fingers_now;
            ge->anchor_x_mm = frame->cx_mm;
            ge->anchor_y_mm = frame->cy_mm;
            ge->anchor_spread_mm = frame->spread_mm;
            ge->prev_spread_mm = frame->spread_mm;
            ge->anchor_angle_rad = frame->angle_rad;
            ge->prev_angle_rad = frame->angle_rad;
            ge->prev_x_mm = frame->cx_mm;
            ge->prev_y_mm = frame->cy_mm;
            ge->settle_ms = frame->timestamp_ms;
            upgraded = 1;
        }
        double move_mm = hypot(frame->cx_mm - ge->anchor_x_mm, frame->cy_mm - ge->anchor_y_mm);
        if ((frame->timestamp_ms - ge->settle_ms) >= cfg->settle_window_ms || move_mm >= 4.0) {
            begin_evaluation(ge, cfg, tp, frame, !upgraded);
        } else {
            return 0;
        }
    }

    if (ge->state == PS_GSTATE_EVALUATE) {
        double raw_dx = frame->cx_mm - ge->anchor_x_mm;
        double raw_dy = frame->cy_mm - ge->anchor_y_mm;
        double dx = 0.0, dy = 0.0;
        rotate_vec(raw_dx, raw_dy, tp->angle_offset_rad, &dx, &dy);
        double travel = hypot(dx, dy);

        /* If another finger landed early before movement passed threshold, raise finger count */
        if (fingers_now > ge->locked_fingers) {
            begin_evaluation(ge, cfg, tp, frame, 0);
            return 0;
        }
        /* Staggered finger drop grace window (e.g. 4->3->0 lift) before locking out a tap */
        if (fingers_now < ge->locked_fingers) {
            int grace = (cfg->tap_lift_grace_ms > 0) ? cfg->tap_lift_grace_ms : 55;
            double pre_dx = 0.0, pre_dy = 0.0;
            rotate_vec(ge->prev_x_mm - ge->anchor_x_mm, ge->prev_y_mm - ge->anchor_y_mm,
                       tp->angle_offset_rad, &pre_dx, &pre_dy);
            if (hypot(pre_dx, pre_dy) <= cfg->tap_max_travel_mm && !ge->hold_active) {
                if (!ge->finger_drop_ms) ge->finger_drop_ms = frame->timestamp_ms;
                if ((frame->timestamp_ms - ge->finger_drop_ms) <= grace) {
                    return 0;
                }
            }
            ge->state = PS_GSTATE_LOCKOUT;
            return 0;
        }
        ge->finger_drop_ms = 0;

        if (tp->is_buttonpad && (frame->timestamp_ms - tp->last_btn_ms) < cfg->click_stabilize_ms) {
            return 0;
        }

        /* Tap-then-hold / Tap-and-drag second touchdown evaluation */
        if (ge->waiting_multitap && ge->pending_tap_hold && ge->pending_tap_count == 1 &&
            fingers_now == ge->pending_tap_fingers) {
            int th_ms = (cfg->hold_ms > 150) ? (cfg->hold_ms / 2) : 160;
            if (travel >= cfg->swipe_threshold_mm * 0.7 ||
                (frame->timestamp_ms - ge->start_ms) >= th_ms) {
                const PsGestureRule *thr = ps_gesture_match_rule(
                    cfg, tp, ctx, PS_GESTURE_TAP_HOLD, ge->locked_fingers, PS_DIR_ANY,
                    ge->start_zone, frame->timestamp_ms, ge->last_fired_ms,
                    ge->last_explain, sizeof(ge->last_explain));
                if (thr) {
                    ge->waiting_multitap = 0;
                    ge->pending_tap_count = 0;
                    ge->pending_tap_hold = 0;
                    ge->active_rule = thr;
                    int idx = rule_index(cfg, thr);
                    if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;
                    if (is_continuous_action(thr->action)) {
                        ge->state = PS_GSTATE_ACTIVE_CONTINUOUS;
                        ge->prev_x_mm = ge->anchor_x_mm;
                        ge->prev_y_mm = ge->anchor_y_mm;
                        ge->prev_spread_mm = frame->spread_mm;
                        ge->last_tick_ms = frame->timestamp_ms;
                        ps_filter_reset(&ge->filter, ge->anchor_x_mm, ge->anchor_y_mm, ge->start_ms);
                        if (thr->action == PS_ACTION_SLIDER) {
                            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                                .kind = PS_GEV_SLIDER_START, .rule = thr, .dev_index = frame->dev_index
                            });
                            compute_slider_delta(ge, cfg, tp, frame, thr, out, &n_out, out_cap);
                        } else if (thr->action == PS_ACTION_KEY_HOLD) {
                            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                                .kind = PS_GEV_HOLD_START, .rule = thr, .dev_index = frame->dev_index
                            });
                        }
                    } else {
                        emit_out(out, &n_out, out_cap, (PsGestureOutput){
                            .kind = PS_GEV_TRIGGER, .rule = thr, .dev_index = frame->dev_index
                        });
                        ge->state = PS_GSTATE_LOCKOUT;
                    }
                    return n_out;
                }
            }
        }

        /* Check Rotate (skip Semi-MT and require >= 15 mm spread validity) */
        if (!tp->is_semi_mt && frame->valid_spread && ge->locked_fingers >= 2) {
            ge->accum_rot_deg += unwrap_angle_deg(frame->angle_rad, ge->prev_angle_rad);
            ge->prev_angle_rad = frame->angle_rad;
            if (fabs(ge->accum_rot_deg) >= cfg->rotate_threshold_deg &&
                travel < cfg->swipe_threshold_mm) {
                PsDirection rdir = (ge->accum_rot_deg > 0.0) ? PS_DIR_CW : PS_DIR_CCW;
                const PsGestureRule *rr = ps_gesture_match_rule(
                    cfg, tp, ctx, PS_GESTURE_ROTATE, ge->locked_fingers, rdir,
                    ge->start_zone, frame->timestamp_ms, ge->last_fired_ms,
                    ge->last_explain, sizeof(ge->last_explain));
                if (rr) {
                    ge->active_rule = rr;
                    int idx = rule_index(cfg, rr);
                    if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;
                if (is_continuous_action(rr->action)) {
                    start_continuous_rule(ge, cfg, tp, frame, rr, frame->timestamp_ms, out, &n_out, out_cap);
                } else {
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_TRIGGER, .rule = rr, .dev_index = frame->dev_index
                    });
                    ge->state = PS_GSTATE_LOCKOUT;
                }
                    return n_out;
                }
            }
        }

        /* Check Pinch (disabled on >2F Semi-MT) */
        if (ge->anchor_spread_mm > 5.0 && (!tp->is_semi_mt || ge->locked_fingers <= 2)) {
            double ratio = (frame->spread_mm - ge->anchor_spread_mm) / ge->anchor_spread_mm;
            if (fabs(ratio) >= cfg->pinch_threshold_ratio && travel < cfg->swipe_threshold_mm * 1.3) {
                PsDirection pdir = (ratio < 0.0) ? PS_DIR_IN : PS_DIR_OUT;
                const PsGestureRule *pr = ps_gesture_match_rule(
                    cfg, tp, ctx, PS_GESTURE_PINCH, ge->locked_fingers, pdir,
                    ge->start_zone, frame->timestamp_ms, ge->last_fired_ms,
                    ge->last_explain, sizeof(ge->last_explain));
                if (pr) {
                    ge->active_rule = pr;
                    int idx = rule_index(cfg, pr);
                    if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;
                    if (is_continuous_action(pr->action)) {
                        ge->state = PS_GSTATE_ACTIVE_CONTINUOUS;
                        ge->prev_spread_mm = frame->spread_mm;
                        ge->last_tick_ms = frame->timestamp_ms;
                        if (pr->action == PS_ACTION_SLIDER) {
                            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                                .kind = PS_GEV_SLIDER_START, .rule = pr, .dev_index = frame->dev_index
                            });
                        } else if (pr->action == PS_ACTION_KEY_HOLD) {
                            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                                .kind = PS_GEV_HOLD_START, .rule = pr, .dev_index = frame->dev_index
                            });
                        }
                    } else {
                        emit_out(out, &n_out, out_cap, (PsGestureOutput){
                            .kind = PS_GEV_TRIGGER,
                            .rule = pr,
                            .dev_index = frame->dev_index
                        });
                        ge->state = PS_GSTATE_LOCKOUT;
                    }
                    return n_out;
                }
            }
        }

        /* Check Swipe */
        if (travel >= cfg->swipe_threshold_mm) {
            PsDirection sdir;
            if (fabs(dy) >= fabs(dx)) {
                sdir = (dy < 0.0) ? PS_DIR_UP : PS_DIR_DOWN;
            } else {
                sdir = (dx < 0.0) ? PS_DIR_LEFT : PS_DIR_RIGHT;
            }

            const PsGestureRule *sr = ps_gesture_match_rule(
                cfg, tp, ctx, PS_GESTURE_SWIPE, ge->locked_fingers, sdir,
                ge->start_zone, frame->timestamp_ms, ge->last_fired_ms,
                ge->last_explain, sizeof(ge->last_explain));
            if (sr) {
                ge->active_rule = sr;
                int idx = rule_index(cfg, sr);
                if (idx >= 0) ge->last_fired_ms[idx] = frame->timestamp_ms;

                if (sr->action == PS_ACTION_SLIDER) {
                    ge->state = PS_GSTATE_ACTIVE_CONTINUOUS;
                    /* Pre-threshold anchor preservation (zero dead travel) */
                    ge->prev_x_mm = ge->anchor_x_mm;
                    ge->prev_y_mm = ge->anchor_y_mm;
                    ps_filter_reset(&ge->filter, ge->anchor_x_mm, ge->anchor_y_mm, ge->start_ms);
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_SLIDER_START,
                        .rule = sr,
                        .dev_index = frame->dev_index
                    });
                    compute_slider_delta(ge, cfg, tp, frame, sr, out, &n_out, out_cap);
                } else if (sr->action == PS_ACTION_KEY_HOLD || sr->action == PS_ACTION_REL_SCROLL) {
                    ge->state = PS_GSTATE_ACTIVE_CONTINUOUS;
                    ge->prev_x_mm = frame->cx_mm;
                    ge->prev_y_mm = frame->cy_mm;
                    ge->last_tick_ms = frame->timestamp_ms;
                    if (sr->action == PS_ACTION_KEY_HOLD) {
                        emit_out(out, &n_out, out_cap, (PsGestureOutput){
                            .kind = PS_GEV_HOLD_START,
                            .rule = sr,
                            .dev_index = frame->dev_index
                        });
                    }
                } else {
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_TRIGGER,
                        .rule = sr,
                        .dev_index = frame->dev_index
                    });
                    ge->state = PS_GSTATE_LOCKOUT;
                }
            } else {
                ge->state = PS_GSTATE_LOCKOUT;
            }
        }
        return n_out;
    }

    if (ge->state == PS_GSTATE_ACTIVE_CONTINUOUS && ge->active_rule) {
        if (fingers_now < ge->locked_fingers) {
            finalize_active(ge, cfg, out, &n_out, out_cap, frame->dev_index);
            return n_out;
        }
        const PsGestureRule *r = ge->active_rule;
        if (r->action == PS_ACTION_SLIDER) {
            if (r->type == PS_GESTURE_ROTATE && frame->valid_spread) {
                double d_deg = unwrap_angle_deg(frame->angle_rad, ge->prev_angle_rad);
                ge->prev_angle_rad = frame->angle_rad;
                double dt = (double)(frame->timestamp_ms - ge->last_tick_ms) / 1000.0;
                if (dt < 0.004) dt = 0.004;
                ge->last_tick_ms = frame->timestamp_ms;
                if (should_invert_slider(cfg, r)) d_deg = -d_deg;
                double norm_d = d_deg / 180.0;
                if (fabs(norm_d) > cfg->min_step_norm) {
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_SLIDER_DELTA,
                        .rule = r,
                        .norm_d = norm_d,
                        .dt_sec = dt,
                        .dev_index = frame->dev_index
                    });
                }
            } else if (r->type == PS_GESTURE_PINCH) {
                double d_spread = frame->spread_mm - ge->prev_spread_mm;
                ge->prev_spread_mm = frame->spread_mm;
                double dt = (double)(frame->timestamp_ms - ge->last_tick_ms) / 1000.0;
                if (dt < 0.004) dt = 0.004;
                ge->last_tick_ms = frame->timestamp_ms;
                if (should_invert_slider(cfg, r)) d_spread = -d_spread;
                const PsCurveConfig *curve = r->has_curve_override ? &r->curve : &cfg->curve;
                double norm_d = ps_curve_normalize_mm(curve, d_spread, curve->ref_span_mm);
                if (fabs(norm_d) > cfg->min_step_norm) {
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_SLIDER_DELTA,
                        .rule = r,
                        .norm_d = norm_d,
                        .dt_sec = dt,
                        .dev_index = frame->dev_index
                    });
                }
            } else {
                compute_slider_delta(ge, cfg, tp, frame, r, out, &n_out, out_cap);
            }
        } else if (r->action == PS_ACTION_KEY_HOLD || r->action == PS_ACTION_REL_SCROLL) {
            double delta_mm = 0.0;
            if (r->type == PS_GESTURE_ROTATE && frame->valid_spread) {
                delta_mm = unwrap_angle_deg(frame->angle_rad, ge->prev_angle_rad) * 0.5;
                ge->prev_angle_rad = frame->angle_rad;
            } else if (r->type == PS_GESTURE_PINCH) {
                delta_mm = frame->spread_mm - ge->prev_spread_mm;
                ge->prev_spread_mm = frame->spread_mm;
            } else {
                double dx = 0.0, dy = 0.0;
                rotate_vec(frame->cx_mm - ge->prev_x_mm, frame->cy_mm - ge->prev_y_mm,
                           tp->angle_offset_rad, &dx, &dy);
                int vert = (r->direction == PS_DIR_UP_DOWN || r->direction == PS_DIR_UP ||
                            r->direction == PS_DIR_DOWN);
                delta_mm = vert ? -dy : dx;
            }
            ge->prev_x_mm = frame->cx_mm;
            ge->prev_y_mm = frame->cy_mm;
            ge->last_tick_ms = frame->timestamp_ms;
            if (should_invert_slider(cfg, r) || (cfg->natural_scroll && r->action == PS_ACTION_REL_SCROLL)) {
                delta_mm = -delta_mm;
            }

            if (r->action == PS_ACTION_REL_SCROLL) {
                emit_out(out, &n_out, out_cap, (PsGestureOutput){
                    .kind = PS_GEV_REL_SCROLL,
                    .rule = r,
                    .step_dir = delta_mm,
                    .dev_index = frame->dev_index
                });
            } else {
                double step = (r->step_mm > 1.0) ? r->step_mm : 18.0;
                ge->accum_step_mm += delta_mm;
                while (fabs(ge->accum_step_mm) >= step) {
                    double sgn = (ge->accum_step_mm > 0.0) ? 1.0 : -1.0;
                    ge->accum_step_mm -= sgn * step;
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_HOLD_STEP,
                        .rule = r,
                        .step_dir = sgn,
                        .dev_index = frame->dev_index
                    });
                    if (!r->repeat) break;
                }
            }
        }
    }

    return n_out;
}

int ps_gesture_tick(PsGestureEngine *ge, const PrecislideConfig *cfg,
                    const PsTouchpadDevice *tp, const PsRuntimeContext *ctx,
                    long long now_ms, PsGestureOutput *out, int out_cap) {
    if (!ge || !cfg) return 0;
    int n_out = 0;

    if (ge->waiting_multitap &&
        (now_ms - ge->pending_tap_ms) > cfg->double_tap_window_ms) {
        PsGestureType tt = (ge->pending_tap_count >= 3) ? PS_GESTURE_TRIPLE_TAP :
                           (ge->pending_tap_count == 2) ? PS_GESTURE_DOUBLE_TAP :
                           PS_GESTURE_TAP;
        const PsGestureRule *tr = ps_gesture_match_rule(
            cfg, tp, ctx, tt, ge->pending_tap_fingers, PS_DIR_ANY, ge->pending_tap_zone,
            now_ms, ge->last_fired_ms, ge->last_explain, sizeof(ge->last_explain));
        if (!tr && tt != PS_GESTURE_TAP) {
            tr = ps_gesture_match_rule(
                cfg, tp, ctx, PS_GESTURE_TAP, ge->pending_tap_fingers, PS_DIR_ANY,
                ge->pending_tap_zone, now_ms, ge->last_fired_ms,
                ge->last_explain, sizeof(ge->last_explain));
        }
        if (tr) {
            int idx = rule_index(cfg, tr);
            if (idx >= 0) ge->last_fired_ms[idx] = now_ms;
            emit_out(out, &n_out, out_cap, (PsGestureOutput){
                .kind = PS_GEV_TRIGGER,
                .rule = tr,
                .dev_index = 0
            });
        }
        ge->waiting_multitap = 0;
        ge->pending_tap_count = 0;
        ge->pending_tap_hold = 0;
    }

    if (ge->state == PS_GSTATE_EVALUATE && ge->finger_drop_ms > 0) {
        int grace = (cfg->tap_lift_grace_ms > 0) ? cfg->tap_lift_grace_ms : 55;
        if ((now_ms - ge->finger_drop_ms) > grace) {
            ge->state = PS_GSTATE_LOCKOUT;
            return n_out;
        }
    }

    if (ge->state == PS_GSTATE_EVALUATE && tp && ge->anchor_valid) {
        int hold_lim = cfg->hold_ms > 100 ? cfg->hold_ms : 350;
        double travel = hypot(ge->prev_x_mm - ge->anchor_x_mm, ge->prev_y_mm - ge->anchor_y_mm);
        if ((now_ms - ge->start_ms) >= hold_lim && travel <= cfg->tap_max_travel_mm) {
            const PsGestureRule *hr = ps_gesture_match_rule(
                cfg, tp, ctx, PS_GESTURE_HOLD, ge->locked_fingers, PS_DIR_ANY,
                ge->start_zone, now_ms, ge->last_fired_ms,
                ge->last_explain, sizeof(ge->last_explain));
            if (hr) {
                int idx = rule_index(cfg, hr);
                if (idx >= 0) ge->last_fired_ms[idx] = now_ms;
                if (is_continuous_action(hr->action)) {
                    ge->hold_active = 1;
                    start_continuous_rule(ge, cfg, tp, NULL, hr, now_ms, out, &n_out, out_cap);
                } else {
                    emit_out(out, &n_out, out_cap, (PsGestureOutput){
                        .kind = PS_GEV_TRIGGER,
                        .rule = hr,
                        .dev_index = ge->active_dev
                    });
                    ge->state = PS_GSTATE_LOCKOUT;
                }
            }
        }
    }

    if ((ge->state == PS_GSTATE_ACTIVE_CONTINUOUS || ge->state == PS_GSTATE_ACTIVE_DISCRETE) &&
        !ge->ipc_override_active) {
        if ((now_ms - ge->start_ms) > cfg->max_gesture_ms ||
            (ge->last_tick_ms > 0 && (now_ms - ge->last_tick_ms) > cfg->idle_timeout_ms)) {
            finalize_active(ge, cfg, out, &n_out, out_cap, ge->active_dev);
        }
    }

    return n_out;
}
