#define _POSIX_C_SOURCE 200809L
#include "precislide/actions.h"
#include "precislide/backends.h"
#include "precislide/config.h"
#include "precislide/curve.h"
#include "precislide/filter.h"
#include "precislide/gesture.h"
#include "precislide/input.h"
#include "precislide/ipc.h"
#include "precislide/log.h"
#include "precislide/types.h"
#include "precislide/worker.h"

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    const PrecislideConfig *cfg;
    PsAudioBackend *audio;
    PsBrightBackend *bright;
    pthread_mutex_t ext_mu;
    PsBrightBackend *bright_ext;
    PsBrightBackend *bright_kbd;
    PsOsdBackend *osd;
    PsActionDispatcher *actions;
    PsAsyncWorker *worker;
    PsIpcStreamHub *stream_hub;

    /* Active continuous session state */
    int active;
    int dry_run;
    PsTargetKind target_kind;
    char custom_path[192];
    char app_filter[64];
    PsFocusSnapshot focus;
    const PsGestureRule *rule;
    double target_pct;
    double max_pct;
    double min_pct;
    int last_sent_int;
    double last_sent_raw;
    int last_osd_pct;
    long long last_bright_dbus_ms;
    long long last_osd_ms;
    double last_vel;
    int osd_silent;
    char osd_icon[64];
    char osd_label[64];

    /* Capped exponential retry state for boot startup races */
    long long next_audio_retry_ms;
    int audio_backoff_ms;
    long long next_bright_retry_ms;
    int bright_backoff_ms;
    long long next_osd_retry_ms;
    int osd_backoff_ms;

    /* Cached IPC-override slider timing */
    PsOneEuroFilter ipc_filter;
    double ipc_prev_x;
    double ipc_prev_y;
    double ipc_pad_w_mm;
    double ipc_pad_h_mm;
    int ipc_dir_sign;
    int ipc_dev;
    long long ipc_start_ms;
    long long ipc_last_ms;
} DaemonState;

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload = 0;

static void handle_sig(int sig) {
    if (sig == SIGHUP) g_reload = 1;
    else g_running = 0;
}

static void print_usage(const char *argv0) {
    printf("Usage: %s [OPTIONS]\n"
           "Universal Precision Touchpad Gesture & Continuous Slider Daemon (v%s)\n\n"
           "Options:\n"
           "  -c, --config <path>   Load explicit TOML config file\n"
           "  -d, --device <filter> Touchpad path (/dev/input/eventN) or name substring\n"
           "  -s, --socket <path>   Override UNIX control socket path\n"
           "      --list-devices    List discovered multitouch touchpads and exit\n"
           "      --probe           Probe hardware, uinput, and backends and exit\n"
           "      --validate        Validate configuration & rule conflicts and exit\n"
           "      --doctor          Run conflict, permission, and backend health checks\n"
           "      --monitor         Live dry-run touchpad gesture & velocity monitor\n"
           "      --bench <frames>  Run synthetic hot-loop latency benchmark\n"
           "  -v, --version         Show version and exit\n"
           "  -h, --help            Show this help message\n",
           argv0, PRECISLIDE_VERSION);
}

enum {
    WORKER_JOB_DDC_BRIGHT = 0,
    WORKER_JOB_KBD_BRIGHT = 1,
    WORKER_JOB_MPRIS_SEEK = 2,
    WORKER_JOB_INIT_DDC   = 3
};

static PsBrightBackend *get_bright_ext(DaemonState *st) {
    if (!st) return NULL;
    pthread_mutex_lock(&st->ext_mu);
    PsBrightBackend *b = st->bright_ext;
    pthread_mutex_unlock(&st->ext_mu);
    return b;
}

static int bright_ext_has(DaemonState *st) {
    if (!st) return 0;
    pthread_mutex_lock(&st->ext_mu);
    int ok = (st->bright_ext != NULL && strcmp(st->bright_ext->name, "none") != 0);
    pthread_mutex_unlock(&st->ext_mu);
    return ok;
}

static int bright_ext_fetch(DaemonState *st, double *cur) {
    if (!st || !cur) return -1;
    pthread_mutex_lock(&st->ext_mu);
    int rc = (st->bright_ext && st->bright_ext->fetch)
             ? st->bright_ext->fetch(st->bright_ext, cur)
             : -1;
    pthread_mutex_unlock(&st->ext_mu);
    return rc;
}

static int bright_ext_list_monitors(DaemonState *st, PsMonitorEntry *out, int cap) {
    if (!st || !out || cap <= 0) return 0;
    pthread_mutex_lock(&st->ext_mu);
    int n = (st->bright_ext && st->bright_ext->list_monitors)
            ? st->bright_ext->list_monitors(st->bright_ext, out, cap)
            : 0;
    pthread_mutex_unlock(&st->ext_mu);
    return n;
}

static void async_worker_cb(void *ctx, int job_type, int value) {
    DaemonState *st = (DaemonState *)ctx;
    if (!st) return;
    if (job_type == WORKER_JOB_INIT_DDC) {
        /* Destroy previous singleton context under ext_mu before probing so old == next never clobbers new ctx */
        pthread_mutex_lock(&st->ext_mu);
        PsBrightBackend *old = st->bright_ext;
        st->bright_ext = NULL;
        if (old && old->destroy) old->destroy(old);
        pthread_mutex_unlock(&st->ext_mu);

        PsBrightBackend *next = ps_bright_select_ext(st->cfg);
        pthread_mutex_lock(&st->ext_mu);
        st->bright_ext = next;
        pthread_mutex_unlock(&st->ext_mu);
        return;
    }
    if (job_type == WORKER_JOB_DDC_BRIGHT) {
        PsBrightBackend *b = get_bright_ext(st);
        if (b && b->apply) b->apply(b, (double)value);
    } else if (job_type == WORKER_JOB_KBD_BRIGHT && st->bright_kbd && st->bright_kbd->apply) {
        st->bright_kbd->apply(st->bright_kbd, (double)value);
    } else if (job_type == WORKER_JOB_MPRIS_SEEK) {
        ps_actions_mpris_seek((long long)value * 1000LL);
    }
}

static void lazy_retry_backends(DaemonState *st, long long t_now) {
    if (strcmp(st->audio->name, "none") == 0 && strcmp(st->cfg->audio_backend, "none") != 0 &&
        t_now >= st->next_audio_retry_ms) {
        st->audio = ps_audio_select(st->cfg);
        if (strcmp(st->audio->name, "none") == 0) {
            st->audio_backoff_ms = (st->audio_backoff_ms > 0) ? st->audio_backoff_ms * 2 : 100;
            if (st->audio_backoff_ms > 2000) st->audio_backoff_ms = 2000;
            st->next_audio_retry_ms = t_now + st->audio_backoff_ms;
        }
    }
    if (strcmp(st->bright->name, "none") == 0 && strcmp(st->cfg->bright_backend, "none") != 0 &&
        t_now >= st->next_bright_retry_ms) {
        st->bright = ps_bright_select(st->cfg);
        if (strcmp(st->bright->name, "none") == 0) {
            st->bright_backoff_ms = (st->bright_backoff_ms > 0) ? st->bright_backoff_ms * 2 : 100;
            if (st->bright_backoff_ms > 2000) st->bright_backoff_ms = 2000;
            st->next_bright_retry_ms = t_now + st->bright_backoff_ms;
        }
    }
    if (strcmp(st->osd->name, "none") == 0 && strcmp(st->cfg->osd_backend, "none") != 0 &&
        t_now >= st->next_osd_retry_ms) {
        st->osd = ps_osd_select(st->cfg);
        if (strcmp(st->osd->name, "none") == 0) {
            st->osd_backoff_ms = (st->osd_backoff_ms > 0) ? st->osd_backoff_ms * 2 : 100;
            if (st->osd_backoff_ms > 2000) st->osd_backoff_ms = 2000;
            st->next_osd_retry_ms = t_now + st->osd_backoff_ms;
        }
    }
}

