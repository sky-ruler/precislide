#define _POSIX_C_SOURCE 200809L
#include "precislide/gesture.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static int ascii_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *h = haystack; *h; h++) {
        size_t i = 0;
        while (i < nlen && h[i] &&
               tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

PsPadZone ps_gesture_classify_zone(double x_mm, double y_mm, double w_mm, double h_mm,
                                   double edge_w_mm, double corner_mm) {
    if (w_mm <= 0.0 || h_mm <= 0.0) return PS_ZONE_CENTER;
    if (corner_mm > 0.0) {
        int left_c = (x_mm <= corner_mm);
        int right_c = (x_mm >= w_mm - corner_mm);
        int top_c = (y_mm <= corner_mm);
        int bot_c = (y_mm >= h_mm - corner_mm);
        if (left_c && top_c) return PS_ZONE_TOP_LEFT_CORNER;
        if (right_c && top_c) return PS_ZONE_TOP_RIGHT_CORNER;
        if (left_c && bot_c) return PS_ZONE_BOTTOM_LEFT_CORNER;
        if (right_c && bot_c) return PS_ZONE_BOTTOM_RIGHT_CORNER;
    }
    if (edge_w_mm > 0.0) {
        if (x_mm <= edge_w_mm) return PS_ZONE_LEFT_EDGE;
        if (x_mm >= w_mm - edge_w_mm) return PS_ZONE_RIGHT_EDGE;
        if (y_mm <= edge_w_mm) return PS_ZONE_TOP_EDGE;
        if (y_mm >= h_mm - edge_w_mm) return PS_ZONE_BOTTOM_EDGE;
    }
    return PS_ZONE_CENTER;
}

static int dir_matches(PsDirection rule_dir, PsDirection cand_dir) {
    if (rule_dir == PS_DIR_ANY || cand_dir == PS_DIR_ANY) return 1;
    if (rule_dir == cand_dir) return 1;
    if (rule_dir == PS_DIR_UP_DOWN && (cand_dir == PS_DIR_UP || cand_dir == PS_DIR_DOWN)) return 1;
    if (rule_dir == PS_DIR_LEFT_RIGHT && (cand_dir == PS_DIR_LEFT || cand_dir == PS_DIR_RIGHT)) return 1;
    if (rule_dir == PS_DIR_IN_OUT && (cand_dir == PS_DIR_IN || cand_dir == PS_DIR_OUT)) return 1;
    if (rule_dir == PS_DIR_CW_CCW && (cand_dir == PS_DIR_CW || cand_dir == PS_DIR_CCW)) return 1;
    return 0;
}

static int zone_matches(PsPadZone rule_zone, PsPadZone pad_zone) {
    if (rule_zone == PS_ZONE_FULL) return 1;
    return rule_zone == pad_zone;
}

static int pattern_matches(const char *pattern_list, const char *actual) {
    if (!pattern_list || !*pattern_list) return 1;
    if (!actual || !*actual) return 0;

    char copy[128];
    snprintf(copy, sizeof(copy), "%s", pattern_list);
    char *save = NULL;
    for (char *tok = strtok_r(copy, "|,", &save); tok; tok = strtok_r(NULL, "|,", &save)) {
        if (*tok && ascii_contains_ci(actual, tok)) return 1;
    }
    return 0;
}

static uint32_t keys_to_modmask(const uint16_t *keys, int count) {
    uint32_t m = 0;
    for (int i = 0; i < count; i++) {
        uint16_t k = keys[i];
        if (k == KEY_LEFTCTRL || k == KEY_RIGHTCTRL) m |= PS_MOD_CTRL;
        else if (k == KEY_LEFTSHIFT || k == KEY_RIGHTSHIFT) m |= PS_MOD_SHIFT;
        else if (k == KEY_LEFTALT || k == KEY_RIGHTALT) m |= PS_MOD_ALT;
        else if (k == KEY_LEFTMETA || k == KEY_RIGHTMETA) m |= PS_MOD_SUPER;
    }
    return m;
}

static int rule_eligible(const PrecislideConfig *cfg, const PsTouchpadDevice *tp,
                         const PsRuntimeContext *ctx, const PsGestureRule *r,
                         int fingers, PsPadZone zone) {
    if (!r->enabled) return 0;
    if (r->profile[0] && cfg->active_profile[0] &&
        strcasecmp(r->profile, cfg->active_profile) != 0) {
        return 0;
    }
    if (r->fingers != fingers) return 0;
    int zone_edge_or_corner = (r->zone != PS_ZONE_FULL && r->zone != PS_ZONE_CENTER);
    if (fingers == 1 && !cfg->allow_cursor_passthrough && !(cfg->allow_edge_gestures && zone_edge_or_corner)) {
        return 0;
    }
    if (fingers == 2 && !cfg->allow_two_finger && !(cfg->allow_edge_gestures && zone_edge_or_corner)) {
        return 0;
    }
    if (!zone_matches(r->zone, zone)) return 0;

    uint32_t need_mods = keys_to_modmask(r->modifiers, r->modifier_count);
    uint32_t cur_mods = ctx ? ctx->mod_mask : 0;
    if (need_mods != 0 && (cur_mods & need_mods) != need_mods) return 0;

    if (r->device_pattern[0]) {
        if (!tp || (strstr(tp->name, r->device_pattern) == NULL &&
                    strcmp(tp->path, r->device_pattern) != 0)) {
            return 0;
        }
    }
    if (r->app_pattern[0] && (!ctx || !pattern_matches(r->app_pattern, ctx->active_app))) return 0;
    if (r->title_pattern[0] && (!ctx || !pattern_matches(r->title_pattern, ctx->active_title))) return 0;
    if (r->power_mode > 0 && (!ctx || ctx->power_mode != r->power_mode)) return 0;
    if (r->lid_mode > 0 && (!ctx || (ctx->lid_closed ? 2 : 1) != r->lid_mode)) return 0;
    return 1;
}

static int rule_specificity(const PsGestureRule *r) {
    int s = 0;
    if (r->app_pattern[0]) s += 8;
    if (r->title_pattern[0]) s += 8;
    if (r->modifier_count > 0) s += 4;
    if (r->device_pattern[0]) s += 2;
    if (r->zone != PS_ZONE_FULL) s += 1;
    if (r->profile[0]) s += 2;
    return s;
}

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
                                           size_t explain_cap) {
    if (!cfg) return NULL;
    const PsGestureRule *best = NULL;
    int best_spec = -1;
    int best_prio = -2147483647;
    int best_idx = -1;

    for (int i = 0; i < cfg->gesture_count; i++) {
        const PsGestureRule *r = &cfg->gestures[i];
        if (r->type != type) continue;
        if (!dir_matches(r->direction, dir)) continue;
        if (!rule_eligible(cfg, tp, ctx, r, fingers, zone)) continue;
        if (last_fired_ms && r->cooldown_ms > 0 && last_fired_ms[i] > 0 &&
            (now_ms - last_fired_ms[i]) < (long long)r->cooldown_ms) {
            continue;
        }

        int spec = rule_specificity(r);
        if (!best || spec > best_spec ||
            (spec == best_spec && r->priority > best_prio)) {
            best = r;
            best_spec = spec;
            best_prio = r->priority;
            best_idx = i;
        }
    }

    if (explain_buf && explain_cap > 0) {
        if (best) {
            snprintf(explain_buf, explain_cap,
                     "matched id='%s' idx=%d spec=%d prio=%d fingers=%d zone=%d",
                     best->id[0] ? best->id : "unnamed", best_idx, best_spec, best_prio,
                     fingers, (int)zone);
        } else {
            snprintf(explain_buf, explain_cap,
                     "no rule matched type=%d fingers=%d dir=%d zone=%d",
                     (int)type, fingers, (int)dir, (int)zone);
        }
    }
    return best;
}
