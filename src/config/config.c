#define _POSIX_C_SOURCE 200809L
#include "precislide/config.h"
#include "precislide/actions.h"
#include "precislide/log.h"

#include <ctype.h>
#include <errno.h>
#include <glob.h>
#include <libgen.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static void strip_comment_unquoted(char *line) {
    int in_q = 0;
    char q = 0;
    for (size_t i = 0; line[i]; i++) {
        if (!in_q && (line[i] == '"' || line[i] == '\'')) {
            in_q = 1;
            q = line[i];
        } else if (in_q && line[i] == q && (i == 0 || line[i - 1] != '\\')) {
            in_q = 0;
        } else if (!in_q && line[i] == '#') {
            line[i] = '\0';
            break;
        }
    }
}

static void unquote_in_place(char *val) {
    val = trim_ws(val);
    size_t len = strlen(val);
    if (len >= 2 && ((val[0] == '"' && val[len - 1] == '"') ||
                      (val[0] == '\'' && val[len - 1] == '\''))) {
        val[len - 1] = '\0';
        memmove(val, val + 1, len - 1);
    }
}

static int parse_bool(const char *val, int fallback) {
    if (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0 || strcasecmp(val, "yes") == 0) return 1;
    if (strcasecmp(val, "false") == 0 || strcmp(val, "0") == 0 || strcasecmp(val, "no") == 0) return 0;
    return fallback;
}

static int safe_atoi(const char *s) {
    if (!s || !*s) return 0;
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s) return 0;
    if (errno == ERANGE || v > 1000000000L) return v < 0 ? -1000000000 : 1000000000;
    if (v < -1000000000L) return -1000000000;
    return (int)v;
}

static double safe_atof(const char *s) {
    if (!s || !*s) return 0.0;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s || !isfinite(v)) return 0.0;
    return v;
}

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0 || !src) return;
    snprintf(dst, cap, "%s", src);
}

static PsOperationMode parse_mode(const char *s) {
    if (!s) return PS_MODE_AUTO;
    if (strcasecmp(s, "standalone") == 0) return PS_MODE_STANDALONE;
    if (strcasecmp(s, "hybrid") == 0) return PS_MODE_HYBRID;
    if (strcasecmp(s, "ipc_only") == 0) return PS_MODE_IPC_ONLY;
    return PS_MODE_AUTO;
}

static PsGestureType parse_gesture_type(const char *s) {
    if (!s) return PS_GESTURE_NONE;
    if (strcasecmp(s, "tap") == 0) return PS_GESTURE_TAP;
    if (strcasecmp(s, "double_tap") == 0) return PS_GESTURE_DOUBLE_TAP;
    if (strcasecmp(s, "triple_tap") == 0) return PS_GESTURE_TRIPLE_TAP;
    if (strcasecmp(s, "hold") == 0) return PS_GESTURE_HOLD;
    if (strcasecmp(s, "tap_hold") == 0) return PS_GESTURE_TAP_HOLD;
    if (strcasecmp(s, "click") == 0) return PS_GESTURE_CLICK;
    if (strcasecmp(s, "swipe") == 0) return PS_GESTURE_SWIPE;
    if (strcasecmp(s, "pinch") == 0) return PS_GESTURE_PINCH;
    if (strcasecmp(s, "rotate") == 0) return PS_GESTURE_ROTATE;
    return PS_GESTURE_NONE;
}

static PsDirection parse_dir(const char *s) {
    if (!s || strcasecmp(s, "any") == 0) return PS_DIR_ANY;
    if (strcasecmp(s, "up") == 0) return PS_DIR_UP;
    if (strcasecmp(s, "down") == 0) return PS_DIR_DOWN;
    if (strcasecmp(s, "left") == 0) return PS_DIR_LEFT;
    if (strcasecmp(s, "right") == 0) return PS_DIR_RIGHT;
    if (strcasecmp(s, "up_down") == 0) return PS_DIR_UP_DOWN;
    if (strcasecmp(s, "left_right") == 0) return PS_DIR_LEFT_RIGHT;
    if (strcasecmp(s, "in") == 0) return PS_DIR_IN;
    if (strcasecmp(s, "out") == 0) return PS_DIR_OUT;
    if (strcasecmp(s, "in_out") == 0) return PS_DIR_IN_OUT;
    if (strcasecmp(s, "cw") == 0) return PS_DIR_CW;
    if (strcasecmp(s, "ccw") == 0) return PS_DIR_CCW;
    if (strcasecmp(s, "cw_ccw") == 0) return PS_DIR_CW_CCW;
    return PS_DIR_ANY;
}

static PsPadZone parse_zone(const char *s) {
    if (!s || strcasecmp(s, "full") == 0) return PS_ZONE_FULL;
    if (strcasecmp(s, "center") == 0) return PS_ZONE_CENTER;
    if (strcasecmp(s, "left_edge") == 0) return PS_ZONE_LEFT_EDGE;
    if (strcasecmp(s, "right_edge") == 0) return PS_ZONE_RIGHT_EDGE;
    if (strcasecmp(s, "top_edge") == 0) return PS_ZONE_TOP_EDGE;
    if (strcasecmp(s, "bottom_edge") == 0) return PS_ZONE_BOTTOM_EDGE;
    if (strcasecmp(s, "top_left_corner") == 0) return PS_ZONE_TOP_LEFT_CORNER;
    if (strcasecmp(s, "top_right_corner") == 0) return PS_ZONE_TOP_RIGHT_CORNER;
    if (strcasecmp(s, "bottom_left_corner") == 0) return PS_ZONE_BOTTOM_LEFT_CORNER;
    if (strcasecmp(s, "bottom_right_corner") == 0) return PS_ZONE_BOTTOM_RIGHT_CORNER;
    return PS_ZONE_FULL;
}