static int slider_begin(DaemonState *st, PsTargetKind target, const char *custom_path,
                        const PsGestureRule *rule, long long t_now) {
    lazy_retry_backends(st, t_now);

    double cur = 50.0;
    double min_p = 0.0, max_p = 100.0;

    ps_ctx_get_snapshot(&st->focus);

    if (target == PS_TARGET_VOL) {
        if (!st->audio || st->audio->fetch(st->audio, &cur) != 0) return -1;
        max_p = (rule && rule->max_val > 0.0) ? rule->max_val : (double)st->cfg->max_volume_pct;
        cur = ps_scale_from_device(cur, max_p, st->cfg->audio_scale, 1.8);
    } else if (target == PS_TARGET_MIC) {
        if (!st->audio || !st->audio->fetch_mic || st->audio->fetch_mic(st->audio, &cur) != 0) return -1;
    } else if (target == PS_TARGET_APP_VOL) {
        const char *filt = (custom_path && *custom_path) ? custom_path : "focused";
        snprintf(st->app_filter, sizeof(st->app_filter), "%s", filt);
        if (!st->audio || !st->audio->fetch_app ||
            st->audio->fetch_app(st->audio, st->app_filter, st->focus.pid, st->focus.app, &cur) != 0) {
            return -1;
        }
        max_p = (rule && rule->max_val > 0.0) ? rule->max_val : (double)st->cfg->max_volume_pct;
        cur = ps_scale_from_device(cur, max_p, st->cfg->audio_scale, 1.8);
    } else if (target == PS_TARGET_BRIGHT) {
        if (!st->bright || st->bright->fetch(st->bright, &cur) != 0) return -1;
        min_p = (rule && rule->min_val > 0.0) ? rule->min_val : (double)st->cfg->min_brightness_pct;
        max_p = (rule && rule->max_val > 0.0) ? rule->max_val : 100.0;
        cur = ps_scale_from_device(cur, max_p, st->cfg->bright_scale, 1.8);
    } else if (target == PS_TARGET_BRIGHT_EXT) {
        if (bright_ext_fetch(st, &cur) != 0) return -1;
    } else if (target == PS_TARGET_KBD_BRIGHT) {
        if (!st->bright_kbd || st->bright_kbd->fetch(st->bright_kbd, &cur) != 0) return -1;
    } else if (target == PS_TARGET_MEDIA_SCRUB) {
        cur = 50.0;
    } else if (target == PS_TARGET_ZOOM) {
        cur = 50.0;
        min_p = 0.0;
        max_p = 100.0;
    } else if (target == PS_TARGET_PIPE || target == PS_TARGET_UNIX) {
        cur = 50.0;
        if (custom_path) snprintf(st->custom_path, sizeof(st->custom_path), "%s", custom_path);
    } else {
        return -1;
    }

    st->active = 1;
    st->target_kind = target;
    st->rule = rule;
    st->target_pct = cur;
    st->min_pct = min_p;
    st->max_pct = max_p;
    st->last_sent_int = (int)llround(cur);
    st->last_sent_raw = cur;
    st->last_osd_pct = st->last_sent_int;
    st->osd_silent = rule ? rule->osd_silent : 0;
    if (rule && rule->osd_icon[0]) snprintf(st->osd_icon, sizeof(st->osd_icon), "%s", rule->osd_icon);
    else st->osd_icon[0] = '\0';
    if (rule && rule->osd_label[0]) snprintf(st->osd_label, sizeof(st->osd_label), "%s", rule->osd_label);
    else st->osd_label[0] = '\0';

    if (rule && rule->on_begin_cmd[0]) ps_actions_exec_async(rule->on_begin_cmd);
    return 0;
}

static void apply_audio_slider(DaemonState *st, double step_pct, int q_pct,
                               int delta_sign, long long t_now, int force_flush,
                               int is_app) {
    if (!st->audio) return;
    double dev_pct = ps_scale_to_device(
        (step_pct > 0.5) ? (double)q_pct : st->target_pct,
        st->max_pct, st->cfg->audio_scale, 1.8);
    int dev_int = (int)llround(dev_pct);
    int raw_capable = (st->audio->native_max > 100 && step_pct <= 0.5);

    if (raw_capable) {
        double thresh = force_flush ? 0.01 : 0.20;
        if (fabs(dev_pct - st->last_sent_raw) >= thresh) {
            st->last_sent_raw = dev_pct;
            if (!st->dry_run) {
                if (is_app && st->audio->apply_app) {
                    st->audio->apply_app(st->audio, st->app_filter, st->focus.pid,
                                         st->focus.app, dev_pct, delta_sign);
                } else if (!is_app && st->audio->apply) {
                    st->audio->apply(st->audio, dev_pct, delta_sign);
                }
            }
        }
    } else if (dev_int != st->last_sent_int) {
        st->last_sent_raw = (double)dev_int;
        if (!st->dry_run) {
            if (is_app && st->audio->apply_app) {
                st->audio->apply_app(st->audio, st->app_filter, st->focus.pid,
                                     st->focus.app, (double)dev_int, delta_sign);
            } else if (!is_app && st->audio->apply) {
                st->audio->apply(st->audio, (double)dev_int, delta_sign);
            }
        }
    }
    st->last_sent_int = dev_int;

    /* Cap OSD D-Bus updates at ~60 Hz during motion, then flush exact final pct on lift */
    if (!st->dry_run && st->osd && !st->osd_silent && dev_int != st->last_osd_pct &&
        (force_flush || (t_now - st->last_osd_ms) >= 16)) {
        st->last_osd_pct = dev_int;
        st->last_osd_ms = t_now;
        const char *lbl = (is_app && st->focus.app[0]) ? st->focus.app : st->osd_label;
        st->osd->show_volume(st->osd, dev_int, st->osd_icon, lbl);
    }
}

