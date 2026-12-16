#define _POSIX_C_SOURCE 200809L
#include "backends.h"
#include "config.h"
#include "curve.h"
#include "input.h"
#include "ipc.h"
#include "precislide.h"

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    PrecislideTarget mode;
    int dir_sign;
    int active_dev;
    double target_pct;
    int last_sent_pct;
    long long mode_start_ms;
    double last_vel;
} SliderSession;

static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload = 0;

static void handle_sig(int sig) {
    if (sig == SIGHUP) {
        g_reload = 1;
    } else {
        g_running = 0;
    }
}

static void print_usage(const char *argv0) {
    printf("Usage: %s [OPTIONS]\n"
           "Precision Touchpad continuous slider daemon (v%s)\n\n"
           "Options:\n"
           "  -c, --config <path>   Load explicit TOML config file\n"
           "  -d, --device <filter> Touchpad path (/dev/input/eventN) or name substring\n"
           "  -s, --socket <path>   Override UNIX control socket path\n"
           "      --list-devices    List discovered multitouch touchpads and exit\n"
           "      --probe           Probe input + audio/brightness/OSD backends and exit\n"
           "  -v, --version         Show version and exit\n"
           "  -h, --help            Show this help message\n",
           argv0, PRECISLIDE_VERSION);
}

static int resolve_dir_sign(const PrecislideConfig *cfg, PrecislideTarget target, int override_sign) {
    int sign = 1;
    if (target == PRECISLIDE_TARGET_VOL && cfg->invert_vol) sign = -1;
    if (target == PRECISLIDE_TARGET_BRIGHT && cfg->invert_bright) sign = -1;
    if (override_sign != 0) sign *= override_sign;
    return sign;
}

static double target_max_pct(const PrecislideConfig *cfg, PrecislideTarget target) {
    if (target == PRECISLIDE_TARGET_VOL) return (double)cfg->max_volume_pct;
    return 100.0;
}

static void dispatch_target_pct(const PrecislideConfig *cfg, AudioBackend *audio,
                                BrightBackend *bright, OsdBackend *osd,
                                SliderSession *st) {
    double max_p = target_max_pct(cfg, st->mode);
    if (st->target_pct < 0.0) st->target_pct = 0.0;
    if (st->target_pct > max_p) st->target_pct = max_p;

    int rounded = (int)llround(st->target_pct);
    if (rounded == st->last_sent_pct) return;
    st->last_sent_pct = rounded;

    if (st->mode == PRECISLIDE_TARGET_VOL && audio) {
        if (audio->apply(audio, rounded) == 0 && osd) {
            osd->show_volume(osd, rounded);
        }
    } else if (st->mode == PRECISLIDE_TARGET_BRIGHT && bright) {
        if (bright->apply(bright, rounded) == 0 && osd && !bright->handles_native_osd) {
            osd->show_brightness(osd, rounded);
        }
    }
}

static void apply_displacement(const PrecislideConfig *cfg, const TouchpadDevice *tp,
                               AudioBackend *audio, BrightBackend *bright,
                               OsdBackend *osd, SliderSession *st,
                               double dx, double dy, double dt_sec) {
    double raw_d = (st->mode == PRECISLIDE_TARGET_VOL) ? -dy : dx;
    raw_d *= (double)st->dir_sign;

    int span = (st->mode == PRECISLIDE_TARGET_VOL)
               ? (tp->max_y - tp->min_y)
               : (tp->max_x - tp->min_x);
    int res  = (st->mode == PRECISLIDE_TARGET_VOL) ? tp->res_y : tp->res_x;

    double norm_d = curve_normalize_delta(&cfg->curve, raw_d, span, res);
    if (fabs(norm_d) <= cfg->min_step_norm) return;

    double vel = 0.0;
    st->target_pct += curve_apply_delta(&cfg->curve, norm_d, dt_sec, &vel);
    st->last_vel = vel;
    dispatch_target_pct(cfg, audio, bright, osd, st);
}