static PsActionType parse_action(const char *s) {
    if (!s || strcasecmp(s, "none") == 0) return PS_ACTION_NONE;
    if (strcasecmp(s, "slider") == 0) return PS_ACTION_SLIDER;
    if (strcasecmp(s, "rel_scroll") == 0 || strcasecmp(s, "scroll") == 0) return PS_ACTION_REL_SCROLL;
    if (strcasecmp(s, "key") == 0) return PS_ACTION_KEY;
    if (strcasecmp(s, "key_hold") == 0) return PS_ACTION_KEY_HOLD;
    if (strcasecmp(s, "mouse_btn") == 0) return PS_ACTION_MOUSE_BTN;
    if (strcasecmp(s, "mpris") == 0) return PS_ACTION_MPRIS;
    if (strcasecmp(s, "dbus") == 0) return PS_ACTION_DBUS;
    if (strcasecmp(s, "exec") == 0) return PS_ACTION_EXEC;
    return PS_ACTION_NONE;
}

static PsTargetKind parse_target(const char *s) {
    if (!s) return PS_TARGET_NONE;
    if (strncmp(s, "pipe:", 5) == 0) return PS_TARGET_PIPE;
    if (strncmp(s, "unix:", 5) == 0) return PS_TARGET_UNIX;
    if (strcasecmp(s, "vol") == 0) return PS_TARGET_VOL;
    if (strcasecmp(s, "bright") == 0) return PS_TARGET_BRIGHT;
    if (strcasecmp(s, "mic") == 0) return PS_TARGET_MIC;
    if (strcasecmp(s, "app_vol") == 0 || strncasecmp(s, "app_vol:", 8) == 0) return PS_TARGET_APP_VOL;
    if (strcasecmp(s, "bright_ext") == 0) return PS_TARGET_BRIGHT_EXT;
    if (strcasecmp(s, "kbd_bright") == 0) return PS_TARGET_KBD_BRIGHT;
    if (strcasecmp(s, "media_scrub") == 0 || strcasecmp(s, "scrub") == 0) return PS_TARGET_MEDIA_SCRUB;
    if (strcasecmp(s, "wheel_hi_res") == 0 || strcasecmp(s, "scroll_v") == 0) return PS_TARGET_SCROLL_V;
    if (strcasecmp(s, "hwheel_hi_res") == 0 || strcasecmp(s, "scroll_h") == 0) return PS_TARGET_SCROLL_H;
    if (strcasecmp(s, "zoom") == 0) return PS_TARGET_ZOOM;
    return PS_TARGET_NONE;
}

static void parse_key_array(const char *raw, uint16_t *out, int *out_count, int max_n) {
    *out_count = 0;
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", raw);
    char *s = trim_ws(buf);
    size_t len = strlen(s);
    if (len >= 2 && s[0] == '[' && s[len - 1] == ']') {
        s[len - 1] = '\0';
        s++;
    }
    char *save = NULL;
    for (char *tok = strtok_r(s, ",", &save); tok && *out_count < max_n; tok = strtok_r(NULL, ",", &save)) {
        char item[64];
        snprintf(item, sizeof(item), "%s", tok);
        unquote_in_place(item);
        char *t = trim_ws(item);
        uint16_t kc = ps_actions_parse_key(t);
        if (kc != 0) out[(*out_count)++] = kc;
    }
}

static void parse_curve_points(const char *raw, PsCurveConfig *c) {
    c->point_count = 0;
    const char *p = raw;
    while (*p && c->point_count < PRECISLIDE_MAX_CURVE_POINTS) {
        while (*p && *p != '[' && (*p == ' ' || *p == ',')) p++;
        if (*p == '[') {
            p++;
            /* Skip outer [ if nested [[...]] */
            const char *q = p;
            while (*q == ' ') q++;
            if (*q == '[') { p = q + 1; }
            char *end1 = NULL;
            double v = strtod(p, &end1);
            if (end1 == p) { p++; continue; }
            while (*end1 && (*end1 == ',' || *end1 == ' ')) end1++;
            char *end2 = NULL;
            double g = strtod(end1, &end2);
            if (end2 != end1 && isfinite(v) && isfinite(g)) {
                c->points[c->point_count][0] = v;
                c->points[c->point_count][1] = g;
                c->point_count++;
            }
            p = end2;
            while (*p && *p != ']') p++;
            if (*p == ']') p++;
        } else {
            p++;
        }
    }
}

