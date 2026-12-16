#define _POSIX_C_SOURCE 200809L
#include <dbus/dbus.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <pulse/pulseaudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAX_SLOTS 5
#define MODE_NONE 0
#define MODE_VOL 1
#define MODE_BRIGHT 2

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* ---------- Touchpad evdev state ---------- */
typedef struct {
    int fd;
    int max_x;
    int max_y;
    int cur_slot;
    int slot_active[MAX_SLOTS];
    int slot_x[MAX_SLOTS];
    int slot_y[MAX_SLOTS];
    int quad_down;
    double anchor_x;
    double anchor_y;
    long long anchor_ms;
    double last_x;
    double last_y;
    long long last_ms;
} TouchpadState;

static int open_touchpad(TouchpadState *tp) {
    DIR *d = opendir("/dev/input");
    if (!d) return -1;
    struct dirent *ent;
    int found_fd = -1;

    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[512];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        char name[256] = {0};
        if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0) {
            if (strstr(name, "Touchpad") || strstr(name, "ELAN06FA")) {
                struct input_absinfo abs_x = {0}, abs_y = {0};
                if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) == 0 &&
                    ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) == 0 &&
                    abs_x.maximum > 0 && abs_y.maximum > 0) {
                    tp->max_x = abs_x.maximum - abs_x.minimum;
                    tp->max_y = abs_y.maximum - abs_y.minimum;
                    found_fd = fd;
                    break;
                }
            }
        }
        close(fd);
    }
    closedir(d);
    tp->fd = found_fd;
    return found_fd >= 0 ? 0 : -1;
}

static int compute_centroid(const TouchpadState *tp, double *cx, double *cy) {
    double sx = 0, sy = 0;
    int cnt = 0;
    for (int i = 0; i < MAX_SLOTS; i++) {
        if (tp->slot_active[i]) {
            sx += tp->slot_x[i];
            sy += tp->slot_y[i];
            cnt++;
        }
    }
    if (cnt == 0) return 0;
    *cx = sx / cnt;
    *cy = sy / cnt;
    return cnt;
}

/* ---------- Persistent D-Bus Brightness & OSD ---------- */
typedef struct {
    DBusConnection *conn;
    dbus_int32_t min_v;
    dbus_int32_t max_v;
} DbusState;

static void dbus_ensure(DbusState *ds) {
    if (ds->conn && dbus_connection_get_is_connected(ds->conn)) return;
    if (ds->conn) {
        dbus_connection_unref(ds->conn);
        ds->conn = NULL;
    }
    DBusError err;
    dbus_error_init(&err);
    ds->conn = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        ds->conn = NULL;
    }
}

static int dbus_get_int(DBusConnection *conn, const char *dest, const char *path,
                        const char *iface, const char *method, dbus_int32_t *out) {
    DBusMessage *msg = dbus_message_new_method_call(dest, path, iface, method);
    if (!msg) return -1;
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 300, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }
    DBusMessageIter args;
    int rc = -1;
    if (dbus_message_iter_init(reply, &args) &&
        dbus_message_iter_get_arg_type(&args) == DBUS_TYPE_INT32) {
        dbus_message_iter_get_basic(&args, out);
        rc = 0;
    }
    dbus_message_unref(reply);
    return rc;
}

static void dbus_set_int(DBusConnection *conn, const char *dest, const char *path,
                         const char *iface, const char *method, dbus_int32_t val) {
    DBusMessage *msg = dbus_message_new_method_call(dest, path, iface, method);
    if (!msg) return;
    dbus_message_append_args(msg, DBUS_TYPE_INT32, &val, DBUS_TYPE_INVALID);
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
}

static int bright_fetch(DbusState *ds, double *pct_out) {
    dbus_ensure(ds);
    if (!ds->conn) return -1;
    const char *dest = "org.kde.Solid.PowerManagement";
    const char *path = "/org/kde/Solid/PowerManagement/Actions/BrightnessControl";
    const char *iface = "org.kde.Solid.PowerManagement.Actions.BrightnessControl";
    dbus_int32_t cur = 0, max_v = 10000, min_v = 0;
    if (dbus_get_int(ds->conn, dest, path, iface, "brightness", &cur) != 0) return -1;
    if (dbus_get_int(ds->conn, dest, path, iface, "brightnessMax", &max_v) != 0) max_v = 10000;
    if (dbus_get_int(ds->conn, dest, path, iface, "brightnessMin", &min_v) != 0) min_v = 0;
    ds->min_v = min_v;
    ds->max_v = max_v > min_v ? max_v : 10000;
    *pct_out = 100.0 * (double)(cur - ds->min_v) / (double)(ds->max_v - ds->min_v);
    return 0;
}

