#ifndef PRECISLIDE_CONFIG_H
#define PRECISLIDE_CONFIG_H

#include "precislide.h"
#include "curve.h"

typedef struct {
    char socket_path[108];
    char device[128];
    int idle_timeout_ms;
    int max_gesture_ms;
    double min_step_norm;
    int max_volume_pct;
    int invert_vol;
    int invert_bright;
    PrecislideLogLevel log_level;

    CurveConfig curve;

    char audio_backend[32];
    char bright_backend[32];
    char osd_backend[32];
    char backlight_device[64];
} PrecislideConfig;

void config_defaults(PrecislideConfig *cfg);

/*
 * Resolves default config path (~/.config/precislide/config.toml or /etc/precislide/config.toml)
 * if explicit_path is NULL, and parses key=value / [section] entries.
 * Returns 0 on success or when optional default file does not exist; -1 if explicit_path fails to open.
 */
int config_load(PrecislideConfig *cfg, const char *explicit_path);

#endif