static void apply_when_inline(PsGestureRule *r, const char *raw) {
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", raw);
    char *s = trim_ws(buf);
    size_t len = strlen(s);
    if (len >= 2 && s[0] == '{' && s[len - 1] == '}') {
        s[len - 1] = '\0';
        s++;
    }

    /* Split top-level commas outside brackets and quotes */
    char *p = s;
    while (*p) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        char *eq = strchr(p, '=');
        if (!eq) break;
        *eq = '\0';
        char *k = trim_ws(p);
        char *vstart = eq + 1;
        while (*vstart == ' ') vstart++;

        int depth = 0, in_q = 0;
        char qc = 0;
        char *scan = vstart;
        while (*scan) {
            if (!in_q && (*scan == '"' || *scan == '\'')) { in_q = 1; qc = *scan; }
            else if (in_q && *scan == qc) { in_q = 0; }
            else if (!in_q && (*scan == '[' || *scan == '{')) { depth++; }
            else if (!in_q && (*scan == ']' || *scan == '}')) { if (depth > 0) depth--; }
            else if (!in_q && depth == 0 && *scan == ',') break;
            scan++;
        }
        char saved = *scan;
        *scan = '\0';
        char val[256];
        snprintf(val, sizeof(val), "%s", trim_ws(vstart));
        if (strcmp(k, "modifiers") == 0) {
            parse_key_array(val, r->modifiers, &r->modifier_count, 4);
        } else {
            unquote_in_place(val);
            char *vt = trim_ws(val);
            if (strcmp(k, "app") == 0) copy_str(r->app_pattern, sizeof(r->app_pattern), vt);
            else if (strcmp(k, "title") == 0) copy_str(r->title_pattern, sizeof(r->title_pattern), vt);
            else if (strcmp(k, "device") == 0) copy_str(r->device_pattern, sizeof(r->device_pattern), vt);
            else if (strcmp(k, "power") == 0) {
                if (strcasecmp(vt, "ac") == 0) r->power_mode = 1;
                else if (strcasecmp(vt, "battery") == 0) r->power_mode = 2;
            } else if (strcmp(k, "lid_closed") == 0) {
                r->lid_mode = parse_bool(vt, 0) ? 2 : 1;
            }
        }
        p = saved ? (scan + 1) : scan;
    }
}

void ps_config_defaults(PrecislideConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));

    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime && *runtime) {
        snprintf(cfg->socket_path, sizeof(cfg->socket_path), "%s/precislide.sock", runtime);
        snprintf(cfg->lock_path, sizeof(cfg->lock_path), "%s/precislide.lock", runtime);
    } else {
        long uid = (long)getuid();
        snprintf(cfg->socket_path, sizeof(cfg->socket_path), "/tmp/precislide-%ld.sock", uid);
        snprintf(cfg->lock_path, sizeof(cfg->lock_path), "/tmp/precislide-%ld.lock", uid);
    }

    copy_str(cfg->device, sizeof(cfg->device), "auto");
    cfg->mode = PS_MODE_AUTO;
    copy_str(cfg->profile_hint, sizeof(cfg->profile_hint), "auto");

    cfg->settle_window_ms = 30;
    cfg->click_stabilize_ms = 40;
    cfg->rearm_after_zero = 1;
    cfg->tap_max_ms = 220;
    cfg->double_tap_window_ms = 260;
    cfg->hold_ms = 350;
    cfg->tap_max_travel_mm = 4.0;
    cfg->swipe_threshold_mm = 6.0;
    cfg->pinch_threshold_ratio = 0.14;
    cfg->rotate_threshold_deg = 12.0;
    cfg->angle_tolerance_deg = 45.0;
    cfg->edge_width_mm = 10.0;
    cfg->corner_size_mm = 16.0;
    cfg->edge_guard_mm = 5.0;
    cfg->typing_guard_ms = 250;
    cfg->ignore_when_locked = 1;
    cfg->allow_two_finger = 0;
    cfg->allow_cursor_passthrough = 0;
    cfg->allow_edge_gestures = 1;
    cfg->tap_lift_grace_ms = 55;
    cfg->natural_scroll = 0;

    cfg->idle_timeout_ms = 350;
    cfg->max_gesture_ms = 2000;
    cfg->min_step_norm = 0.0005;
    cfg->max_volume_pct = 100;
    cfg->log_level = PS_LOG_INFO;

    cfg->filter_mode = PS_FILTER_NONE;
    cfg->min_cutoff_hz = 12.0;
    cfg->beta = 0.15;
    cfg->audio_scale = SCALE_LINEAR;
    cfg->unmute_on = 0; /* up_only */
    cfg->bright_scale = SCALE_LINEAR;
    cfg->min_brightness_pct = 0;
    cfg->bright_dbus_max_hz = 0; /* 0 = immediate on 1% transition */
    cfg->coast_friction = 0.90;

    ps_curve_defaults(&cfg->curve);

    copy_str(cfg->audio_backend, sizeof(cfg->audio_backend), "auto");
    copy_str(cfg->alsa_card, sizeof(cfg->alsa_card), "auto");
    copy_str(cfg->bright_backend, sizeof(cfg->bright_backend), "auto");
    copy_str(cfg->osd_backend, sizeof(cfg->osd_backend), "auto");
    copy_str(cfg->backlight_device, sizeof(cfg->backlight_device), "auto");
}

static void init_default_gesture(PsGestureRule *r, const PsCurveConfig *base_curve, int order) {
    memset(r, 0, sizeof(*r));
    r->enabled = 1;
    r->order = order;
    r->max_val = 100.0;
    r->curve = *base_curve;
}

