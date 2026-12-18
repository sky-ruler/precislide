#ifndef PRECISLIDE_CONFIG_H
#define PRECISLIDE_CONFIG_H

#include "precislide/types.h"
#include "precislide/curve.h"
#include "precislide/filter.h"
#include <stddef.h>

typedef struct {
    char device_match[128];
    int has_swap_xy;
    int swap_xy;
    int has_invert_x;
    int invert_x;
    int has_invert_y;
    int invert_y;
    int res_x;
    int res_y;
    double angle_offset_deg;
    double deadzone_left_mm;
    double deadzone_right_mm;
} PsDeviceRule;

typedef struct {
    char id[64];
    char profile[64]; /* empty = always active, else active only when profile matches */
    int enabled;
    int priority;
    int order;

    PsGestureType type;
    int fingers; /* 1..5 */
    PsDirection direction;
    PsPadZone zone;

    /* Context conditions (when) */
    char app_pattern[128];
    char title_pattern[128];
    char device_pattern[128];
    uint16_t modifiers[4];
    int modifier_count;
    int power_mode;      /* 0 = any, 1 = ac, 2 = battery */
    int lid_mode;        /* 0 = any, 1 = open, 2 = closed */

    /* Geometry & timing overrides (<= 0 uses global defaults) */
    double threshold_mm;
    double pinch_ratio;
    double rotate_deg;
    double angle_tolerance_deg;
    int hold_ms;
    int cooldown_ms;
    double step_mm;
    int repeat;
    int repeat_delay_ms;
    double repeat_rate_hz;

    /* Action definition */
    PsActionType action;
    PsTargetKind target_kind;
    char target_str[192];
    int invert;
    double step_pct;
    double min_val;
    double max_val;
    int wrap;
    int osd_silent;
    char osd_icon[64];
    char osd_label[64];

    /* Key / mouse action payloads */
    uint16_t keys[PRECISLIDE_MAX_KEYS];
    int key_count;
    uint16_t hold_keys[PRECISLIDE_MAX_KEYS];
    int hold_key_count;
    uint16_t step_pos_keys[PRECISLIDE_MAX_KEYS];
    int step_pos_count;
    uint16_t step_neg_keys[PRECISLIDE_MAX_KEYS];
    int step_neg_count;

    /* Lifecycle hooks (shell/exec strings for optional pre/post hooks) */
    char on_begin_cmd[192];
    char on_end_cmd[192];
    char on_cancel_cmd[192];

    /* Optional curve override */
    int has_curve_override;
    PsCurveConfig curve;
} PsGestureRule;

typedef struct {
    char socket_path[108];
    char lock_path[108];
    char active_profile[64];
    char device[128];
    PsOperationMode mode;
    char profile_hint[32];

    int settle_window_ms;
    int click_stabilize_ms;
    int rearm_after_zero;
    int tap_max_ms;
    int double_tap_window_ms;
    int hold_ms;
    double tap_max_travel_mm;
    double swipe_threshold_mm;
    double pinch_threshold_ratio;
    double rotate_threshold_deg;
    double angle_tolerance_deg;
    double edge_width_mm;
    double corner_size_mm;
    double edge_guard_mm;
    int typing_guard_ms;
    int ignore_when_locked;
    int allow_two_finger;
    int allow_cursor_passthrough;
    int allow_edge_gestures;
    int tap_lift_grace_ms;
    int natural_scroll;

    int idle_timeout_ms;
    int max_gesture_ms;
    double min_step_norm;
    int max_volume_pct;
    int invert_vol;
    int invert_bright;
    PsLogLevel log_level;

    /* Smoothness v2 */
    PsFilterMode filter_mode;
    double min_cutoff_hz;
    double beta;
    PsPerceptualScale audio_scale;
    int unmute_on; /* 0 = up_only, 1 = always, 2 = never */
    PsPerceptualScale bright_scale;
    int min_brightness_pct;
    int bright_dbus_max_hz;
    int momentum_coast;
    double coast_friction;

    PsCurveConfig curve;

    char audio_backend[32];
    char alsa_card[64];
    char bright_backend[32];
    char osd_backend[32];
    char backlight_device[64];

    PsDeviceRule device_rules[PRECISLIDE_MAX_DEVICES_CFG];
    int device_rule_count;

    PsGestureRule gestures[PRECISLIDE_MAX_GESTURES];
    int gesture_count;
} PrecislideConfig;

void ps_config_defaults(PrecislideConfig *cfg);
int ps_config_load(PrecislideConfig *cfg, const char *explicit_path, int load_profile_defaults);
int ps_config_load_string(PrecislideConfig *cfg, const char *toml_text, size_t len, int load_profile_defaults);
int ps_config_validate(const PrecislideConfig *cfg, char *report_buf, size_t report_cap, int *warn_count);
const PsDeviceRule *ps_config_find_device_rule(const PrecislideConfig *cfg, const char *name, const char *path);

#endif