static void start_session(const PrecislideConfig *cfg, InputManager *im,
                          AudioBackend *audio, BrightBackend *bright,
                          OsdBackend *osd, SliderSession *st,
                          const IpcCommand *cmd, long long t_now) {
    double cur = 0.0;
    int ok = -1;
    if (cmd->target == PRECISLIDE_TARGET_VOL && audio) {
        ok = audio->fetch(audio, &cur);
    } else if (cmd->target == PRECISLIDE_TARGET_BRIGHT && bright) {
        ok = bright->fetch(bright, &cur);
    }
    if (ok != 0) return;

    st->mode = cmd->target;
    st->dir_sign = resolve_dir_sign(cfg, cmd->target, cmd->dir_override);
    st->target_pct = cur;
    st->last_sent_pct = (int)llround(cur);
    st->mode_start_ms = t_now;
    st->active_dev = -1;

    /* Pick the touchpad currently reporting active fingers (preferring quad_down). */
    for (int i = 0; i < im->count; i++) {
        double cx = 0.0, cy = 0.0;
        if (im->devs[i].quad_down || input_compute_centroid(&im->devs[i], &cx, &cy) > 0) {
            st->active_dev = i;
            if (im->devs[i].quad_down) break;
        }
    }

    if (st->active_dev >= 0) {
        TouchpadDevice *tp = &im->devs[st->active_dev];
        double cx = 0.0, cy = 0.0;
        if (input_compute_centroid(tp, &cx, &cy) > 0) {
            if (tp->quad_down && tp->anchor_valid && (t_now - tp->anchor_ms) < 250) {
                double dt = (double)(t_now - tp->anchor_ms) / 1000.0;
                apply_displacement(cfg, tp, audio, bright, osd, st,
                                   cx - tp->anchor_x, cy - tp->anchor_y, dt);
            }
            tp->last_x = cx;
            tp->last_y = cy;
            tp->last_ms = t_now;
        }
    }
}

static void format_status(char *buf, size_t cap, const PrecislideConfig *cfg,
                          const InputManager *im, const AudioBackend *audio,
                          const BrightBackend *bright, const OsdBackend *osd,
                          const SliderSession *st) {
    const char *mode_s = (st->mode == PRECISLIDE_TARGET_VOL) ? "vol" :
                         (st->mode == PRECISLIDE_TARGET_BRIGHT) ? "bright" : "idle";
    const char *dev_path = (im->count > 0) ? im->devs[0].path : "none";
    const char *dev_name = (im->count > 0) ? im->devs[0].name : "none";
    snprintf(buf, cap,
             "{\"version\":\"%s\",\"mode\":\"%s\",\"touchpads\":%d,"
             "\"primary_device\":\"%s\",\"primary_name\":\"%s\","
             "\"audio\":\"%s\",\"brightness\":\"%s\",\"osd\":\"%s\","
             "\"last_vel\":%.3f,\"socket\":\"%s\"}",
             PRECISLIDE_VERSION, mode_s, im->count,
             dev_path, dev_name,
             audio ? audio->name : "none",
             bright ? bright->name : "none",
             osd ? osd->name : "none",
             st->last_vel, cfg->socket_path);
}