static void populate_default_gestures(PrecislideConfig *cfg) {
    if (cfg->gesture_count > 0 || cfg->mode == PS_MODE_IPC_ONLY) return;

    PsGestureRule r;
    init_default_gesture(&r, &cfg->curve, cfg->gesture_count);
    copy_str(r.id, sizeof(r.id), "vol_4f_default");
    r.type = PS_GESTURE_SWIPE;
    r.fingers = 4;
    r.direction = PS_DIR_UP_DOWN;
    r.action = PS_ACTION_SLIDER;
    r.target_kind = PS_TARGET_VOL;
    r.max_val = (double)cfg->max_volume_pct;
    cfg->gestures[cfg->gesture_count++] = r;

    init_default_gesture(&r, &cfg->curve, cfg->gesture_count);
    copy_str(r.id, sizeof(r.id), "bright_4f_default");
    r.type = PS_GESTURE_SWIPE;
    r.fingers = 4;
    r.direction = PS_DIR_LEFT_RIGHT;
    r.action = PS_ACTION_SLIDER;
    r.target_kind = PS_TARGET_BRIGHT;
    r.min_val = (double)cfg->min_brightness_pct;
    cfg->gestures[cfg->gesture_count++] = r;

    init_default_gesture(&r, &cfg->curve, cfg->gesture_count);
    copy_str(r.id, sizeof(r.id), "media_4f_tap_default");
    r.type = PS_GESTURE_TAP;
    r.fingers = 4;
    r.action = PS_ACTION_MPRIS;
    copy_str(r.target_str, sizeof(r.target_str), "PlayPause");
    cfg->gestures[cfg->gesture_count++] = r;
}

static void apply_curve_kv(PsCurveConfig *c, const char *k, char *val_unquoted, const char *raw_val) {
    if (strcmp(k, "units_mode") == 0) c->units_mode = ps_curve_parse_units(val_unquoted);
    else if (strcmp(k, "curve_type") == 0 || strcmp(k, "shape") == 0) c->shape = ps_curve_parse_shape(val_unquoted);
    else if (strcmp(k, "ref_span_mm") == 0) c->ref_span_mm = safe_atof(val_unquoted);
    else if (strcmp(k, "v_low") == 0) c->v_low = safe_atof(val_unquoted);
    else if (strcmp(k, "v_high") == 0) c->v_high = safe_atof(val_unquoted);
    else if (strcmp(k, "gain_min") == 0) c->gain_min = safe_atof(val_unquoted);
    else if (strcmp(k, "gain_max") == 0) c->gain_max = safe_atof(val_unquoted);
    else if (strcmp(k, "exponent") == 0) c->exponent = safe_atof(val_unquoted);
    else if (strcmp(k, "dt_min_ms") == 0) c->dt_min_sec = safe_atof(val_unquoted) / 1000.0;
    else if (strcmp(k, "dt_max_ms") == 0) c->dt_max_sec = safe_atof(val_unquoted) / 1000.0;
    else if (strcmp(k, "curve_points") == 0) parse_curve_points(raw_val, c);
}

static int parse_toml_file(PrecislideConfig *cfg, const char *path, int depth);