static void slider_apply_delta(DaemonState *st, double norm_d, double dt_sec,
                               long long t_now, int force_flush) {
    if (!st->active) return;
    const PsCurveConfig *curve = (st->rule && st->rule->has_curve_override)
                                 ? &st->rule->curve : &st->cfg->curve;
    double vel = 0.0;
    double dp = ps_curve_apply(curve, norm_d, dt_sec, &vel);
    st->last_vel = vel;
    st->target_pct += dp;

    double step_pct = st->rule ? st->rule->step_pct : 0.0;
    int wrap = st->rule ? st->rule->wrap : 0;
    if (wrap && st->max_pct > st->min_pct) {
        double span = st->max_pct - st->min_pct;
        while (st->target_pct > st->max_pct) st->target_pct -= span;
        while (st->target_pct < st->min_pct) st->target_pct += span;
    } else {
        if (st->target_pct < st->min_pct) st->target_pct = st->min_pct;
        if (st->target_pct > st->max_pct) st->target_pct = st->max_pct;
    }

    int q_pct = ps_quantize_step(st->target_pct, st->last_sent_int,
                                 step_pct, st->min_pct, st->max_pct, wrap);
    int delta_sign = (dp > 0.0) ? 1 : (dp < 0.0 ? -1 : 0);

    if (st->target_kind == PS_TARGET_VOL && st->audio) {
        apply_audio_slider(st, step_pct, q_pct, delta_sign, t_now, force_flush, 0);
    } else if (st->target_kind == PS_TARGET_MIC && st->audio && st->audio->apply_mic) {
        int dev_int = q_pct;
        if (dev_int != st->last_sent_int) {
            st->last_sent_int = dev_int;
            st->last_sent_raw = (double)dev_int;
            if (!st->dry_run) st->audio->apply_mic(st->audio, (double)dev_int, delta_sign);
        }
    } else if (st->target_kind == PS_TARGET_APP_VOL && st->audio && st->audio->apply_app) {
        apply_audio_slider(st, step_pct, q_pct, delta_sign, t_now, force_flush, 1);
    } else if (st->target_kind == PS_TARGET_BRIGHT && st->bright) {
        double dev_pct = ps_scale_to_device(
            (step_pct > 0.5) ? (double)q_pct : st->target_pct,
            st->max_pct, st->cfg->bright_scale, 1.8);
        int dev_int = (int)llround(dev_pct);
        int raw_capable = (st->bright->native_max > 100 && !st->bright->handles_native_osd && step_pct <= 0.5);

        if (raw_capable) {
            if (force_flush || fabs(dev_pct - st->last_sent_raw) >= 0.20) {
                st->last_sent_raw = dev_pct;
                if (!st->dry_run) st->bright->apply(st->bright, dev_pct);
            }
            if ((dev_int != st->last_sent_int || force_flush) && st->osd && !st->osd_silent &&
                (t_now - st->last_osd_ms) >= 16) {
                st->last_sent_int = dev_int;
                st->last_osd_ms = t_now;
                if (!st->dry_run) st->osd->show_brightness(st->osd, dev_int, st->osd_icon, st->osd_label);
            } else if (dev_int != st->last_sent_int) {
                st->last_sent_int = dev_int;
            }
        } else {
            long long min_dbus_ms = (st->cfg->bright_dbus_max_hz > 0)
                                    ? (1000 / st->cfg->bright_dbus_max_hz)
                                    : 0;
            if (dev_int != st->last_sent_int &&
                (force_flush || min_dbus_ms == 0 || (t_now - st->last_bright_dbus_ms) >= min_dbus_ms)) {
                st->last_sent_int = dev_int;
                st->last_sent_raw = (double)dev_int;
                st->last_bright_dbus_ms = t_now;
                if (!st->dry_run) {
                    st->bright->apply(st->bright, (double)dev_int);
                    if (st->osd && !st->osd_silent && !st->bright->handles_native_osd) {
                        st->osd->show_brightness(st->osd, dev_int, st->osd_icon, st->osd_label);
                    }
                }
            }
        }
    } else if (st->target_kind == PS_TARGET_BRIGHT_EXT && bright_ext_has(st)) {
        if (q_pct != st->last_sent_int) {
            st->last_sent_int = q_pct;
            st->last_sent_raw = (double)q_pct;
            if (!st->dry_run && st->worker) {
                ps_worker_submit(st->worker, WORKER_JOB_DDC_BRIGHT, q_pct);
            }
        }
    } else if (st->target_kind == PS_TARGET_KBD_BRIGHT && st->bright_kbd) {
        if (q_pct != st->last_sent_int) {
            st->last_sent_int = q_pct;
            st->last_sent_raw = (double)q_pct;
            if (!st->dry_run && st->worker) {
                ps_worker_submit(st->worker, WORKER_JOB_KBD_BRIGHT, q_pct);
            }
        }
    } else if (st->target_kind == PS_TARGET_MEDIA_SCRUB) {
        int seek_ms = (int)llround(dp * 600.0);
        if (seek_ms != 0 && !st->dry_run && st->worker) {
            ps_worker_submit(st->worker, WORKER_JOB_MPRIS_SEEK, seek_ms);
        }
        st->last_sent_int = q_pct;
    } else if (st->target_kind == PS_TARGET_ZOOM) {
        int steps = q_pct - st->last_sent_int;
        if (steps != 0) {
            if (!st->dry_run && st->actions) {
                uint16_t combo[2] = {KEY_LEFTCTRL, (steps > 0) ? KEY_EQUAL : KEY_MINUS};
                int nrep = (steps > 0) ? steps : -steps;
                if (nrep > 6) nrep = 6;
                for (int i = 0; i < nrep; i++) {
                    ps_actions_press_combo(st->actions, combo, 2);
                }
            }
            st->last_sent_int = q_pct;
        }
    } else if (st->target_kind == PS_TARGET_PIPE || st->target_kind == PS_TARGET_UNIX) {
        double v01 = (st->max_pct > st->min_pct)
                     ? (st->target_pct - st->min_pct) / (st->max_pct - st->min_pct)
                     : 0.0;
        if (!st->dry_run) ps_actions_write_custom_stream(st->target_kind, st->custom_path, v01);
        st->last_sent_int = q_pct;
    }
}

static void slider_end(DaemonState *st, int canceled, long long t_now) {
    if (!st->active) return;
    if (!canceled) slider_apply_delta(st, 0.0, 0.016, t_now, 1);
    if (st->rule) {
        if (canceled && st->rule->on_cancel_cmd[0]) ps_actions_exec_async(st->rule->on_cancel_cmd);
        else if (!canceled && st->rule->on_end_cmd[0]) ps_actions_exec_async(st->rule->on_end_cmd);
    }
    st->active = 0;
    st->rule = NULL;
}

static void execute_gesture_output(DaemonState *st, const PsGestureOutput *ev, long long t_now) {
    const PsGestureRule *r = ev->rule;
    switch (ev->kind) {
    case PS_GEV_SLIDER_START:
        if (r && r->action == PS_ACTION_SLIDER) slider_begin(st, r->target_kind, r->target_str, r, t_now);
        break;
    case PS_GEV_SLIDER_DELTA:
        slider_apply_delta(st, ev->norm_d, ev->dt_sec, t_now, 0);
        break;
    case PS_GEV_HOLD_START:
        if (r && r->hold_key_count > 0) ps_actions_hold_keys(st->actions, r->hold_keys, r->hold_key_count);
        break;
    case PS_GEV_HOLD_STEP:
        if (r) {
            if (ev->step_dir > 0.0 && r->step_pos_count > 0) {
                ps_actions_press_combo(st->actions, r->step_pos_keys, r->step_pos_count);
            } else if (ev->step_dir < 0.0 && r->step_neg_count > 0) {
                ps_actions_press_combo(st->actions, r->step_neg_keys, r->step_neg_count);
            }
        }
        break;
    case PS_GEV_REL_SCROLL:
        if (r) {
            int vert = (r->direction == PS_DIR_UP_DOWN || r->direction == PS_DIR_UP ||
                        r->direction == PS_DIR_DOWN || r->target_kind == PS_TARGET_SCROLL_V);
            int delta = (int)llround(ev->step_dir * 20.0);
            if (delta != 0) ps_actions_rel_scroll(st->actions, vert, delta);
        }
        break;
    case PS_GEV_TRIGGER:
        if (r) {
            if (r->action == PS_ACTION_KEY && r->key_count > 0) {
                ps_actions_press_combo(st->actions, r->keys, r->key_count);
            } else if (r->action == PS_ACTION_MOUSE_BTN) {
                uint16_t btn = BTN_MIDDLE;
                if (r->key_count > 0) btn = r->keys[0];
                else if (r->target_str[0]) {
                    uint16_t parsed = ps_actions_parse_key(r->target_str);
                    if (parsed) btn = parsed;
                }
                ps_actions_press_combo(st->actions, &btn, 1);
            } else if (r->action == PS_ACTION_MPRIS) {
                ps_actions_mpris(r->target_str);
            } else if (r->action == PS_ACTION_EXEC) {
                ps_actions_exec_async(r->target_str);
            }
        }
        break;
    case PS_GEV_END:
        ps_actions_release_all_keys(st->actions);
        slider_end(st, 0, t_now);
        break;
    case PS_GEV_NONE:
        break;
    }
}