int main(int argc, char **argv) {
    const char *cfg_path = NULL;
    const char *cli_dev = NULL;
    const char *cli_sock = NULL;
    int list_only = 0;
    int probe_only = 0;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
            cfg_path = argv[++i];
        } else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--device") == 0) && i + 1 < argc) {
            cli_dev = argv[++i];
        } else if ((strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--socket") == 0) && i + 1 < argc) {
            cli_sock = argv[++i];
        } else if (strcmp(argv[i], "--list-devices") == 0) {
            list_only = 1;
        } else if (strcmp(argv[i], "--probe") == 0) {
            probe_only = 1;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("precislided %s\n", PRECISLIDE_VERSION);
            return 0;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (list_only) {
        return input_manager_list_devices(cli_dev) >= 0 ? 0 : 1;
    }

    PrecislideConfig cfg;
    if (config_load(&cfg, cfg_path) != 0) return 1;
    if (cli_dev) snprintf(cfg.device, sizeof(cfg.device), "%s", cli_dev);
    if (cli_sock) snprintf(cfg.socket_path, sizeof(cfg.socket_path), "%s", cli_sock);
    precislide_log_set_level(cfg.log_level);

    if (probe_only) {
        InputManager im;
        int input_ok = input_manager_init(&im, cfg.device);
        AudioBackend *audio = audio_select_backend(&cfg);
        BrightBackend *bright = bright_select_backend(&cfg);
        OsdBackend *osd = osd_select_backend(&cfg);
        printf("precislide v%s probe:\n", PRECISLIDE_VERSION);
        printf("  touchpads  : %d (%s)\n", im.count, input_ok == 0 ? "ok" : "none accessible");
        for (int i = 0; i < im.count; i++) {
            printf("    [%d] %s (%s) res=(%d,%d)/mm\n",
                   i, im.devs[i].path, im.devs[i].name, im.devs[i].res_x, im.devs[i].res_y);
        }
        printf("  audio      : %s\n", audio ? audio->name : "none");
        printf("  brightness : %s\n", bright ? bright->name : "none");
        printf("  osd        : %s\n", osd ? osd->name : "none");
        printf("  socket     : %s\n", cfg.socket_path);
        if (audio) audio->destroy(audio);
        if (bright) bright->destroy(bright);
        if (osd) osd->destroy(osd);
        input_manager_destroy(&im);
        return 0;
    }

    struct sigaction sa = {0};
    sa.sa_handler = handle_sig;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    int sfd = ipc_server_open(cfg.socket_path);
    if (sfd < 0) return 1;

    InputManager im;
    if (input_manager_init(&im, cfg.device) != 0) {
        PS_WARN("No accessible touchpad found yet; watching /dev/input for hotplug");
    }

    AudioBackend *audio = audio_select_backend(&cfg);
    BrightBackend *bright = bright_select_backend(&cfg);
    OsdBackend *osd = osd_select_backend(&cfg);

    SliderSession st = {0};
    st.active_dev = -1;
    st.last_sent_pct = -1;

    PS_INFO("precislided v%s ready on %s", PRECISLIDE_VERSION, cfg.socket_path);

    while (g_running) {
        if (g_reload) {
            g_reload = 0;
            PS_INFO("Reloading configuration...");
            if (audio) audio->destroy(audio);
            if (bright) bright->destroy(bright);
            if (osd) osd->destroy(osd);
            if (config_load(&cfg, cfg_path) == 0) {
                if (cli_dev) snprintf(cfg.device, sizeof(cfg.device), "%s", cli_dev);
                if (cli_sock) snprintf(cfg.socket_path, sizeof(cfg.socket_path), "%s", cli_sock);
                precislide_log_set_level(cfg.log_level);
            }
            audio = audio_select_backend(&cfg);
            bright = bright_select_backend(&cfg);
            osd = osd_select_backend(&cfg);
        }

        struct pollfd pfds[2 + PS_MAX_TOUCHPADS];
        int nfds = 0;
        int ipc_idx = nfds;
        pfds[nfds++] = (struct pollfd){.fd = sfd, .events = POLLIN};

        int inotify_idx = -1;
        if (im.inotify_fd >= 0) {
            inotify_idx = nfds;
            pfds[nfds++] = (struct pollfd){.fd = im.inotify_fd, .events = POLLIN};
        }

        int dev_start = nfds;
        for (int i = 0; i < im.count; i++) {
            pfds[nfds++] = (struct pollfd){.fd = im.devs[i].fd, .events = POLLIN};
        }

        int timeout_ms = (st.mode != PRECISLIDE_TARGET_NONE) ? 150 : -1;
        int rc = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }

        long long t_now = precislide_now_ms();
        if (st.mode != PRECISLIDE_TARGET_NONE) {
            int expired_total = (t_now - st.mode_start_ms) > cfg.max_gesture_ms;
            int expired_idle = 0;
            if (st.active_dev >= 0 && st.active_dev < im.count) {
                long long last_ms = im.devs[st.active_dev].last_ms;
                expired_idle = (last_ms > 0) && ((t_now - last_ms) > cfg.idle_timeout_ms);
            }
            if (expired_total || expired_idle) {
                st.mode = PRECISLIDE_TARGET_NONE;
                st.active_dev = -1;
            }
        }

        if (pfds[ipc_idx].revents & POLLIN) {
            IpcCommand cmd;
            while (ipc_server_recv(sfd, &cmd) == 0) {
                if (cmd.type == IPC_CMD_START) {
                    start_session(&cfg, &im, audio, bright, osd, &st, &cmd, t_now);
                } else if (cmd.type == IPC_CMD_STOP) {
                    st.mode = PRECISLIDE_TARGET_NONE;
                    st.active_dev = -1;
                } else if (cmd.type == IPC_CMD_RELOAD) {
                    g_reload = 1;
                    ipc_server_reply(sfd, &cmd, "reloading\n");
                } else if (cmd.type == IPC_CMD_PING) {
                    ipc_server_reply(sfd, &cmd, "pong\n");
                } else if (cmd.type == IPC_CMD_STATUS) {
                    char status[768];
                    format_status(status, sizeof(status), &cfg, &im, audio, bright, osd, &st);
                    ipc_server_reply(sfd, &cmd, status);
                }
            }
        }

        if (inotify_idx >= 0 && (pfds[inotify_idx].revents & POLLIN)) {
            input_manager_handle_inotify(&im);
        }

        int dev_count_snapshot = im.count;
        for (int i = 0; i < dev_count_snapshot; i++) {
            int pfd_i = dev_start + i;
            if (!(pfds[pfd_i].revents & (POLLIN | POLLERR | POLLHUP))) continue;

            InputDispatchEvent events[64];
            int n_ev = input_device_read(&im, i, events, 64);
            for (int e = 0; e < n_ev; e++) {
                const InputDispatchEvent *ev = &events[e];
                if (ev->kind == INPUT_EV_QUAD_LIFT) {
                    if (st.active_dev == ev->dev_index && st.mode != PRECISLIDE_TARGET_NONE) {
                        st.mode = PRECISLIDE_TARGET_NONE;
                        st.active_dev = -1;
                    }
                } else if (ev->kind == INPUT_EV_FRAME && st.mode != PRECISLIDE_TARGET_NONE) {
                    if (st.active_dev < 0) st.active_dev = ev->dev_index;
                    if (ev->dev_index == st.active_dev && ev->dev_index < im.count) {
                        TouchpadDevice *tp = &im.devs[ev->dev_index];
                        if (tp->last_ms > 0) {
                            double dt = (double)(ev->timestamp_ms - tp->last_ms) / 1000.0;
                            apply_displacement(&cfg, tp, audio, bright, osd, &st,
                                               ev->cx - tp->last_x, ev->cy - tp->last_y, dt);
                        }
                        tp->last_x = ev->cx;
                        tp->last_y = ev->cy;
                        tp->last_ms = ev->timestamp_ms;
                    }
                }
            }
            if (im.count < dev_count_snapshot) {
                if (st.active_dev == i) {
                    st.mode = PRECISLIDE_TARGET_NONE;
                    st.active_dev = -1;
                }
                break; /* device array shifted on disconnect; next poll refreshes */
            }
        }
    }

    PS_INFO("Shutting down precislided");
    if (audio) audio->destroy(audio);
    if (bright) bright->destroy(bright);
    if (osd) osd->destroy(osd);
    input_manager_destroy(&im);
    ipc_server_close(sfd, cfg.socket_path);
    return 0;
}