static void handle_includes(PrecislideConfig *cfg, const char *base_file, const char *raw_arr, int depth) {
    if (!base_file || !*base_file || depth >= 4) return;
    char dir_copy[512];
    snprintf(dir_copy, sizeof(dir_copy), "%s", base_file);
    char *dir = dirname(dir_copy);

    char buf[512];
    snprintf(buf, sizeof(buf), "%s", raw_arr);
    char *s = trim_ws(buf);
    size_t len = strlen(s);
    if (len >= 2 && s[0] == '[' && s[len - 1] == ']') {
        s[len - 1] = '\0';
        s++;
    }
    char *save = NULL;
    for (char *tok = strtok_r(s, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        char pat[256], full[640];
        snprintf(pat, sizeof(pat), "%s", tok);
        unquote_in_place(pat);
        char *pt = trim_ws(pat);
        if (!*pt) continue;
        if (pt[0] == '/') snprintf(full, sizeof(full), "%s", pt);
        else snprintf(full, sizeof(full), "%s/%s", dir, pt);

        glob_t gl = {0};
        if (glob(full, 0, NULL, &gl) == 0) {
            for (size_t i = 0; i < gl.gl_pathc; i++) {
                parse_toml_file(cfg, gl.gl_pathv[i], depth + 1);
            }
            globfree(&gl);
        }
    }
}

static void parse_toml_buffer(PrecislideConfig *cfg, const char *buf, size_t len, const char *base_path, int depth) {
    if (!cfg || !buf || len == 0) return;

    char line[1024];
    char section[96] = "";
    char subname[128] = "";
    int in_gesture = 0;
    int in_device = 0;
    int dev_idx = -1;
    char profile_scope[64] = "";

    size_t pos = 0;
    while (pos < len) {
        const char *nl = memchr(buf + pos, '\n', len - pos);
        size_t line_len = nl ? (size_t)(nl - (buf + pos)) : (len - pos);
        size_t copy_len = line_len < sizeof(line) - 1 ? line_len : sizeof(line) - 1;
        for (size_t i = 0; i < copy_len; i++) {
            char ch = buf[pos + i];
            line[i] = (ch == '\0' || ch == '\r') ? ' ' : ch;
        }
        line[copy_len] = '\0';
        pos += nl ? (line_len + 1) : line_len;

        strip_comment_unquoted(line);
        char *s = trim_ws(line);
        if (*s == '\0') continue;

        if (strncmp(s, "[[", 2) == 0) {
            char *end = strstr(s + 2, "]]");
            if (end) {
                *end = '\0';
                char *sec = trim_ws(s + 2);
                in_gesture = 0;
                in_device = 0;
                if (strcmp(sec, "gesture") == 0 && cfg->gesture_count < PRECISLIDE_MAX_GESTURES) {
                    PsGestureRule *r = &cfg->gestures[cfg->gesture_count];
                    init_default_gesture(r, &cfg->curve, cfg->gesture_count);
                    if (profile_scope[0]) copy_str(r->profile, sizeof(r->profile), profile_scope);
                    cfg->gesture_count++;
                    in_gesture = 1;
                }
            }
            continue;
        }

        if (*s == '[') {
            char *end = strrchr(s + 1, ']');
            if (end) {
                *end = '\0';
                char *sec = trim_ws(s + 1);
                in_gesture = 0;
                in_device = 0;
                profile_scope[0] = '\0';
                if (strncmp(sec, "device.", 7) == 0 && cfg->device_rule_count < PRECISLIDE_MAX_DEVICES_CFG) {
                    snprintf(subname, sizeof(subname), "%s", sec + 7);
                    unquote_in_place(subname);
                    dev_idx = cfg->device_rule_count++;
                    memset(&cfg->device_rules[dev_idx], 0, sizeof(PsDeviceRule));
                    copy_str(cfg->device_rules[dev_idx].device_match, sizeof(cfg->device_rules[dev_idx].device_match), subname);
                    in_device = 1;
                } else if (strncmp(sec, "profile.", 8) == 0) {
                    snprintf(profile_scope, sizeof(profile_scope), "%s", sec + 8);
                    unquote_in_place(profile_scope);
                } else {
                    snprintf(section, sizeof(section), "%s", sec);
                }
            }
            continue;
        }

        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim_ws(s);
        char *raw_val = trim_ws(eq + 1);
        char val[512];
        snprintf(val, sizeof(val), "%s", raw_val);
        unquote_in_place(val);
        char *v = trim_ws(val);

        if (in_gesture && cfg->gesture_count > 0) {
            PsGestureRule *r = &cfg->gestures[cfg->gesture_count - 1];
            if (strcmp(key, "id") == 0) copy_str(r->id, sizeof(r->id), v);
            else if (strcmp(key, "profile") == 0) copy_str(r->profile, sizeof(r->profile), v);
            else if (strcmp(key, "enabled") == 0) r->enabled = parse_bool(v, 1);
            else if (strcmp(key, "priority") == 0) r->priority = safe_atoi(v);
            else if (strcmp(key, "type") == 0) r->type = parse_gesture_type(v);
            else if (strcmp(key, "fingers") == 0) r->fingers = safe_atoi(v);
            else if (strcmp(key, "direction") == 0) r->direction = parse_dir(v);
            else if (strcmp(key, "zone") == 0) r->zone = parse_zone(v);
            else if (strcmp(key, "action") == 0) r->action = parse_action(v);
            else if (strcmp(key, "target") == 0) {
                r->target_kind = parse_target(v);
                copy_str(r->target_str, sizeof(r->target_str), v);
                if (strncmp(v, "pipe:", 5) == 0 || strncmp(v, "unix:", 5) == 0) {
                    copy_str(r->target_str, sizeof(r->target_str), v + 5);
                } else if (strncasecmp(v, "app_vol:", 8) == 0) {
                    copy_str(r->target_str, sizeof(r->target_str), v + 8);
                } else if (strcasecmp(v, "app_vol") == 0) {
                    copy_str(r->target_str, sizeof(r->target_str), "focused");
                }
            }
            else if (strcmp(key, "command") == 0) copy_str(r->target_str, sizeof(r->target_str), v);
            else if (strcmp(key, "invert") == 0) r->invert = parse_bool(v, 0);
            else if (strcmp(key, "threshold_mm") == 0) r->threshold_mm = safe_atof(v);
            else if (strcmp(key, "hold_ms") == 0) r->hold_ms = safe_atoi(v);
            else if (strcmp(key, "cooldown_ms") == 0) r->cooldown_ms = safe_atoi(v);
            else if (strcmp(key, "step_mm") == 0) r->step_mm = safe_atof(v);
            else if (strcmp(key, "repeat") == 0) r->repeat = parse_bool(v, 0);
            else if (strcmp(key, "step_pct") == 0) r->step_pct = safe_atof(v);
            else if (strcmp(key, "min_val") == 0) r->min_val = safe_atof(v);
            else if (strcmp(key, "max_val") == 0) r->max_val = safe_atof(v);
            else if (strcmp(key, "wrap") == 0) r->wrap = parse_bool(v, 0);
            else if (strcmp(key, "osd_silent") == 0) r->osd_silent = parse_bool(v, 0);
            else if (strcmp(key, "osd_icon") == 0) copy_str(r->osd_icon, sizeof(r->osd_icon), v);
            else if (strcmp(key, "osd_label") == 0) copy_str(r->osd_label, sizeof(r->osd_label), v);
            else if (strcmp(key, "keys") == 0) parse_key_array(raw_val, r->keys, &r->key_count, PRECISLIDE_MAX_KEYS);
            else if (strcmp(key, "hold") == 0) parse_key_array(raw_val, r->hold_keys, &r->hold_key_count, PRECISLIDE_MAX_KEYS);
            else if (strcmp(key, "step_pos") == 0) parse_key_array(raw_val, r->step_pos_keys, &r->step_pos_count, PRECISLIDE_MAX_KEYS);
            else if (strcmp(key, "step_neg") == 0) parse_key_array(raw_val, r->step_neg_keys, &r->step_neg_count, PRECISLIDE_MAX_KEYS);
            else if (strcmp(key, "when") == 0) apply_when_inline(r, raw_val);
            else if (strcmp(key, "on_begin") == 0) copy_str(r->on_begin_cmd, sizeof(r->on_begin_cmd), v);
            else if (strcmp(key, "on_end") == 0) copy_str(r->on_end_cmd, sizeof(r->on_end_cmd), v);
            else if (strcmp(key, "on_cancel") == 0) copy_str(r->on_cancel_cmd, sizeof(r->on_cancel_cmd), v);
            else if (strcmp(key, "curve_type") == 0 || strcmp(key, "shape") == 0 ||
                     strcmp(key, "v_low") == 0 || strcmp(key, "v_high") == 0 ||
                     strcmp(key, "gain_min") == 0 || strcmp(key, "gain_max") == 0 ||
                     strcmp(key, "exponent") == 0 || strcmp(key, "curve_points") == 0 ||
                     strcmp(key, "ref_span_mm") == 0) {
                r->has_curve_override = 1;
                apply_curve_kv(&r->curve, key, v, raw_val);
            }
        } else if (in_device && dev_idx >= 0) {
            PsDeviceRule *dr = &cfg->device_rules[dev_idx];
            if (strcmp(key, "swap_xy") == 0) { dr->has_swap_xy = 1; dr->swap_xy = parse_bool(v, 0); }
            else if (strcmp(key, "invert_x") == 0) { dr->has_invert_x = 1; dr->invert_x = parse_bool(v, 0); }
            else if (strcmp(key, "invert_y") == 0) { dr->has_invert_y = 1; dr->invert_y = parse_bool(v, 0); }
            else if (strcmp(key, "res_x") == 0) dr->res_x = safe_atoi(v);
            else if (strcmp(key, "res_y") == 0) dr->res_y = safe_atoi(v);
            else if (strcmp(key, "angle_offset_deg") == 0) dr->angle_offset_deg = safe_atof(v);
            else if (strcmp(key, "deadzone_left_mm") == 0) dr->deadzone_left_mm = safe_atof(v);
            else if (strcmp(key, "deadzone_right_mm") == 0) dr->deadzone_right_mm = safe_atof(v);
        } else if (strcmp(section, "curve") == 0) {
            if (strcmp(key, "mode") == 0) cfg->curve.units_mode = ps_curve_parse_units(v);
            else apply_curve_kv(&cfg->curve, key, v, raw_val);
        } else if (strcmp(section, "smoothness") == 0) {
            if (strcmp(key, "filter") == 0) cfg->filter_mode = strcasecmp(v, "none") == 0 ? PS_FILTER_NONE : PS_FILTER_ONE_EURO;
            else if (strcmp(key, "min_cutoff_hz") == 0) cfg->min_cutoff_hz = safe_atof(v);
            else if (strcmp(key, "beta") == 0) cfg->beta = safe_atof(v);
            else if (strcmp(key, "audio_scale") == 0) cfg->audio_scale = strcasecmp(v, "linear") == 0 ? SCALE_LINEAR : SCALE_PERCEPTUAL;
            else if (strcmp(key, "unmute_on") == 0) cfg->unmute_on = strcasecmp(v, "always") == 0 ? 1 : (strcasecmp(v, "never") == 0 ? 2 : 0);
            else if (strcmp(key, "bright_scale") == 0) cfg->bright_scale = strcasecmp(v, "linear") == 0 ? SCALE_LINEAR : SCALE_PERCEPTUAL;
            else if (strcmp(key, "min_brightness_pct") == 0) cfg->min_brightness_pct = safe_atoi(v);
            else if (strcmp(key, "bright_dbus_max_hz") == 0) cfg->bright_dbus_max_hz = safe_atoi(v);
            else if (strcmp(key, "momentum_coast") == 0) cfg->momentum_coast = parse_bool(v, 0);
        } else if (strcmp(section, "backends") == 0) {
            if (strcmp(key, "audio") == 0) copy_str(cfg->audio_backend, sizeof(cfg->audio_backend), v);
            else if (strcmp(key, "alsa_card") == 0) copy_str(cfg->alsa_card, sizeof(cfg->alsa_card), v);
            else if (strcmp(key, "brightness") == 0) copy_str(cfg->bright_backend, sizeof(cfg->bright_backend), v);
            else if (strcmp(key, "osd") == 0) copy_str(cfg->osd_backend, sizeof(cfg->osd_backend), v);
            else if (strcmp(key, "backlight_device") == 0) copy_str(cfg->backlight_device, sizeof(cfg->backlight_device), v);
        } else {
            if (strcmp(key, "socket_path") == 0) copy_str(cfg->socket_path, sizeof(cfg->socket_path), v);
            else if (strcmp(key, "device") == 0) copy_str(cfg->device, sizeof(cfg->device), v);
            else if (strcmp(key, "mode") == 0) cfg->mode = parse_mode(v);
            else if (strcmp(key, "profile") == 0) copy_str(cfg->profile_hint, sizeof(cfg->profile_hint), v);
            else if (strcmp(key, "active_profile") == 0) copy_str(cfg->active_profile, sizeof(cfg->active_profile), v);
            else if (strcmp(key, "include") == 0 && base_path) handle_includes(cfg, base_path, raw_val, depth);
            else if (strcmp(key, "settle_window_ms") == 0) cfg->settle_window_ms = safe_atoi(v);
            else if (strcmp(key, "click_stabilize_ms") == 0) cfg->click_stabilize_ms = safe_atoi(v);
            else if (strcmp(key, "rearm_after_zero") == 0) cfg->rearm_after_zero = parse_bool(v, 1);
            else if (strcmp(key, "tap_max_ms") == 0) cfg->tap_max_ms = safe_atoi(v);
            else if (strcmp(key, "double_tap_window_ms") == 0) cfg->double_tap_window_ms = safe_atoi(v);
            else if (strcmp(key, "hold_ms") == 0) cfg->hold_ms = safe_atoi(v);
            else if (strcmp(key, "tap_max_travel_mm") == 0) cfg->tap_max_travel_mm = safe_atof(v);
            else if (strcmp(key, "swipe_threshold_mm") == 0) cfg->swipe_threshold_mm = safe_atof(v);
            else if (strcmp(key, "pinch_threshold_ratio") == 0) cfg->pinch_threshold_ratio = safe_atof(v);
            else if (strcmp(key, "rotate_threshold_deg") == 0) cfg->rotate_threshold_deg = safe_atof(v);
            else if (strcmp(key, "edge_width_mm") == 0) cfg->edge_width_mm = safe_atof(v);
            else if (strcmp(key, "corner_size_mm") == 0) cfg->corner_size_mm = safe_atof(v);
            else if (strcmp(key, "edge_guard_mm") == 0) cfg->edge_guard_mm = safe_atof(v);
            else if (strcmp(key, "typing_guard_ms") == 0) cfg->typing_guard_ms = safe_atoi(v);
            else if (strcmp(key, "ignore_when_locked") == 0) cfg->ignore_when_locked = parse_bool(v, 1);
            else if (strcmp(key, "allow_two_finger") == 0) cfg->allow_two_finger = parse_bool(v, 0);
            else if (strcmp(key, "allow_cursor_passthrough") == 0) cfg->allow_cursor_passthrough = parse_bool(v, 0);
            else if (strcmp(key, "allow_edge_gestures") == 0) cfg->allow_edge_gestures = parse_bool(v, 1);
            else if (strcmp(key, "tap_lift_grace_ms") == 0) cfg->tap_lift_grace_ms = safe_atoi(v);
            else if (strcmp(key, "natural_scroll") == 0) cfg->natural_scroll = parse_bool(v, 0);
            else if (strcmp(key, "idle_timeout_ms") == 0) cfg->idle_timeout_ms = safe_atoi(v);
            else if (strcmp(key, "max_gesture_ms") == 0) cfg->max_gesture_ms = safe_atoi(v);
            else if (strcmp(key, "min_step_norm") == 0) cfg->min_step_norm = safe_atof(v);
            else if (strcmp(key, "max_volume_pct") == 0) cfg->max_volume_pct = safe_atoi(v);
            else if (strcmp(key, "invert_vol") == 0) cfg->invert_vol = parse_bool(v, 0);
            else if (strcmp(key, "invert_bright") == 0) cfg->invert_bright = parse_bool(v, 0);
            else if (strcmp(key, "log_level") == 0) cfg->log_level = ps_log_parse_level(v);
        }
    }
}

static int parse_toml_file(PrecislideConfig *cfg, const char *path, int depth) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;

    size_t cap = 4096;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        fclose(fp);
        return -1;
    }

    while (len < 1048576) {
        if (len + 4096 > cap) {
            size_t ncap = cap * 2;
            char *nbuf = realloc(buf, ncap);
            if (!nbuf) break;
            buf = nbuf;
            cap = ncap;
        }
        size_t n = fread(buf + len, 1, cap - len, fp);
        len += n;
        if (n == 0) break;
    }
    fclose(fp);

    parse_toml_buffer(cfg, buf, len, path, depth);
    free(buf);
    return 0;
}