static void bright_apply(DbusState *ds, int pct) {
    dbus_ensure(ds);
    if (!ds->conn) return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    dbus_int32_t val = ds->min_v + (dbus_int32_t)llround(((double)(ds->max_v - ds->min_v) * pct) / 100.0);
    dbus_set_int(ds->conn,
                 "org.kde.Solid.PowerManagement",
                 "/org/kde/Solid/PowerManagement/Actions/BrightnessControl",
                 "org.kde.Solid.PowerManagement.Actions.BrightnessControl",
                 "setBrightness", val);
}

/* ---------- Persistent PulseAudio / PipeWire Volume ---------- */
typedef struct {
    pa_threaded_mainloop *ml;
    pa_context *ctx;
    int ready;
    int channels;
    double cur_pct;
    int muted;
    int fetch_done;
} AudioState;

static void pa_ctx_state_cb(pa_context *c, void *userdata) {
    AudioState *as = (AudioState *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        as->ready = 1;
        pa_threaded_mainloop_signal(as->ml, 0);
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        as->ready = 0;
        pa_threaded_mainloop_signal(as->ml, 0);
    }
}

static int audio_ensure(AudioState *as) {
    if (as->ctx && as->ready) return 0;
    if (!as->ml) {
        as->ml = pa_threaded_mainloop_new();
        if (!as->ml) return -1;
        pa_threaded_mainloop_start(as->ml);
    }
    pa_threaded_mainloop_lock(as->ml);
    if (as->ctx) {
        pa_context_disconnect(as->ctx);
        pa_context_unref(as->ctx);
        as->ctx = NULL;
        as->ready = 0;
    }
    as->ctx = pa_context_new(pa_threaded_mainloop_get_api(as->ml), "gesture-sliderd");
    if (!as->ctx) {
        pa_threaded_mainloop_unlock(as->ml);
        return -1;
    }
    pa_context_set_state_callback(as->ctx, pa_ctx_state_cb, as);
    if (pa_context_connect(as->ctx, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0) {
        pa_threaded_mainloop_unlock(as->ml);
        return -1;
    }
    while (!as->ready) {
        pa_context_state_t st = pa_context_get_state(as->ctx);
        if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) break;
        pa_threaded_mainloop_wait(as->ml);
    }
    int ok = as->ready ? 0 : -1;
    pa_threaded_mainloop_unlock(as->ml);
    return ok;
}

static void pa_sink_info_cb(pa_context *c, const pa_sink_info *i, int eol, void *userdata) {
    (void)c;
    AudioState *as = (AudioState *)userdata;
    if (eol || !i) {
        as->fetch_done = 1;
        pa_threaded_mainloop_signal(as->ml, 0);
        return;
    }
    as->channels = i->volume.channels > 0 ? i->volume.channels : 2;
    pa_volume_t avg = pa_cvolume_avg(&i->volume);
    as->cur_pct = 100.0 * (double)avg / (double)PA_VOLUME_NORM;
    if (as->cur_pct > 100.0) as->cur_pct = 100.0;
    as->muted = i->mute ? 1 : 0;
    as->fetch_done = 1;
    pa_threaded_mainloop_signal(as->ml, 0);
}

static int audio_fetch(AudioState *as, double *pct_out) {
    if (audio_ensure(as) != 0) return -1;
    pa_threaded_mainloop_lock(as->ml);
    as->fetch_done = 0;
    pa_operation *op = pa_context_get_sink_info_by_name(as->ctx, "@DEFAULT_SINK@", pa_sink_info_cb, as);
    if (op) {
        while (!as->fetch_done && as->ready) {
            pa_threaded_mainloop_wait(as->ml);
        }
        pa_operation_unref(op);
    }
    *pct_out = as->cur_pct;
    pa_threaded_mainloop_unlock(as->ml);
    return 0;
}