static int target_is_vertical(PsTargetKind t) {
    return (t == PS_TARGET_VOL || t == PS_TARGET_MIC ||
            t == PS_TARGET_APP_VOL || t == PS_TARGET_SCROLL_V ||
            t == PS_TARGET_KBD_BRIGHT);
}

static const char *target_kind_name(PsTargetKind t) {
    switch (t) {
    case PS_TARGET_VOL: return "vol";
    case PS_TARGET_BRIGHT: return "bright";
    case PS_TARGET_MIC: return "mic";
    case PS_TARGET_APP_VOL: return "app_vol";
    case PS_TARGET_BRIGHT_EXT: return "bright_ext";
    case PS_TARGET_KBD_BRIGHT: return "kbd_bright";
    case PS_TARGET_MEDIA_SCRUB: return "media_scrub";
    case PS_TARGET_SCROLL_V: return "scroll_v";
    case PS_TARGET_SCROLL_H: return "scroll_h";
    case PS_TARGET_ZOOM: return "zoom";
    case PS_TARGET_PIPE: return "pipe";
    case PS_TARGET_UNIX: return "unix";
    default: return "none";
    }
}

typedef struct {
    DaemonState *st;
    PsInputManager *im;
    PsGestureEngine *ge;
    PsOperationMode eff_mode;
} StreamHandlerCtx;

static void append_json_escaped(char *buf, size_t cap, size_t *off, const char *s) {
    if (!buf || !off || !s) return;
    while (*s && *off + 4 < cap) {
        char c = *s++;
        if (c == '"' || c == '\\') {
            buf[(*off)++] = '\\';
            buf[(*off)++] = c;
        } else if ((unsigned char)c >= 0x20) {
            buf[(*off)++] = c;
        }
    }
    buf[*off] = '\0';
}

static void build_targets_json(const StreamHandlerCtx *sh, char *buf, size_t cap) {
    size_t off = 0;
    DaemonState *st = sh->st;
    PsInputManager *im = sh->im;
    PsFocusSnapshot focus = {0};
    ps_ctx_get_snapshot(&focus);

    off += (size_t)snprintf(buf + off, cap - off,
                            "{\"op\":\"targets\",\"version\":\"%s\",\"focus\":{\"app\":\"",
                            PRECISLIDE_VERSION);
    append_json_escaped(buf, cap, &off, focus.app);
    off += (size_t)snprintf(buf + off, cap - off, "\",\"pid\":%d},\"audio_backend\":\"%s\",\"streams\":[",
                            focus.pid, st->audio ? st->audio->name : "none");

    PsAudioEntry aentries[PS_AUDIO_MAX_ENTRIES];
    int ac = (st->audio && st->audio->list_entries)
             ? st->audio->list_entries(st->audio, aentries, PS_AUDIO_MAX_ENTRIES) : 0;
    int first = 1;
    for (int i = 0; i < ac && off + 160 < cap; i++) {
        if (!aentries[i].is_stream) continue;
        off += (size_t)snprintf(buf + off, cap - off, "%s{\"id\":%u,\"pid\":%d,\"pct\":%d,\"app\":\"",
                                first ? "" : ",", aentries[i].id, aentries[i].pid,
                                (int)llround(aentries[i].pct));
        append_json_escaped(buf, cap, &off, aentries[i].app_name);
        off += (size_t)snprintf(buf + off, cap - off, "\"}");
        first = 0;
    }

    off += (size_t)snprintf(buf + off, cap - off, "],\"monitors\":[");
    int mfirst = 1;
    double bcur = 0.0;
    if (st->bright && st->bright->fetch(st->bright, &bcur) == 0 && off + 128 < cap) {
        off += (size_t)snprintf(buf + off, cap - off, "{\"id\":\"internal\",\"label\":\"%s\",\"pct\":%d,\"ext\":false}",
                                st->bright->name, (int)llround(bcur));
        mfirst = 0;
    }
    PsMonitorEntry mons[8];
    int mc = bright_ext_list_monitors(st, mons, 8);
    for (int i = 0; i < mc && off + 128 < cap; i++) {
        off += (size_t)snprintf(buf + off, cap - off, "%s{\"id\":\"%s\",\"label\":\"",
                                mfirst ? "" : ",", mons[i].id);
        append_json_escaped(buf, cap, &off, mons[i].label);
        off += (size_t)snprintf(buf + off, cap - off, "\",\"pct\":%d,\"ext\":true}", (int)llround(mons[i].pct));
        mfirst = 0;
    }

    char players[256] = "";
    ps_actions_mpris_list(players, sizeof(players));
    off += (size_t)snprintf(buf + off, cap - off,
                            "],\"kbd_backlight\":\"%s\",\"mpris\":\"%s\",\"touchpads\":[",
                            st->bright_kbd ? st->bright_kbd->name : "none", players);
    for (int i = 0; i < im->count && off + 128 < cap; i++) {
        double w = 100.0, h = 70.0;
        ps_input_compute_geometry(&im->devs[i], NULL, NULL, &w, &h, NULL, NULL, NULL);
        off += (size_t)snprintf(buf + off, cap - off, "%s{\"path\":\"%s\",\"name\":\"",
                                i == 0 ? "" : ",", im->devs[i].path);
        append_json_escaped(buf, cap, &off, im->devs[i].name);
        off += (size_t)snprintf(buf + off, cap - off, "\",\"w_mm\":%.1f,\"h_mm\":%.1f,\"bt\":%d}",
                                w, h, im->devs[i].is_bluetooth);
    }
    snprintf(buf + off, cap - off, "]}\n");
}

static void stream_line_cb(void *ctx, PsIpcStreamClient *cli, const char *line) {
    StreamHandlerCtx *sh = (StreamHandlerCtx *)ctx;
    if (!sh || !cli || !line) return;
    PsIpcStreamOp op;
    if (ps_ipc_parse_stream_op(line, &op) != 0) return;

    if (op.kind == PS_STREAM_HELLO) {
        char resp[640];
        char peers[128] = "";
        int peer_cnt = ps_ctx_detect_competing_daemons(peers, sizeof(peers));
        PsBrightBackend *bext = get_bright_ext(sh->st);
        int n = snprintf(resp, sizeof(resp),
                         "{\"op\":\"hello\",\"version\":\"%s\",\"mode\":\"%s\","
                         "\"audio\":\"%s\",\"bright\":\"%s\",\"bright_ext\":\"%s\","
                         "\"kbd_bright\":\"%s\",\"osd\":\"%s\",\"touchpads\":%d,"
                         "\"uinput\":%d,\"peers\":%d}\n",
                         PRECISLIDE_VERSION,
                         sh->eff_mode == PS_MODE_HYBRID ? "hybrid" :
                         sh->eff_mode == PS_MODE_IPC_ONLY ? "ipc_only" : "standalone",
                         sh->st->audio ? sh->st->audio->name : "none",
                         sh->st->bright ? sh->st->bright->name : "none",
                         bext ? bext->name : "probing",
                         sh->st->bright_kbd ? sh->st->bright_kbd->name : "none",
                         sh->st->osd ? sh->st->osd->name : "none",
                         sh->im->count,
                         sh->st->actions ? sh->st->actions->uinput_ready : 0,
                         peer_cnt);
        if (n > 0) ps_ipc_stream_send_line(cli, resp, (size_t)n);
    } else if (op.kind == PS_STREAM_PROBE_TARGETS) {
        char resp[2048];
        build_targets_json(sh, resp, sizeof(resp));
        ps_ipc_stream_send_line(cli, resp, strlen(resp));
    } else if (op.kind == PS_STREAM_SUBSCRIBE) {
        cli->subscribed_telemetry = op.telemetry;
        cli->dry_run = op.dry_run;
        const char *ok = "{\"op\":\"subscribed\",\"ok\":true}\n";
        ps_ipc_stream_send_line(cli, ok, strlen(ok));
    } else if (op.kind == PS_STREAM_RELOAD) {
        g_reload = 1;
        const char *ok = "{\"op\":\"reloading\",\"ok\":true}\n";
        ps_ipc_stream_send_line(cli, ok, strlen(ok));
    }
}