static void sanitize_curve(PsCurveConfig *c) {
    if (!isfinite(c->ref_span_mm) || c->ref_span_mm < 15.0) c->ref_span_mm = 15.0;
    if (!isfinite(c->v_low) || c->v_low < 0.0) c->v_low = 0.0;
    if (!isfinite(c->v_high) || c->v_high <= c->v_low) c->v_high = c->v_low + 0.10;
    if (!isfinite(c->gain_min) || c->gain_min < 0.05) c->gain_min = 0.05;
    if (!isfinite(c->gain_max) || c->gain_max < c->gain_min) c->gain_max = c->gain_min;
    if (!isfinite(c->exponent) || c->exponent < 0.1) c->exponent = 1.0;
    if (!isfinite(c->dt_min_sec) || c->dt_min_sec < 0.001) c->dt_min_sec = 0.001;
    if (!isfinite(c->dt_max_sec) || c->dt_max_sec <= c->dt_min_sec) c->dt_max_sec = c->dt_min_sec + 0.020;
}

static void sanitize_config(PrecislideConfig *cfg) {
    if (cfg->idle_timeout_ms < 50) cfg->idle_timeout_ms = 50;
    if (cfg->max_gesture_ms < 200) cfg->max_gesture_ms = 200;
    if (cfg->max_volume_pct < 10) cfg->max_volume_pct = 10;
    if (cfg->max_volume_pct > 150) cfg->max_volume_pct = 150;
    if (!cfg->allow_cursor_passthrough && cfg->min_brightness_pct < 0) cfg->min_brightness_pct = 0;
    if (cfg->min_brightness_pct < 0) cfg->min_brightness_pct = 0;
    if (cfg->min_brightness_pct > 25) cfg->min_brightness_pct = 25;
    if (cfg->bright_dbus_max_hz < 0) cfg->bright_dbus_max_hz = 0;
    if (cfg->bright_dbus_max_hz > 0 && cfg->bright_dbus_max_hz < 5) cfg->bright_dbus_max_hz = 5;
    if (cfg->bright_dbus_max_hz > 250) cfg->bright_dbus_max_hz = 250;
    if (cfg->settle_window_ms < 0) cfg->settle_window_ms = 0;
    if (cfg->settle_window_ms > 150) cfg->settle_window_ms = 150;
    if (cfg->tap_lift_grace_ms < 0) cfg->tap_lift_grace_ms = 0;
    if (cfg->tap_lift_grace_ms > 200) cfg->tap_lift_grace_ms = 200;
    sanitize_curve(&cfg->curve);
    for (int i = 0; i < cfg->gesture_count; i++) {
        if (cfg->gestures[i].has_curve_override) sanitize_curve(&cfg->gestures[i].curve);
    }
}

