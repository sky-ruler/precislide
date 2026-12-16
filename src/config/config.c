#define _POSIX_C_SOURCE 200809L
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char *trim_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static void strip_comment_and_quotes(char *val) {
    size_t len = strlen(val);
    int in_quotes = 0;
    char quote_char = 0;
    for (size_t i = 0; i < len; i++) {
        if (!in_quotes && (val[i] == '"' || val[i] == '\'')) {
            in_quotes = 1;
            quote_char = val[i];
        } else if (in_quotes && val[i] == quote_char) {
            in_quotes = 0;
        } else if (!in_quotes && val[i] == '#') {
            val[i] = '\0';
            break;
        }
    }
    val = trim_ws(val);
    len = strlen(val);
    if (len >= 2 && ((val[0] == '"' && val[len - 1] == '"') || (val[0] == '\'' && val[len - 1] == '\''))) {
        val[len - 1] = '\0';
        memmove(val, val + 1, len - 1);
    }
}

static int parse_bool(const char *val, int fallback) {
    if (strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0 || strcasecmp(val, "yes") == 0) return 1;
    if (strcasecmp(val, "false") == 0 || strcmp(val, "0") == 0 || strcasecmp(val, "no") == 0) return 0;
    return fallback;
}

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0 || !src) return;
    snprintf(dst, cap, "%s", src);
}

void config_defaults(PrecislideConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));

    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime) runtime = "/tmp";
    snprintf(cfg->socket_path, sizeof(cfg->socket_path), "%s/precislide.sock", runtime);
    copy_str(cfg->device, sizeof(cfg->device), "auto");
    cfg->idle_timeout_ms = 350;
    cfg->max_gesture_ms = 2000;
    cfg->min_step_norm = 0.0005;
    cfg->max_volume_pct = 100;
    cfg->invert_vol = 0;
    cfg->invert_bright = 0;
    cfg->log_level = PRECISLIDE_LOG_INFO;

    curve_config_defaults(&cfg->curve);

    copy_str(cfg->audio_backend, sizeof(cfg->audio_backend), "auto");
    copy_str(cfg->bright_backend, sizeof(cfg->bright_backend), "auto");
    copy_str(cfg->osd_backend, sizeof(cfg->osd_backend), "auto");
    copy_str(cfg->backlight_device, sizeof(cfg->backlight_device), "auto");
}

static void apply_kv(PrecislideConfig *cfg, const char *section, const char *key, const char *val) {
    if (strcmp(section, "general") == 0 || strcmp(section, "") == 0) {
        if (strcmp(key, "socket_path") == 0) copy_str(cfg->socket_path, sizeof(cfg->socket_path), val);
        else if (strcmp(key, "device") == 0) copy_str(cfg->device, sizeof(cfg->device), val);
        else if (strcmp(key, "idle_timeout_ms") == 0) cfg->idle_timeout_ms = atoi(val);
        else if (strcmp(key, "max_gesture_ms") == 0) cfg->max_gesture_ms = atoi(val);
        else if (strcmp(key, "min_step_norm") == 0) cfg->min_step_norm = atof(val);
        else if (strcmp(key, "max_volume_pct") == 0) cfg->max_volume_pct = atoi(val);
        else if (strcmp(key, "invert_vol") == 0) cfg->invert_vol = parse_bool(val, cfg->invert_vol);
        else if (strcmp(key, "invert_bright") == 0) cfg->invert_bright = parse_bool(val, cfg->invert_bright);
        else if (strcmp(key, "log_level") == 0) cfg->log_level = precislide_log_parse_level(val);
    } else if (strcmp(section, "curve") == 0) {
        if (strcmp(key, "units_mode") == 0 || strcmp(key, "mode") == 0) cfg->curve.units_mode = curve_parse_units_mode(val);
        else if (strcmp(key, "ref_span_mm") == 0) cfg->curve.ref_span_mm = atof(val);
        else if (strcmp(key, "v_low") == 0) cfg->curve.v_low = atof(val);
        else if (strcmp(key, "v_high") == 0) cfg->curve.v_high = atof(val);
        else if (strcmp(key, "gain_min") == 0) cfg->curve.gain_min = atof(val);
        else if (strcmp(key, "gain_max") == 0) cfg->curve.gain_max = atof(val);
        else if (strcmp(key, "dt_min_ms") == 0) cfg->curve.dt_min_sec = atof(val) / 1000.0;
        else if (strcmp(key, "dt_max_ms") == 0) cfg->curve.dt_max_sec = atof(val) / 1000.0;
    } else if (strcmp(section, "backends") == 0) {
        if (strcmp(key, "audio") == 0) copy_str(cfg->audio_backend, sizeof(cfg->audio_backend), val);
        else if (strcmp(key, "brightness") == 0) copy_str(cfg->bright_backend, sizeof(cfg->bright_backend), val);
        else if (strcmp(key, "osd") == 0) copy_str(cfg->osd_backend, sizeof(cfg->osd_backend), val);
        else if (strcmp(key, "backlight_device") == 0) copy_str(cfg->backlight_device, sizeof(cfg->backlight_device), val);
    }
}