static void audio_apply(AudioState *as, DbusState *ds, int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (audio_ensure(as) != 0) return;

    pa_threaded_mainloop_lock(as->ml);
    if (as->muted && pct > 0) {
        pa_operation *mop = pa_context_set_sink_mute_by_name(as->ctx, "@DEFAULT_SINK@", 0, NULL, NULL);
        if (mop) pa_operation_unref(mop);
        as->muted = 0;
    }
    pa_cvolume cv;
    pa_cvolume_set(&cv, (unsigned)(as->channels > 0 ? as->channels : 2),
                   (pa_volume_t)llround(((double)pct / 100.0) * (double)PA_VOLUME_NORM));
    pa_operation *op = pa_context_set_sink_volume_by_name(as->ctx, "@DEFAULT_SINK@", &cv, NULL, NULL);
    if (op) pa_operation_unref(op);
    pa_threaded_mainloop_unlock(as->ml);

    dbus_ensure(ds);
    if (ds->conn) {
        dbus_set_int(ds->conn, "org.kde.plasmashell", "/org/kde/osdService",
                     "org.kde.osdService", "volumeChanged", (dbus_int32_t)pct);
    }
}

/* ---------- Precision Velocity Gain Curve ---------- */
static double apply_precision_delta(double norm_d, double dt_sec) {
    if (dt_sec < 0.004) dt_sec = 0.004;
    if (dt_sec > 0.120) dt_sec = 0.120;
    double vel = fabs(norm_d) / dt_sec; /* pad-lengths per second */

    /* Smooth continuous cubic S-curve:
       - Slow glide (vel <= 0.25): gain ~ 0.65 (1% ultra-smooth precision)
       - Normal swipe (vel ~ 1.0): gain ~ 1.45
       - Fast flick (vel >= 2.2): gain ~ 3.20 (full 0-100% in ~35% of pad) */
    double t = (vel - 0.20) / 2.00;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    double smooth = t * t * (3.0 - 2.0 * t);
    double gain = 0.65 + 2.55 * smooth;
    return norm_d * gain * 100.0;
}