static int run_benchmark(long frames) {
    if (frames <= 0) frames = 100000;
    PrecislideConfig cfg;
    ps_config_load(&cfg, NULL, 1);

    PsTouchpadDevice tp = {0};
    snprintf(tp.name, sizeof(tp.name), "BenchPad");
    tp.min_x = 0; tp.max_x = 3679; tp.res_x = 31;
    tp.min_y = 0; tp.max_y = 2261; tp.res_y = 31;

    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {0};
    PsGestureOutput out[8];

    uint64_t *lat_ns = calloc((size_t)frames, sizeof(uint64_t));
    if (!lat_ns) return 1;

    uint64_t sum_ns = 0, max_ns = 0;
    long long t_ms = 1000;
    for (long i = 0; i < frames; i++) {
        double phase = (double)(i % 200) / 200.0;
        PsInputFrame fr = {
            .kind = PS_INPUT_EV_FRAME,
            .dev_index = 0,
            .finger_count = 4,
            .active_slots = 4,
            .cx_mm = 50.0,
            .cy_mm = 60.0 - 40.0 * phase,
            .pad_w_mm = 118.0,
            .pad_h_mm = 73.0,
            .timestamp_ms = t_ms + (i * 7)
        };
        uint64_t t0 = ps_now_ns();
        ps_gesture_feed_frame(&ge, &cfg, &tp, &fr, &ctx, out, 8);
        uint64_t dt = ps_now_ns() - t0;
        lat_ns[i] = dt;
        sum_ns += dt;
        if (dt > max_ns) max_ns = dt;
    }

    /* Quick p99 histogram */
    long idx_99 = (frames * 99) / 100;
    uint64_t p99 = max_ns;
    /* Partial scan/sort-free bucket over microseconds up to 2000us */
    long hist[2001] = {0};
    for (long i = 0; i < frames; i++) {
        long us = (long)(lat_ns[i] / 1000ULL);
        if (us > 2000) us = 2000;
        hist[us]++;
    }
    long cum = 0;
    for (int us = 0; us <= 2000; us++) {
        cum += hist[us];
        if (cum >= idx_99) {
            p99 = (uint64_t)us * 1000ULL;
            break;
        }
    }

    double avg_us = ((double)sum_ns / (double)frames) / 1000.0;
    double p99_us = (double)p99 / 1000.0;
    double max_us = (double)max_ns / 1000.0;
    printf("precislide bench (%ld frames): avg=%.2f us, p99=%.2f us, max=%.2f us (gate p99 < 350 us: %s)\n",
           frames, avg_us, p99_us, max_us, p99_us < 350.0 ? "PASS" : "FAIL");
    free(lat_ns);
    return p99_us < 500.0 ? 0 : 1;
}

static int run_doctor(const PrecislideConfig *cfg) {
    char peers[256] = "";
    int peer_cnt = ps_ctx_detect_competing_daemons(peers, sizeof(peers));

    PsInputManager im;
    int tp_ok = (ps_input_init(&im, cfg) == 0);
    int uinput_ok = (access("/dev/uinput", W_OK) == 0);
    PsAudioBackend *audio = ps_audio_select(cfg);
    PsBrightBackend *bright = ps_bright_select(cfg);
    PsOsdBackend *osd = ps_osd_select(cfg);

    char val_report[1024] = "";
    int warns = 0;
    int vrc = ps_config_validate(cfg, val_report, sizeof(val_report), &warns);

    printf("precislide v%s doctor:\n", PRECISLIDE_VERSION);
    printf("  [input]      touchpads=%d (%s)\n", im.count, tp_ok ? "ok" : "MISSING permissions or device");
    printf("  [uinput]     /dev/uinput write=%s\n", uinput_ok ? "ok" : "DENIED (install 60-precislide.rules)");
    if (cfg->typing_guard_ms > 0) {
        printf("  [kbd_dwt]    keyboards=%d (%s)\n",
               im.kbd_count,
               im.kbd_count > 0 ? "ok" : "inactive (touchpads rootless; DWT requires 'input' group)");
    } else {
        printf("  [kbd_dwt]    disabled (typing_guard_ms=0)\n");
    }
    printf("  [backends]   audio=%s bright=%s osd=%s\n", audio->name, bright->name, osd->name);
    printf("  [peers]      competing_daemons=%d (%s)\n", peer_cnt, peer_cnt > 0 ? peers : "none");
    printf("  [config]     rules=%d errors=%s warnings=%d\n", cfg->gesture_count, vrc == 0 ? "0" : "YES", warns);
    if (val_report[0]) printf("%s", val_report);

    audio->destroy(audio);
    bright->destroy(bright);
    osd->destroy(osd);
    ps_input_destroy(&im);
    return (tp_ok && vrc == 0) ? 0 : 1;
}