int ps_config_load(PrecislideConfig *cfg, const char *explicit_path, int load_profile_defaults) {
    if (!cfg) return -1;
    ps_config_defaults(cfg);

    char path[512] = {0};
    int loaded = 0;
    if (explicit_path && *explicit_path) {
        if (parse_toml_file(cfg, explicit_path, 0) != 0) {
            PS_ERR("Cannot open config file %s: %s", explicit_path, strerror(errno));
            return -1;
        }
        snprintf(path, sizeof(path), "%s", explicit_path);
        loaded = 1;
    } else {
        const char *xdg = getenv("XDG_CONFIG_HOME");
        const char *home = getenv("HOME");
        if (xdg && *xdg) {
            snprintf(path, sizeof(path), "%s/precislide/config.toml", xdg);
            loaded = (parse_toml_file(cfg, path, 0) == 0);
        }
        if (!loaded && home && *home) {
            snprintf(path, sizeof(path), "%s/.config/precislide/config.toml", home);
            loaded = (parse_toml_file(cfg, path, 0) == 0);
        }
        if (!loaded) {
            snprintf(path, sizeof(path), "/etc/precislide/config.toml");
            loaded = (parse_toml_file(cfg, path, 0) == 0);
        }
    }

    if (loaded) PS_INFO("Loaded config from %s", path);
    if (load_profile_defaults) populate_default_gestures(cfg);
    sanitize_config(cfg);
    return 0;
}