static void sanitize_config(PrecislideConfig *cfg) {
    if (cfg->idle_timeout_ms < 50) cfg->idle_timeout_ms = 50;
    if (cfg->max_gesture_ms < 200) cfg->max_gesture_ms = 200;
    if (cfg->max_volume_pct < 10) cfg->max_volume_pct = 10;
    if (cfg->max_volume_pct > 150) cfg->max_volume_pct = 150;
    if (cfg->curve.ref_span_mm < 15.0) cfg->curve.ref_span_mm = 15.0;
    if (cfg->curve.v_high <= cfg->curve.v_low) cfg->curve.v_high = cfg->curve.v_low + 0.10;
    if (cfg->curve.gain_min < 0.05) cfg->curve.gain_min = 0.05;
    if (cfg->curve.gain_max < cfg->curve.gain_min) cfg->curve.gain_max = cfg->curve.gain_min;
    if (cfg->curve.dt_min_sec < 0.001) cfg->curve.dt_min_sec = 0.001;
    if (cfg->curve.dt_max_sec <= cfg->curve.dt_min_sec) cfg->curve.dt_max_sec = cfg->curve.dt_min_sec + 0.020;
}

int config_load(PrecislideConfig *cfg, const char *explicit_path) {
    if (!cfg) return -1;
    config_defaults(cfg);

    char path[512] = {0};
    FILE *fp = NULL;

    if (explicit_path && *explicit_path) {
        snprintf(path, sizeof(path), "%s", explicit_path);
        fp = fopen(path, "r");
        if (!fp) {
            PS_ERR("Cannot open config file %s: %s", path, strerror(errno));
            return -1;
        }
    } else {
        const char *xdg_cfg = getenv("XDG_CONFIG_HOME");
        const char *home = getenv("HOME");
        if (xdg_cfg && *xdg_cfg) {
            snprintf(path, sizeof(path), "%s/precislide/config.toml", xdg_cfg);
            fp = fopen(path, "r");
        }
        if (!fp && home && *home) {
            snprintf(path, sizeof(path), "%s/.config/precislide/config.toml", home);
            fp = fopen(path, "r");
        }
        if (!fp) {
            snprintf(path, sizeof(path), "/etc/precislide/config.toml");
            fp = fopen(path, "r");
        }
        if (!fp) {
            sanitize_config(cfg);
            return 0;
        }
    }

    char line[512];
    char section[64] = "";
    while (fgets(line, sizeof(line), fp)) {
        char *s = trim_ws(line);
        if (*s == '\0' || *s == '#') continue;

        if (*s == '[') {
            char *end = strchr(s + 1, ']');
            if (end) {
                *end = '\0';
                snprintf(section, sizeof(section), "%s", trim_ws(s + 1));
            }
            continue;
        }

        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim_ws(s);
        char *val = trim_ws(eq + 1);
        strip_comment_and_quotes(val);
        val = trim_ws(val);
        apply_kv(cfg, section, key, val);
    }

    fclose(fp);
    sanitize_config(cfg);
    PS_INFO("Loaded config from %s", path);
    return 0;
}