int main(int argc, char **argv) {
    const char *cfg_path = NULL;
    const char *cli_dev = NULL;
    const char *cli_sock = NULL;
    int list_only = 0, probe_only = 0, validate_only = 0, doctor_only = 0, monitor_only = 0;
    long bench_frames = 0;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) cfg_path = argv[++i];
        else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--device") == 0) && i + 1 < argc) cli_dev = argv[++i];
        else if ((strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--socket") == 0) && i + 1 < argc) cli_sock = argv[++i];
        else if (strcmp(argv[i], "--list-devices") == 0) list_only = 1;
        else if (strcmp(argv[i], "--probe") == 0) probe_only = 1;
        else if (strcmp(argv[i], "--validate") == 0) validate_only = 1;
        else if (strcmp(argv[i], "--doctor") == 0) doctor_only = 1;
        else if (strcmp(argv[i], "--monitor") == 0) monitor_only = 1;
        else if (strcmp(argv[i], "--bench") == 0) {
            bench_frames = (i + 1 < argc && argv[i + 1][0] != '-') ? strtol(argv[++i], NULL, 10) : 100000;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("precislided %s\n", PRECISLIDE_VERSION);
            return 0;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    if (list_only) return ps_input_list_devices(cli_dev) >= 0 ? 0 : 1;
    if (bench_frames > 0) return run_benchmark(bench_frames);

    PrecislideConfig cfg;
    if (ps_config_load(&cfg, cfg_path, 1) != 0) return 1;
    if (cli_dev) snprintf(cfg.device, sizeof(cfg.device), "%s", cli_dev);
    if (cli_sock) snprintf(cfg.socket_path, sizeof(cfg.socket_path), "%s", cli_sock);
    ps_log_set_level(cfg.log_level);

    if (validate_only) {
        char rep[1024] = "";
        int warns = 0;
        int rc = ps_config_validate(&cfg, rep, sizeof(rep), &warns);
        printf("Validation: %s (%d warnings, %d rules)\n%s",
               rc == 0 ? "PASS" : "FAIL", warns, cfg.gesture_count, rep);
        return rc == 0 ? 0 : 1;
    }

    if (doctor_only) return run_doctor(&cfg);

    if (probe_only) {
        PsInputManager im;
        int input_ok = ps_input_init(&im, &cfg);
        PsAudioBackend *audio = ps_audio_select(&cfg);
        PsBrightBackend *bright = ps_bright_select(&cfg);
        PsOsdBackend *osd = ps_osd_select(&cfg);
        printf("precislide v%s probe:\n", PRECISLIDE_VERSION);
        printf("  touchpads  : %d (%s)\n", im.count, input_ok == 0 ? "ok" : "none accessible");
        for (int i = 0; i < im.count; i++) {
            printf("    [%d] %s (%s) res=(%d,%d)/mm semi_mt=%d type_a=%d\n",
                   i, im.devs[i].path, im.devs[i].name, im.devs[i].res_x, im.devs[i].res_y,
                   im.devs[i].is_semi_mt, im.devs[i].is_type_a);
        }
        printf("  uinput     : %s\n", access("/dev/uinput", W_OK) == 0 ? "writable" : "no-write");
        printf("  audio      : %s\n", audio->name);
        printf("  brightness : %s\n", bright->name);
        printf("  osd        : %s\n", osd->name);
        printf("  socket     : %s\n", cfg.socket_path);
        audio->destroy(audio);
        bright->destroy(bright);
        osd->destroy(osd);
        ps_input_destroy(&im);
        return 0;
    }

    struct sigaction sa_ign = {0};
    sa_ign.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sa_ign, NULL);

    struct sigaction sa = {0};
    sa.sa_handler = handle_sig;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    int lock_fd = -1;
    int sfd = -1;
    PsIpcStreamHub stream_hub = {.listen_fd = -1};
    if (!monitor_only) {
        lock_fd = ps_ipc_acquire_lock(cfg.lock_path);
        if (lock_fd < 0) return 1;
    }

    PsInputManager im;
    if (ps_input_init(&im, &cfg) != 0) {
        PS_WARN("No accessible touchpad found yet; watching /dev/input for hotplug");
    }

    PsOperationMode eff_mode = cfg.mode;
    if (eff_mode == PS_MODE_AUTO) {
        char peers[256] = "";
        int pc = ps_ctx_detect_competing_daemons(peers, sizeof(peers));
        eff_mode = (pc > 0) ? PS_MODE_HYBRID : PS_MODE_STANDALONE;
        PS_INFO("Mode=auto resolved to %s (peers=%s)",
                eff_mode == PS_MODE_HYBRID ? "hybrid" : "standalone", pc > 0 ? peers : "none");
    }

    DaemonState st = {0};
    pthread_mutex_init(&st.ext_mu, NULL);
    st.cfg = &cfg;
    st.stream_hub = &stream_hub;
    PsActionDispatcher actions = {0};
    if (!monitor_only) {
        ps_ctx_init();
        ps_actions_init(&actions);
        st.audio = ps_audio_select(&cfg);
        st.bright = ps_bright_select(&cfg);
        st.bright_kbd = ps_bright_select_kbd(&cfg);
        st.osd = ps_osd_select(&cfg);
        st.worker = ps_worker_create(async_worker_cb, &st);
        if (st.worker) ps_worker_submit(st.worker, WORKER_JOB_INIT_DDC, 0);
    }
    st.actions = &actions;

    /* Open IPC sockets only after fast init completes so poll() responds in < 5ms. */
    if (!monitor_only) {
        sfd = ps_ipc_server_open(cfg.socket_path);
        if (sfd < 0) {
            ps_ctx_destroy();
            ps_actions_destroy(&actions);
            if (st.worker) ps_worker_destroy(st.worker);
            if (st.audio) st.audio->destroy(st.audio);
            if (st.bright) st.bright->destroy(st.bright);
            if (st.bright_ext) st.bright_ext->destroy(st.bright_ext);
            if (st.bright_kbd) st.bright_kbd->destroy(st.bright_kbd);
            if (st.osd) st.osd->destroy(st.osd);
            pthread_mutex_destroy(&st.ext_mu);
            ps_input_destroy(&im);
            ps_ipc_release_lock(lock_fd, cfg.lock_path);
            return 1;
        }
        char spath[108] = "";
        ps_ipc_derive_stream_path(cfg.socket_path, spath, sizeof(spath));
        if (spath[0]) ps_ipc_stream_open(&stream_hub, spath);
    }

    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    ps_filter_init(&st.ipc_filter, cfg.filter_mode, cfg.min_cutoff_hz, cfg.beta);

    StreamHandlerCtx sh_ctx = {.st = &st, .im = &im, .ge = &ge, .eff_mode = eff_mode};
    PsRuntimeContext rctx = {0};
    long long last_lock_check_ms = 0;

    PS_INFO("precislided v%s ready (%s)", PRECISLIDE_VERSION,
            monitor_only ? "dry-run monitor" : cfg.socket_path);

    while (g_running) {
        if (g_reload) {
            g_reload = 0;
            PrecislideConfig next_cfg;
            char rep[512] = "";
            int warns = 0;
            if (ps_config_load(&next_cfg, cfg_path, 1) == 0 &&
                ps_config_validate(&next_cfg, rep, sizeof(rep), &warns) == 0) {
                if (cli_dev) snprintf(next_cfg.device, sizeof(next_cfg.device), "%s", cli_dev);
                if (cli_sock) snprintf(next_cfg.socket_path, sizeof(next_cfg.socket_path), "%s", cli_sock);
                ps_actions_release_all_keys(&actions);
                slider_end(&st, 1, ps_now_ms());
                ps_gesture_reset(&ge, &next_cfg);
                if (st.audio) st.audio->destroy(st.audio);
                if (st.bright) st.bright->destroy(st.bright);
                if (st.bright_kbd) st.bright_kbd->destroy(st.bright_kbd);
                if (st.osd) st.osd->destroy(st.osd);
                cfg = next_cfg;
                ps_log_set_level(cfg.log_level);
                for (int i = 0; i < im.count; i++) ps_input_apply_device_config(&im.devs[i], &cfg);
                st.audio = ps_audio_select(&cfg);
                st.bright = ps_bright_select(&cfg);
                st.bright_kbd = ps_bright_select_kbd(&cfg);
                st.osd = ps_osd_select(&cfg);
                if (st.worker) ps_worker_submit(st.worker, WORKER_JOB_INIT_DDC, 0);
                PS_INFO("Transactional reload succeeded");
            } else {
                PS_ERR("Reload aborted; invalid config preserved active state:\n%s", rep);
            }
        }

        struct pollfd pfds[4 + PS_IPC_STREAM_MAX_CLIENTS + (PRECISLIDE_MAX_TOUCHPADS * 2)];
        int nfds = 0;
        int ipc_idx = -1;
        if (sfd >= 0) {
            ipc_idx = nfds;
            pfds[nfds++] = (struct pollfd){.fd = sfd, .events = POLLIN};
        }
        int stream_listen_idx = -1;
        if (stream_hub.listen_fd >= 0) {
            stream_listen_idx = nfds;
            pfds[nfds++] = (struct pollfd){.fd = stream_hub.listen_fd, .events = POLLIN};
        }
        int stream_cli_map[PS_IPC_STREAM_MAX_CLIENTS];
        int stream_cli_start = nfds;
        int stream_cli_cnt = 0;
        for (int c = 0; c < PS_IPC_STREAM_MAX_CLIENTS; c++) {
            if (stream_hub.clients[c].fd >= 0) {
                stream_cli_map[stream_cli_cnt++] = c;
                pfds[nfds++] = (struct pollfd){.fd = stream_hub.clients[c].fd, .events = POLLIN};
            }
        }
        int udev_idx = -1;
        if (im.udev_fd >= 0) {
            udev_idx = nfds;
            pfds[nfds++] = (struct pollfd){.fd = im.udev_fd, .events = POLLIN};
        }
        int inotify_idx = -1;
        if (im.inotify_fd >= 0) {
            inotify_idx = nfds;
            pfds[nfds++] = (struct pollfd){.fd = im.inotify_fd, .events = POLLIN};
        }
        int tp_start = nfds;
        for (int i = 0; i < im.count; i++) {
            pfds[nfds++] = (struct pollfd){.fd = im.devs[i].fd, .events = POLLIN};
        }
        int kbd_start = nfds;
        for (int i = 0; i < im.kbd_count; i++) {
            pfds[nfds++] = (struct pollfd){.fd = im.kbds[i].fd, .events = POLLIN};
        }

        int need_timer = (ge.state != PS_GSTATE_IDLE && ge.state != PS_GSTATE_LOCKOUT) ||
                         ge.waiting_multitap || st.active;
        int timeout_ms = need_timer ? 25 : -1;
        int rc = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }

        long long t_now = ps_now_ms();
        /* Only query D-Bus session lock state while idle so swipes never stall 40ms mid-frame. */
        if (!monitor_only && !st.active && ge.state == PS_GSTATE_IDLE &&
            (t_now - last_lock_check_ms) > 1000) {
            last_lock_check_ms = t_now;
            if (cfg.ignore_when_locked) rctx.session_locked = ps_ctx_is_session_locked();
            ps_ctx_refresh_power_lid(&rctx.power_mode, &rctx.lid_closed);
        }
        rctx.mod_mask = im.mod_mask;
        rctx.last_typing_ms = im.last_typing_ms;
        if (!monitor_only) {
            ps_ctx_get_snapshot(&st.focus);
            rctx.active_app = st.focus.app;
            rctx.active_title = st.focus.title;
        }

        if (stream_listen_idx >= 0 && (pfds[stream_listen_idx].revents & POLLIN)) {
            ps_ipc_stream_accept(&stream_hub);
        }
        for (int sc = 0; sc < stream_cli_cnt; sc++) {
            if (pfds[stream_cli_start + sc].revents & (POLLIN | POLLHUP | POLLERR)) {
                ps_ipc_stream_read_client(&stream_hub, stream_cli_map[sc], stream_line_cb, &sh_ctx);
            }
        }

        if (ipc_idx >= 0 && (pfds[ipc_idx].revents & POLLIN)) {
            PsIpcCommand cmd;
            while (ps_ipc_server_recv(sfd, &cmd) == 0) {
                if (cmd.type == PS_IPC_START) {
                    if (slider_begin(&st, cmd.target, cmd.arg, NULL, t_now) == 0) {
                        ge.ipc_override_active = 1;
                        st.ipc_dir_sign = (cmd.dir_override != 0) ? cmd.dir_override : 1;
                        if (cmd.target == PS_TARGET_VOL && cfg.invert_vol) st.ipc_dir_sign *= -1;
                        if (cmd.target == PS_TARGET_BRIGHT && cfg.invert_bright) st.ipc_dir_sign *= -1;
                        st.ipc_start_ms = t_now;
                        st.ipc_last_ms = t_now;
                        st.ipc_dev = -1;
                        st.ipc_pad_w_mm = 100.0;
                        st.ipc_pad_h_mm = 70.0;
                        for (int i = 0; i < im.count; i++) {
                            if (im.devs[i].quad_down || im.devs[i].tool_fingers >= 3) {
                                st.ipc_dev = i;
                                double cx = 0.0, cy = 0.0, w_mm = 100.0, h_mm = 70.0;
                                if (ps_input_compute_geometry(&im.devs[i], &cx, &cy, &w_mm, &h_mm, NULL, NULL, NULL) > 0) {
                                    st.ipc_pad_w_mm = w_mm;
                                    st.ipc_pad_h_mm = h_mm;
                                    if (im.devs[i].anchor_valid && (t_now - im.devs[i].anchor_ms) < 250) {
                                        double ax = im.devs[i].anchor_x;
                                        double ay = im.devs[i].anchor_y;
                                        int is_vert = target_is_vertical(cmd.target);
                                        double d_mm = is_vert ? -(cy - ay) : (cx - ax);
                                        d_mm *= (double)st.ipc_dir_sign;
                                        long long cur_ms = (im.devs[i].last_frame_ms > im.devs[i].anchor_ms)
                                                           ? im.devs[i].last_frame_ms : t_now;
                                        double dt_init = (double)(cur_ms - im.devs[i].anchor_ms) / 1000.0;
                                        double nd_init = ps_curve_normalize_mm(&cfg.curve, d_mm, is_vert ? h_mm : w_mm);
                                        if (fabs(nd_init) > cfg.min_step_norm) {
                                            slider_apply_delta(&st, nd_init, dt_init, cur_ms, 0);
                                        }
                                    }
                                    long long reset_ms = (im.devs[i].last_frame_ms > 0)
                                                         ? im.devs[i].last_frame_ms : t_now;
                                    ps_filter_reset(&st.ipc_filter, cx, cy, reset_ms);
                                    st.ipc_prev_x = cx;
                                    st.ipc_prev_y = cy;
                                }
                                break;
                            }
                        }
                    }
                } else if (cmd.type == PS_IPC_STOP) {
                    ge.ipc_override_active = 0;
                    slider_end(&st, 0, t_now);
                } else if (cmd.type == PS_IPC_RELOAD) {
                    g_reload = 1;
                    ps_ipc_server_reply(sfd, &cmd, "reloading\n");
                } else if (cmd.type == PS_IPC_PING) {
                    ps_ipc_server_reply(sfd, &cmd, "pong\n");
                } else if (cmd.type == PS_IPC_EXPLAIN) {
                    ps_ipc_server_reply(sfd, &cmd, ge.last_explain[0] ? ge.last_explain : "none");
                } else if (cmd.type == PS_IPC_PROFILE) {
                    snprintf(cfg.active_profile, sizeof(cfg.active_profile), "%s", cmd.arg);
                    ps_ipc_server_reply(sfd, &cmd, "ok\n");
                } else if (cmd.type == PS_IPC_TARGETS) {
                    char tbuf[2048];
                    build_targets_json(&sh_ctx, tbuf, sizeof(tbuf));
                    ps_ipc_server_reply(sfd, &cmd, tbuf);
                } else if (cmd.type == PS_IPC_STATUS) {
                    char status[768];
                    snprintf(status, sizeof(status),
                             "{\"version\":\"%s\",\"mode\":\"%s\",\"profile\":\"%s\","
                             "\"touchpads\":%d,\"audio\":\"%s\",\"brightness\":\"%s\","
                             "\"osd\":\"%s\",\"uinput\":%d,\"last_vel\":%.3f}",
                             PRECISLIDE_VERSION,
                             eff_mode == PS_MODE_HYBRID ? "hybrid" :
                             eff_mode == PS_MODE_IPC_ONLY ? "ipc_only" : "standalone",
                             cfg.active_profile[0] ? cfg.active_profile : "default",
                             im.count,
                             st.audio ? st.audio->name : "none",
                             st.bright ? st.bright->name : "none",
                             st.osd ? st.osd->name : "none",
                             actions.uinput_ready, st.last_vel);
                    ps_ipc_server_reply(sfd, &cmd, status);
                }
            }
        }

        if (udev_idx >= 0 && (pfds[udev_idx].revents & POLLIN)) {
            ps_input_handle_udev(&im, &cfg);
        }
        if (inotify_idx >= 0 && (pfds[inotify_idx].revents & POLLIN)) {
            ps_input_handle_inotify(&im, &cfg);
        }

        int kbd_cnt = im.kbd_count;
        for (int i = 0; i < kbd_cnt; i++) {
            if (pfds[kbd_start + i].revents & (POLLIN | POLLERR | POLLHUP)) {
                ps_input_read_keyboard(&im, i);
                if (im.kbd_count < kbd_cnt) break;
            }
        }

        int tp_cnt = im.count;
        for (int i = 0; i < tp_cnt; i++) {
            if (!(pfds[tp_start + i].revents & (POLLIN | POLLERR | POLLHUP))) continue;

            PsInputFrame frames[64];
            int nf = ps_input_read_touchpad(&im, i, frames, 64);
            int any_dry = 0;
            int has_telem = ps_ipc_stream_has_telemetry_subscribers(&stream_hub, &any_dry);
            st.dry_run = any_dry;

            for (int f = 0; f < nf; f++) {
                const PsInputFrame *fr = &frames[f];
                if (ge.ipc_override_active) {
                    if (fr->kind == PS_INPUT_EV_DROP_RESET || fr->kind == PS_INPUT_EV_TOOL_LIFT ||
                        (fr->kind == PS_INPUT_EV_FRAME && fr->finger_count == 0)) {
                        ge.ipc_override_active = 0;
                        slider_end(&st, fr->kind == PS_INPUT_EV_DROP_RESET, t_now);
                    } else if (fr->kind == PS_INPUT_EV_FRAME && (st.ipc_dev < 0 || st.ipc_dev == fr->dev_index)) {
                        if (st.ipc_dev < 0) {
                            st.ipc_dev = fr->dev_index;
                            ps_filter_reset(&st.ipc_filter, fr->cx_mm, fr->cy_mm, fr->timestamp_ms);
                            st.ipc_prev_x = fr->cx_mm;
                            st.ipc_prev_y = fr->cy_mm;
                        }
                        st.ipc_pad_w_mm = fr->pad_w_mm;
                        st.ipc_pad_h_mm = fr->pad_h_mm;
                        double fx = 0.0, fy = 0.0, dt = 0.008;
                        ps_filter_step(&st.ipc_filter, fr->cx_mm, fr->cy_mm, fr->timestamp_ms, &fx, &fy, &dt);
                        int is_vert = target_is_vertical(st.target_kind);
                        double d_mm = is_vert ? -(fy - st.ipc_prev_y) : (fx - st.ipc_prev_x);
                        st.ipc_prev_x = fx;
                        st.ipc_prev_y = fy;
                        st.ipc_last_ms = fr->timestamp_ms;
                        d_mm *= (double)st.ipc_dir_sign;
                        double axis_mm = is_vert ? st.ipc_pad_h_mm : st.ipc_pad_w_mm;
                        double nd = ps_curve_normalize_mm(&cfg.curve, d_mm, axis_mm);
                        if (fabs(nd) > cfg.min_step_norm) slider_apply_delta(&st, nd, dt, fr->timestamp_ms, 0);
                    }
                } else if (eff_mode != PS_MODE_IPC_ONLY) {
                    PsGestureOutput gout[8];
                    int ng = ps_gesture_feed_frame(&ge, &cfg, &im.devs[i], fr, &rctx, gout, 8);
                    for (int g = 0; g < ng; g++) {
                        if (monitor_only) {
                            printf("[monitor] kind=%d rule=%s\n",
                                   (int)gout[g].kind,
                                   gout[g].rule ? gout[g].rule->id : "none");
                        } else {
                            execute_gesture_output(&st, &gout[g], fr->timestamp_ms);
                        }
                    }
                }

                if (has_telem && fr->kind == PS_INPUT_EV_FRAME) {
                    char pts_buf[192] = "[";
                    size_t poff = 1;
                    int pfirst = 1;
                    for (int s = 0; s < PRECISLIDE_MAX_SLOTS && s < 5; s++) {
                        double sx = 0.0, sy = 0.0;
                        if (ps_input_get_slot_mm(&im.devs[i], s, &sx, &sy) && poff + 32 < sizeof(pts_buf)) {
                            poff += (size_t)snprintf(pts_buf + poff, sizeof(pts_buf) - poff,
                                                     "%s[%.1f,%.1f]", pfirst ? "" : ",", sx, sy);
                            pfirst = 0;
                        }
                    }
                    snprintf(pts_buf + poff, sizeof(pts_buf) - poff, "]");

                    char tmsg[512];
                    int tn = snprintf(tmsg, sizeof(tmsg),
                                      "{\"op\":\"frame\",\"dev\":%d,\"fingers\":%d,\"slots\":%d,"
                                      "\"cx\":%.2f,\"cy\":%.2f,\"w\":%.1f,\"h\":%.1f,"
                                      "\"vel\":%.3f,\"pct\":%d,\"target\":\"%s\",\"rule\":\"%s\","
                                      "\"active\":%d,\"pts\":%s}\n",
                                      fr->dev_index, fr->finger_count, fr->active_slots,
                                      fr->cx_mm, fr->cy_mm, fr->pad_w_mm, fr->pad_h_mm,
                                      st.last_vel, st.last_sent_int,
                                      st.active ? target_kind_name(st.target_kind) : "none",
                                      (st.active && st.rule) ? st.rule->id : "",
                                      st.active, pts_buf);
                    if (tn > 0) ps_ipc_stream_broadcast_telemetry(&stream_hub, tmsg, (size_t)tn, NULL);
                }
            }
            if (im.count < tp_cnt) {
                ps_actions_release_all_keys(&actions);
                slider_end(&st, 1, t_now);
                ps_gesture_reset(&ge, &cfg);
                break;
            }
        }

        if (ge.ipc_override_active &&
            ((t_now - st.ipc_start_ms) > cfg.max_gesture_ms ||
             (st.ipc_last_ms > 0 && (t_now - st.ipc_last_ms) > cfg.idle_timeout_ms))) {
            ge.ipc_override_active = 0;
            slider_end(&st, 0, t_now);
        }

        if (!ge.ipc_override_active && eff_mode != PS_MODE_IPC_ONLY &&
            ge.active_dev >= 0 && ge.active_dev < im.count) {
            PsGestureOutput gout[4];
            int ng = ps_gesture_tick(&ge, &cfg, &im.devs[ge.active_dev], &rctx, t_now, gout, 4);
            for (int g = 0; g < ng; g++) {
                if (!monitor_only) execute_gesture_output(&st, &gout[g], t_now);
            }
        }
    }

    PS_INFO("Shutting down precislided");
    if (!monitor_only) {
        ps_ctx_destroy();
        ps_actions_destroy(&actions);
        if (st.worker) ps_worker_destroy(st.worker);
        if (st.audio) st.audio->destroy(st.audio);
        if (st.bright) st.bright->destroy(st.bright);
        if (st.bright_ext) st.bright_ext->destroy(st.bright_ext);
        if (st.bright_kbd) st.bright_kbd->destroy(st.bright_kbd);
        if (st.osd) st.osd->destroy(st.osd);
        ps_ipc_stream_close(&stream_hub);
#ifdef PRECISLIDE_HAVE_DBUS
        ps_dbus_shutdown();
#endif
    }
    pthread_mutex_destroy(&st.ext_mu);
    ps_input_destroy(&im);
    ps_ipc_server_close(sfd, monitor_only ? NULL : cfg.socket_path);
    ps_ipc_release_lock(lock_fd, monitor_only ? NULL : cfg.lock_path);
    return 0;
}