int main(void) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime) runtime = "/tmp";
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    int sun_len = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/gesture-slider.sock", runtime);
    if (sun_len < 0 || (size_t)sun_len >= sizeof(addr.sun_path)) {
        fprintf(stderr, "Runtime socket path too long\n");
        return 1;
    }
    unlink(addr.sun_path);

    int sfd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (sfd < 0) return 1;
    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) return 1;

    TouchpadState tp = {0};
    tp.fd = -1;
    if (open_touchpad(&tp) != 0) {
        fprintf(stderr, "Failed to open touchpad evdev\n");
        return 1;
    }

    DbusState ds = {0};
    AudioState as = {0};
    audio_ensure(&as);
    dbus_ensure(&ds);

    int mode = MODE_NONE;
    double target_pct = 0.0;
    int last_sent_pct = -1;
    long long mode_start_ms = 0;

    struct pollfd pfds[2];
    pfds[0].fd = sfd;
    pfds[0].events = POLLIN;
    pfds[1].fd = tp.fd;
    pfds[1].events = POLLIN;

    while (1) {
        int timeout_ms = (mode != MODE_NONE) ? 200 : -1;
        int rc = poll(pfds, 2, timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }

        long long t_now = now_ms();
        if (mode != MODE_NONE && (t_now - mode_start_ms > 2000 || (tp.last_ms > 0 && t_now - tp.last_ms > 350))) {
            mode = MODE_NONE;
        }

        if (pfds[0].revents & POLLIN) {
            char msg[64] = {0};
            ssize_t n = recv(sfd, msg, sizeof(msg) - 1, 0);
            if (n > 0) {
                if (strncmp(msg, "start vol", 9) == 0) {
                    if (audio_fetch(&as, &target_pct) == 0) {
                        mode = MODE_VOL;
                        last_sent_pct = (int)llround(target_pct);
                        mode_start_ms = t_now;
                        double cx = 0, cy = 0;
                        if (compute_centroid(&tp, &cx, &cy) > 0) {
                            if (tp.quad_down && (t_now - tp.anchor_ms) < 200) {
                                double norm_d = -(cy - tp.anchor_y) / (double)tp.max_y;
                                double dt = (double)(t_now - tp.anchor_ms) / 1000.0;
                                target_pct += apply_precision_delta(norm_d, dt);
                                if (target_pct < 0.0) target_pct = 0.0;
                                if (target_pct > 100.0) target_pct = 100.0;
                                int rounded = (int)llround(target_pct);
                                if (rounded != last_sent_pct) {
                                    last_sent_pct = rounded;
                                    audio_apply(&as, &ds, rounded);
                                }
                            }
                            tp.last_x = cx;
                            tp.last_y = cy;
                            tp.last_ms = t_now;
                        }
                    }
                } else if (strncmp(msg, "start bright", 12) == 0) {
                    if (bright_fetch(&ds, &target_pct) == 0) {
                        mode = MODE_BRIGHT;
                        last_sent_pct = (int)llround(target_pct);
                        mode_start_ms = t_now;
                        double cx = 0, cy = 0;
                        if (compute_centroid(&tp, &cx, &cy) > 0) {
                            if (tp.quad_down && (t_now - tp.anchor_ms) < 200) {
                                double norm_d = (cx - tp.anchor_x) / (double)tp.max_x;
                                double dt = (double)(t_now - tp.anchor_ms) / 1000.0;
                                target_pct += apply_precision_delta(norm_d, dt);
                                if (target_pct < 0.0) target_pct = 0.0;
                                if (target_pct > 100.0) target_pct = 100.0;
                                int rounded = (int)llround(target_pct);
                                if (rounded != last_sent_pct) {
                                    last_sent_pct = rounded;
                                    bright_apply(&ds, rounded);
                                }
                            }
                            tp.last_x = cx;
                            tp.last_y = cy;
                            tp.last_ms = t_now;
                        }
                    }
                } else if (strncmp(msg, "stop", 4) == 0) {
                    mode = MODE_NONE;
                }
            }
        }

        if (pfds[1].revents & POLLIN) {
            struct input_event ev;
            while (read(tp.fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_ABS) {
                    if (ev.code == ABS_MT_SLOT && ev.value >= 0 && ev.value < MAX_SLOTS) {
                        tp.cur_slot = ev.value;
                    } else if (ev.code == ABS_MT_TRACKING_ID) {
                        tp.slot_active[tp.cur_slot] = (ev.value >= 0) ? 1 : 0;
                    } else if (ev.code == ABS_MT_POSITION_X) {
                        tp.slot_x[tp.cur_slot] = ev.value;
                    } else if (ev.code == ABS_MT_POSITION_Y) {
                        tp.slot_y[tp.cur_slot] = ev.value;
                    }
                } else if (ev.type == EV_KEY && ev.code == BTN_TOOL_QUADTAP) {
                    if (ev.value == 1 && !tp.quad_down) {
                        tp.quad_down = 1;
                        double cx = 0, cy = 0;
                        if (compute_centroid(&tp, &cx, &cy) > 0) {
                            tp.anchor_x = cx;
                            tp.anchor_y = cy;
                            tp.anchor_ms = now_ms();
                        }
                    } else if (ev.value == 0) {
                        tp.quad_down = 0;
                        if (mode != MODE_NONE) {
                            mode = MODE_NONE;
                        }
                    }
                } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                    if (mode != MODE_NONE) {
                        long long ev_ms = now_ms();
                        double cx = 0, cy = 0;
                        if (compute_centroid(&tp, &cx, &cy) > 0) {
                            if (tp.last_ms > 0) {
                                double dt = (double)(ev_ms - tp.last_ms) / 1000.0;
                                double norm_d = (mode == MODE_VOL)
                                    ? -(cy - tp.last_y) / (double)tp.max_y
                                    :  (cx - tp.last_x) / (double)tp.max_x;
                                if (fabs(norm_d) > 0.0005) {
                                    target_pct += apply_precision_delta(norm_d, dt);
                                    if (target_pct < 0.0) target_pct = 0.0;
                                    if (target_pct > 100.0) target_pct = 100.0;
                                    int rounded = (int)llround(target_pct);
                                    if (rounded != last_sent_pct) {
                                        last_sent_pct = rounded;
                                        if (mode == MODE_VOL) {
                                            audio_apply(&as, &ds, rounded);
                                        } else {
                                            bright_apply(&ds, rounded);
                                        }
                                    }
                                }
                            }
                            tp.last_x = cx;
                            tp.last_y = cy;
                            tp.last_ms = ev_ms;
                        }
                    }
                }
            }
        }
    }

    return 0;
}