int ps_config_load_string(PrecislideConfig *cfg, const char *toml_text, size_t len, int load_profile_defaults) {
    if (!cfg) return -1;
    ps_config_defaults(cfg);
    if (toml_text && len > 0) {
        parse_toml_buffer(cfg, toml_text, len, NULL, 0);
    }
    if (load_profile_defaults) populate_default_gestures(cfg);
    sanitize_config(cfg);
    return 0;
}

const PsDeviceRule *ps_config_find_device_rule(const PrecislideConfig *cfg, const char *name, const char *path) {
    if (!cfg) return NULL;
    for (int i = 0; i < cfg->device_rule_count; i++) {
        const PsDeviceRule *dr = &cfg->device_rules[i];
        if ((path && strcmp(dr->device_match, path) == 0) ||
            (name && strstr(name, dr->device_match) != NULL)) {
            return dr;
        }
    }
    return NULL;
}

int ps_config_validate(const PrecislideConfig *cfg, char *report_buf, size_t report_cap, int *warn_count) {
    if (!cfg) return -1;
    int warns = 0;
    int errs = 0;
    size_t off = 0;
    if (report_buf && report_cap > 0) report_buf[0] = '\0';

    for (int i = 0; i < cfg->gesture_count; i++) {
        const PsGestureRule *r = &cfg->gestures[i];
        if (!r->enabled) continue;
        if (r->fingers < 1 || r->fingers > 5) {
            errs++;
            if (report_buf && off + 80 < report_cap) {
                off += (size_t)snprintf(report_buf + off, report_cap - off,
                                        "ERROR gesture[%d] (%s): invalid fingers=%d\n",
                                        i, r->id, r->fingers);
            }
        }
        if (r->fingers == 1 && !cfg->allow_cursor_passthrough &&
            !(cfg->allow_edge_gestures && r->zone != PS_ZONE_FULL && r->zone != PS_ZONE_CENTER)) {
            warns++;
            if (report_buf && off + 120 < report_cap) {
                off += (size_t)snprintf(report_buf + off, report_cap - off,
                                        "WARN gesture[%d] (%s): 1-finger rule disabled unless allow_cursor_passthrough=true\n",
                                        i, r->id);
            }
        }
        if (r->fingers == 2 && !cfg->allow_two_finger &&
            !(cfg->allow_edge_gestures && r->zone != PS_ZONE_FULL && r->zone != PS_ZONE_CENTER)) {
            warns++;
            if (report_buf && off + 120 < report_cap) {
                off += (size_t)snprintf(report_buf + off, report_cap - off,
                                        "WARN gesture[%d] (%s): 2-finger rule disabled unless allow_two_finger=true\n",
                                        i, r->id);
            }
        }
        for (int j = i + 1; j < cfg->gesture_count; j++) {
            const PsGestureRule *o = &cfg->gestures[j];
            if (!o->enabled) continue;
            if (r->type == o->type && r->fingers == o->fingers &&
                r->direction == o->direction && r->zone == o->zone &&
                r->priority == o->priority &&
                strcmp(r->app_pattern, o->app_pattern) == 0 &&
                strcmp(r->profile, o->profile) == 0 &&
                r->modifier_count == o->modifier_count) {
                warns++;
                if (report_buf && off + 128 < report_cap) {
                    off += (size_t)snprintf(report_buf + off, report_cap - off,
                                            "WARN gesture[%d] (%s) shadows or collides with gesture[%d] (%s)\n",
                                            i, r->id, j, o->id);
                }
            }
        }
    }

    if (warn_count) *warn_count = warns;
    return errs > 0 ? -1 : 0;
}
