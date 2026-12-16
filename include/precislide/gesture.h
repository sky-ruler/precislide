#ifndef PRECISLIDE_GESTURE_H
#define PRECISLIDE_GESTURE_H

#include "precislide/types.h"
#include "precislide/config.h"
#include "precislide/input.h"
#include "precislide/filter.h"

typedef enum {
    PS_GSTATE_IDLE = 0,
    PS_GSTATE_SETTLE,
    PS_GSTATE_EVALUATE,
    PS_GSTATE_ACTIVE_CONTINUOUS,
    PS_GSTATE_ACTIVE_DISCRETE,
    PS_GSTATE_LOCKOUT
} PsGestureState;

typedef enum {
    PS_GEV_NONE = 0,
    PS_GEV_TRIGGER,       /* tap, double_tap, triple_tap, click, hold, one-shot swipe/pinch */
    PS_GEV_SLIDER_START,  /* start continuous slider rule */
    PS_GEV_SLIDER_DELTA,  /* stream continuous delta (norm_d, dt_sec) */
    PS_GEV_HOLD_START,    /* start key_hold (press hold keys) */
    PS_GEV_HOLD_STEP,     /* step +1 / -1 along swipe */
    PS_GEV_REL_SCROLL,    /* relative high-res wheel delta */
    PS_GEV_END            /* clean end / lift / cancel (release held keys!) */
} PsGestureOutKind;

typedef struct {
    PsGestureOutKind kind;
    const PsGestureRule *rule;
    double norm_d;
    double dt_sec;
    double step_dir; /* +1.0 or -1.0 for HOLD_STEP / REL_SCROLL */
    double vel;
    int dev_index;
} PsGestureOutput;

typedef struct {
    const char *active_app;
    const char *active_title;
    uint32_t mod_mask;
    int power_mode; /* 1=ac, 2=battery */
    int lid_closed;
    long long last_typing_ms;
    int session_locked;
} PsRuntimeContext;

typedef struct {
    PsGestureState state;
    int active_dev;
    int locked_fingers;
    int click_fired;
    long long start_ms;
    long long settle_ms;
    long long last_tick_ms;

    double anchor_x_mm;
    double anchor_y_mm;
    double anchor_spread_mm;
    double prev_spread_mm;
    double anchor_angle_rad;
    int anchor_valid;
    long long finger_drop_ms;
    int hold_active;
    int pending_tap_hold;
    PsPadZone start_zone;

    double prev_x_mm;
    double prev_y_mm;
    double prev_angle_rad;
    double accum_rot_deg;
    double accum_step_mm;

    PsOneEuroFilter filter;
    const PsGestureRule *active_rule;
    int ipc_override_active;

    /* Multi-tap tracking */
    int pending_tap_count;
    int pending_tap_fingers;
    PsPadZone pending_tap_zone;
    uint32_t pending_tap_mods;
    long long pending_tap_ms;
    int waiting_multitap;

    /* Per-rule cooldown timestamps */
    long long last_fired_ms[PRECISLIDE_MAX_GESTURES];

    /* Diagnostics explain buffer */
    char last_explain[512];
} PsGestureEngine;

void ps_gesture_init(PsGestureEngine *ge, const PrecislideConfig *cfg);
void ps_gesture_reset(PsGestureEngine *ge, const PrecislideConfig *cfg);

/* Match highest-specificity rule and populate explanation buffer. */
const PsGestureRule *ps_gesture_match_rule(const PrecislideConfig *cfg,
                                           const PsTouchpadDevice *tp,
                                           const PsRuntimeContext *ctx,
                                           PsGestureType type,
                                           int fingers,
                                           PsDirection dir,
                                           PsPadZone zone,
                                           long long now_ms,
                                           const long long *last_fired_ms,
                                           char *explain_buf,
                                           size_t explain_cap);

PsPadZone ps_gesture_classify_zone(double x_mm, double y_mm, double w_mm, double h_mm,
                                   double edge_w_mm, double corner_mm);

int ps_gesture_feed_frame(PsGestureEngine *ge, const PrecislideConfig *cfg,
                          const PsTouchpadDevice *tp, const PsInputFrame *frame,
                          const PsRuntimeContext *ctx,
                          PsGestureOutput *out, int out_cap);

/* Periodic timer step (~25ms during SETTLE/HOLD/WAIT_MULTITAP). Returns 1 if active timer needed. */
int ps_gesture_tick(PsGestureEngine *ge, const PrecislideConfig *cfg,
                    const PsTouchpadDevice *tp, const PsRuntimeContext *ctx,
                    long long now_ms, PsGestureOutput *out, int out_cap);

#endif
