#define _POSIX_C_SOURCE 200809L
#include "precislide/input.h"
#include "precislide/log.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#ifdef PRECISLIDE_HAVE_UDEV
#include <libudev.h>
#endif
#ifdef PRECISLIDE_HAVE_EVDEV
#include <libevdev/libevdev.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TEST_BIT(arr, bit) (((arr)[(size_t)(bit) / 8U] >> ((size_t)(bit) % 8U)) & 1U)

#ifdef __GLIBC__
#define PS_IOCTL(fd, req, arg) ioctl((fd), (unsigned long)(req), (arg))
#else
#define PS_IOCTL(fd, req, arg) ioctl((fd), (int)(unsigned int)(req), (arg))
#endif

static int path_already_open(const PsInputManager *im, const char *path) {
    for (int i = 0; i < im->count; i++) {
        if (strcmp(im->devs[i].path, path) == 0) return 1;
    }
    for (int i = 0; i < im->kbd_count; i++) {
        if (strcmp(im->kbds[i].path, path) == 0) return 1;
    }
    return 0;
}

static int sanitize_resolution(int raw_res) {
    return (raw_res >= 5 && raw_res <= 200) ? raw_res : 0;
}

void ps_input_apply_device_config(PsTouchpadDevice *tp, const PrecislideConfig *cfg) {
    if (!tp) return;
    tp->res_x = sanitize_resolution(tp->raw_res_x);
    tp->res_y = sanitize_resolution(tp->raw_res_y);
    tp->swap_xy = 0;
    tp->invert_x = 0;
    tp->invert_y = 0;
    tp->angle_offset_rad = 0.0;
    tp->deadzone_left_mm = 0.0;
    tp->deadzone_right_mm = 0.0;

    if (!cfg) return;
    const PsDeviceRule *dr = ps_config_find_device_rule(cfg, tp->name, tp->path);
    if (!dr) return;

    if (dr->has_swap_xy) tp->swap_xy = dr->swap_xy;
    if (dr->has_invert_x) tp->invert_x = dr->invert_x;
    if (dr->has_invert_y) tp->invert_y = dr->invert_y;
    if (dr->res_x > 0) tp->res_x = dr->res_x;
    if (dr->res_y > 0) tp->res_y = dr->res_y;
    tp->angle_offset_rad = dr->angle_offset_deg * (M_PI / 180.0);
    tp->deadzone_left_mm = dr->deadzone_left_mm;
    tp->deadzone_right_mm = dr->deadzone_right_mm;
}

static int probe_touchpad(int fd, const char *path, const char *filter, PsTouchpadDevice *out) {
    unsigned char evbit[(EV_MAX / 8) + 1] = {0};
    unsigned char absbit[(ABS_MAX / 8) + 1] = {0};
    unsigned char keybit[(KEY_MAX / 8) + 1] = {0};
    unsigned char propbit[(INPUT_PROP_MAX / 8) + 1] = {0};

    if (PS_IOCTL(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) return -1;
    if (!TEST_BIT(evbit, EV_ABS) || !TEST_BIT(evbit, EV_KEY)) return -1;

    if (PS_IOCTL(fd, EVIOCGBIT(EV_ABS, sizeof(absbit)), absbit) < 0) return -1;
    if (!TEST_BIT(absbit, ABS_MT_POSITION_X) || !TEST_BIT(absbit, ABS_MT_POSITION_Y)) {
        return -1;
    }

    if (PS_IOCTL(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return -1;
    if (PS_IOCTL(fd, EVIOCGPROP(sizeof(propbit)), propbit) < 0) {
        memset(propbit, 0, sizeof(propbit));
    }

    if (TEST_BIT(propbit, INPUT_PROP_DIRECT)) return -1;
    if (!TEST_BIT(propbit, INPUT_PROP_POINTER) && !TEST_BIT(keybit, BTN_TOOL_FINGER)) {
        return -1;
    }

    char name[128] = "Unknown Touchpad";
    if (PS_IOCTL(fd, EVIOCGNAME(sizeof(name)), name) < 0) {
        snprintf(name, sizeof(name), "Unknown Touchpad");
    }

    if (filter && *filter && strcmp(filter, "auto") != 0) {
        if (strcmp(path, filter) != 0 && strstr(name, filter) == NULL) {
            return -1;
        }
    }

    struct input_absinfo abs_x = {0}, abs_y = {0};
    if (PS_IOCTL(fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) < 0 ||
        PS_IOCTL(fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) < 0) {
        return -1;
    }
    if (abs_x.maximum <= abs_x.minimum || abs_y.maximum <= abs_y.minimum) return -1;

    memset(out, 0, sizeof(*out));
    out->fd = fd;
    snprintf(out->path, sizeof(out->path), "%s", path);
    snprintf(out->name, sizeof(out->name), "%s", name);
    out->min_x = abs_x.minimum;
    out->max_x = abs_x.maximum;
    out->raw_res_x = abs_x.resolution;
    out->res_x = sanitize_resolution(abs_x.resolution);
    out->min_y = abs_y.minimum;
    out->max_y = abs_y.maximum;
    out->raw_res_y = abs_y.resolution;
    out->res_y = sanitize_resolution(abs_y.resolution);

    out->is_type_a = (!TEST_BIT(absbit, ABS_MT_SLOT) || !TEST_BIT(absbit, ABS_MT_TRACKING_ID)) ? 1 : 0;
    struct input_id dev_id = {0};
    if (PS_IOCTL(fd, EVIOCGID, &dev_id) == 0 && dev_id.bustype == BUS_BLUETOOTH) {
        out->is_bluetooth = 1;
    }
#ifdef PRECISLIDE_HAVE_EVDEV
    struct libevdev *ldev = NULL;
    if (libevdev_new_from_fd(fd, &ldev) == 0) {
        out->evdev_ctx = ldev;
    }
#endif
#ifdef INPUT_PROP_SEMI_MT
    out->is_semi_mt = TEST_BIT(propbit, INPUT_PROP_SEMI_MT) ? 1 : 0;
#endif
#ifdef INPUT_PROP_BUTTONPAD
    out->is_buttonpad = TEST_BIT(propbit, INPUT_PROP_BUTTONPAD) ? 1 : 0;
#endif
#ifdef EVIOCSCLOCKID
    int clk_mono = CLOCK_MONOTONIC;
    if (PS_IOCTL(fd, EVIOCSCLOCKID, &clk_mono) == 0) {
        out->has_mono_ev_time = 1;
    }
#endif
    return 0;
}

static int probe_keyboard(int fd) {
    unsigned char evbit[(EV_MAX / 8) + 1] = {0};
    unsigned char keybit[(KEY_MAX / 8) + 1] = {0};
    unsigned char propbit[(INPUT_PROP_MAX / 8) + 1] = {0};

    if (PS_IOCTL(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) return -1;
    if (!TEST_BIT(evbit, EV_KEY)) return -1;
    if (TEST_BIT(evbit, EV_ABS)) {
        unsigned char absbit[(ABS_MAX / 8) + 1] = {0};
        if (PS_IOCTL(fd, EVIOCGBIT(EV_ABS, sizeof(absbit)), absbit) == 0 &&
            TEST_BIT(absbit, ABS_MT_POSITION_X)) {
            return -1;
        }
    }
    if (PS_IOCTL(fd, EVIOCGPROP(sizeof(propbit)), propbit) == 0 &&
        TEST_BIT(propbit, INPUT_PROP_POINTER)) {
        return -1;
    }
    if (PS_IOCTL(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return -1;

    /* Require real alphanumeric keyboard keys (KEY_A & KEY_SPACE) + ignore precislide virtual kbd */
    if (!TEST_BIT(keybit, KEY_A) || !TEST_BIT(keybit, KEY_SPACE)) return -1;

    char name[128] = "";
    if (PS_IOCTL(fd, EVIOCGNAME(sizeof(name)), name) == 0 &&
        strstr(name, "precislide Virtual Keyboard") != NULL) {
        return -1;
    }
    return 0;
}

void ps_input_reset_slots(PsTouchpadDevice *tp) {
    if (!tp) return;
    memset(tp->slot_active, 0, sizeof(tp->slot_active));
    tp->type_a_count = 0;
    tp->tool_fingers = 0;
    tp->quad_down = 0;
    tp->anchor_pending = 0;
    tp->anchor_valid = 0;
    tp->last_ms = 0;
}

static void resync_slots_ioctl(PsTouchpadDevice *tp) {
#ifdef EVIOCGMTSLOTS
    if (!tp || tp->fd < 0 || tp->is_type_a) return;
    int32_t tid_req[1 + PRECISLIDE_MAX_SLOTS] = {ABS_MT_TRACKING_ID};
    int32_t x_req[1 + PRECISLIDE_MAX_SLOTS] = {ABS_MT_POSITION_X};
    int32_t y_req[1 + PRECISLIDE_MAX_SLOTS] = {ABS_MT_POSITION_Y};

    if (PS_IOCTL(tp->fd, EVIOCGMTSLOTS(sizeof(tid_req)), tid_req) < 0) return;
    int have_x = (PS_IOCTL(tp->fd, EVIOCGMTSLOTS(sizeof(x_req)), x_req) == 0);
    int have_y = (PS_IOCTL(tp->fd, EVIOCGMTSLOTS(sizeof(y_req)), y_req) == 0);

    for (int i = 0; i < PRECISLIDE_MAX_SLOTS; i++) {
        tp->slot_active[i] = (tid_req[1 + i] >= 0) ? 1 : 0;
        if (have_x) tp->slot_x[i] = x_req[1 + i];
        if (have_y) tp->slot_y[i] = y_req[1 + i];
    }
#else
    (void)tp;
#endif
}

int ps_input_rescan(PsInputManager *im, const PrecislideConfig *cfg) {
    if (!im) return -1;
    DIR *d = opendir("/dev/input");
    if (!d) return -1;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[384];
        int pn = snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        if (pn < 0 || (size_t)pn >= 128) continue;
        if (path_already_open(im, path)) continue;

        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;

        PsTouchpadDevice dev;
        if (im->count < PRECISLIDE_MAX_TOUCHPADS && probe_touchpad(fd, path, im->filter, &dev) == 0) {
            ps_input_apply_device_config(&dev, cfg);
            im->devs[im->count++] = dev;
            PS_INFO("Attached touchpad [%s] (%s) [semi_mt=%d type_a=%d res=%d/%d/mm]",
                    dev.path, dev.name, dev.is_semi_mt, dev.is_type_a, dev.res_x, dev.res_y);
        } else if (im->kbd_count < PRECISLIDE_MAX_TOUCHPADS && probe_keyboard(fd) == 0) {
            PsKeyboardDevice kbd = {.fd = fd};
            memcpy(kbd.path, path, (size_t)pn + 1);
            im->kbds[im->kbd_count++] = kbd;
            PS_DBG("Attached DWT keyboard [%s]", kbd.path);
        } else {
            close(fd);
        }
    }
    closedir(d);
    return im->count;
}

int ps_input_init(PsInputManager *im, const PrecislideConfig *cfg) {
    if (!im) return -1;
    memset(im, 0, sizeof(*im));
    im->inotify_fd = -1;
    im->udev_fd = -1;
    for (int i = 0; i < PRECISLIDE_MAX_TOUCHPADS; i++) {
        im->devs[i].fd = -1;
        im->kbds[i].fd = -1;
    }
    const char *filter = (cfg && cfg->device[0]) ? cfg->device : "auto";
    snprintf(im->filter, sizeof(im->filter), "%s", filter);

#ifdef PRECISLIDE_HAVE_UDEV
    struct udev *u = udev_new();
    if (u) {
        struct udev_monitor *mon = udev_monitor_new_from_netlink(u, "udev");
        if (mon &&
            udev_monitor_filter_add_match_subsystem_devtype(mon, "input", NULL) >= 0 &&
            udev_monitor_enable_receiving(mon) >= 0) {
            int ufd = udev_monitor_get_fd(mon);
            int fl = fcntl(ufd, F_GETFL, 0);
            if (fl >= 0) (void)fcntl(ufd, F_SETFL, fl | O_NONBLOCK);
            (void)fcntl(ufd, F_SETFD, FD_CLOEXEC);
            im->udev_ctx = u;
            im->udev_mon = mon;
            im->udev_fd = ufd;
        } else {
            if (mon) udev_monitor_unref(mon);
            udev_unref(u);
        }
    }
#endif
    if (im->udev_fd < 0) {
        im->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (im->inotify_fd >= 0) {
            inotify_add_watch(im->inotify_fd, "/dev/input", IN_CREATE | IN_ATTRIB);
        }
    }

    ps_input_rescan(im, cfg);
    return im->count > 0 ? 0 : -1;
}

void ps_input_destroy(PsInputManager *im) {
    if (!im) return;
    for (int i = 0; i < im->count; i++) {
#ifdef PRECISLIDE_HAVE_EVDEV
        if (im->devs[i].evdev_ctx) {
            libevdev_free((struct libevdev *)im->devs[i].evdev_ctx);
            im->devs[i].evdev_ctx = NULL;
        }
#endif
        if (im->devs[i].fd >= 0) close(im->devs[i].fd);
        im->devs[i].fd = -1;
    }
    for (int i = 0; i < im->kbd_count; i++) {
        if (im->kbds[i].fd >= 0) close(im->kbds[i].fd);
        im->kbds[i].fd = -1;
    }
#ifdef PRECISLIDE_HAVE_UDEV
    if (im->udev_mon) {
        udev_monitor_unref((struct udev_monitor *)im->udev_mon);
        im->udev_mon = NULL;
    }
    if (im->udev_ctx) {
        udev_unref((struct udev *)im->udev_ctx);
        im->udev_ctx = NULL;
    }
    im->udev_fd = -1;
#endif
    if (im->inotify_fd >= 0) {
        close(im->inotify_fd);
        im->inotify_fd = -1;
    }
    im->count = 0;
    im->kbd_count = 0;
}

int ps_input_handle_inotify(PsInputManager *im, const PrecislideConfig *cfg) {
    if (!im || im->inotify_fd < 0) return 0;
    char buf[1024];
    int saw = 0;
    while (read(im->inotify_fd, buf, sizeof(buf)) > 0) saw = 1;
    if (saw) ps_input_rescan(im, cfg);
    return saw;
}

int ps_input_handle_udev(PsInputManager *im, const PrecislideConfig *cfg) {
    if (!im || im->udev_fd < 0) return 0;
    int saw = 0;
#ifdef PRECISLIDE_HAVE_UDEV
    struct udev_monitor *mon = (struct udev_monitor *)im->udev_mon;
    if (mon) {
        struct udev_device *dev = NULL;
        while ((dev = udev_monitor_receive_device(mon)) != NULL) {
            saw = 1;
            udev_device_unref(dev);
        }
    }
    if (saw) ps_input_rescan(im, cfg);
#else
    (void)cfg;
#endif
    return saw;
}

int ps_input_list_devices(const char *filter) {
    DIR *d = opendir("/dev/input");
    if (!d) return -1;
    int found = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[384];
        int pn = snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        if (pn < 0 || (size_t)pn >= 128) continue;
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;

        PsTouchpadDevice dev;
        if (probe_touchpad(fd, path, filter, &dev) == 0) {
            printf("%-18s %-34s X:[%d..%d](%d/mm) Y:[%d..%d](%d/mm)%s%s%s\n",
                   dev.path, dev.name,
                   dev.min_x, dev.max_x, dev.res_x,
                   dev.min_y, dev.max_y, dev.res_y,
                   dev.is_semi_mt ? " [semi-mt]" : "",
                   dev.is_type_a ? " [type-a]" : "",
                   dev.is_buttonpad ? " [clickpad]" : "");
            found++;
        }
        close(fd);
    }
    closedir(d);
    if (found == 0) {
        printf("No accessible multitouch pointer touchpads found under /dev/input/event*.\n");
    }
    return found;
}

static double unit_to_mm_x(const PsTouchpadDevice *tp, double u) {
    double span = (double)(tp->max_x - tp->min_x);
    double rel = u - (double)tp->min_x;
    if (tp->invert_x) rel = span - rel;
    if (tp->res_x > 0) return rel / (double)tp->res_x;
    return (span > 0.0) ? (rel / span) * 100.0 : 0.0;
}

static double unit_to_mm_y(const PsTouchpadDevice *tp, double u) {
    double span = (double)(tp->max_y - tp->min_y);
    double rel = u - (double)tp->min_y;
    if (tp->invert_y) rel = span - rel;
    if (tp->res_y > 0) return rel / (double)tp->res_y;
    return (span > 0.0) ? (rel / span) * 70.0 : 0.0;
}

int ps_input_get_slot_mm(const PsTouchpadDevice *tp, int slot, double *x_mm, double *y_mm) {
    if (!tp || slot < 0 || slot >= PRECISLIDE_MAX_SLOTS || !tp->slot_active[slot]) return 0;
    double mx = unit_to_mm_x(tp, (double)tp->slot_x[slot]);
    double my = unit_to_mm_y(tp, (double)tp->slot_y[slot]);
    if (tp->swap_xy) {
        double tmp = mx;
        mx = my;
        my = tmp;
    }
    if (x_mm) *x_mm = mx;
    if (y_mm) *y_mm = my;
    return 1;
}

int ps_input_compute_geometry(const PsTouchpadDevice *tp, double *cx_mm, double *cy_mm,
                              double *w_mm, double *h_mm, double *spread_mm,
                              double *angle_rad, int *valid_spread) {
    if (!tp) return 0;
    double raw_w = (tp->res_x > 0) ? (double)(tp->max_x - tp->min_x) / (double)tp->res_x : 100.0;
    double raw_h = (tp->res_y > 0) ? (double)(tp->max_y - tp->min_y) / (double)tp->res_y : 70.0;
    if (w_mm) *w_mm = tp->swap_xy ? raw_h : raw_w;
    if (h_mm) *h_mm = tp->swap_xy ? raw_w : raw_h;

    double sx = 0.0, sy = 0.0;
    double xs[PRECISLIDE_MAX_SLOTS], ys[PRECISLIDE_MAX_SLOTS];
    int cnt = 0;

    for (int i = 0; i < PRECISLIDE_MAX_SLOTS; i++) {
        if (!tp->slot_active[i]) continue;
        double mx = unit_to_mm_x(tp, (double)tp->slot_x[i]);
        double my = unit_to_mm_y(tp, (double)tp->slot_y[i]);
        if (tp->swap_xy) {
            double tmp = mx;
            mx = my;
            my = tmp;
        }
        xs[cnt] = mx;
        ys[cnt] = my;
        sx += mx;
        sy += my;
        cnt++;
    }

    if (cnt == 0) {
        if (valid_spread) *valid_spread = 0;
        return 0;
    }

    double cx = sx / (double)cnt;
    double cy = sy / (double)cnt;
    if (cx_mm) *cx_mm = cx;
    if (cy_mm) *cy_mm = cy;

    double rsum = 0.0;
    for (int i = 0; i < cnt; i++) {
        rsum += hypot(xs[i] - cx, ys[i] - cy);
    }
    if (spread_mm) *spread_mm = rsum / (double)cnt;

    if (angle_rad && valid_spread) {
        if (cnt >= 2 && !tp->is_semi_mt) {
            double dist01 = hypot(xs[1] - xs[0], ys[1] - ys[0]);
            if (dist01 >= 15.0) {
                *angle_rad = atan2(ys[1] - ys[0], xs[1] - xs[0]);
                *valid_spread = 1;
            } else {
                *valid_spread = 0;
            }
        } else {
            *valid_spread = 0;
        }
    }
    return cnt;
}

static void update_tool_bit(PsTouchpadDevice *tp, uint16_t code, int32_t value) {
    int f = 0;
    if (code == BTN_TOOL_FINGER) f = 1;
    else if (code == BTN_TOOL_DOUBLETAP) f = 2;
    else if (code == BTN_TOOL_TRIPLETAP) f = 3;
    else if (code == BTN_TOOL_QUADTAP) f = 4;
#ifdef BTN_TOOL_QUINTTAP
    else if (code == BTN_TOOL_QUINTTAP) f = 5;
#endif
    if (f == 0) return;

    if (value == 1) {
        tp->tool_fingers = f;
        if (f >= 3) {
            tp->anchor_pending = 1;
        }
        if (f == 4 && !tp->quad_down) {
            tp->quad_down = 1;
        }
    } else if (value == 0) {
        if (tp->tool_fingers == f) tp->tool_fingers = 0;
        if (f == 4) tp->quad_down = 0;
        if (tp->tool_fingers < 3) {
            tp->anchor_pending = 0;
            tp->anchor_valid = 0;
        }
    }
}

int ps_input_process_event(PsTouchpadDevice *tp, int dev_index, const struct input_event *ev,
                           long long ev_ms, PsInputFrame *out, int out_cap) {
    if (!tp || !ev) return 0;
    int emitted = 0;

    if (ev->type == EV_ABS) {
        if (!tp->is_type_a) {
            if (ev->code == ABS_MT_SLOT && ev->value >= 0 && ev->value < PRECISLIDE_MAX_SLOTS) {
                tp->cur_slot = ev->value;
            } else if (ev->code == ABS_MT_TRACKING_ID) {
                tp->slot_active[tp->cur_slot] = (ev->value >= 0) ? 1 : 0;
            } else if (ev->code == ABS_MT_POSITION_X) {
                tp->slot_x[tp->cur_slot] = ev->value;
            } else if (ev->code == ABS_MT_POSITION_Y) {
                tp->slot_y[tp->cur_slot] = ev->value;
            }
        } else {
            int s = tp->type_a_count;
            if (s >= PRECISLIDE_MAX_SLOTS) s = PRECISLIDE_MAX_SLOTS - 1;
            if (ev->code == ABS_MT_POSITION_X) {
                tp->slot_active[s] = 1;
                tp->slot_x[s] = ev->value;
            } else if (ev->code == ABS_MT_POSITION_Y) {
                tp->slot_active[s] = 1;
                tp->slot_y[s] = ev->value;
            }
        }
    } else if (ev->type == EV_KEY) {
        if (ev->code == BTN_LEFT || ev->code == BTN_RIGHT || ev->code == BTN_MIDDLE) {
            if (ev->code == BTN_LEFT) tp->btn_left = (ev->value != 0) ? 1 : 0;
            tp->last_btn_ms = ev_ms;
            if (out && emitted < out_cap && ev->code == BTN_LEFT && ev->value == 1) {
                out[emitted++] = (PsInputFrame){
                    .kind = PS_INPUT_EV_CLICK,
                    .dev_index = dev_index,
                    .finger_count = tp->tool_fingers > 0 ? tp->tool_fingers : 1,
                    .btn_left = 1,
                    .timestamp_ms = ev_ms
                };
            }
        } else {
            int prev_tool = tp->tool_fingers;
            update_tool_bit(tp, ev->code, ev->value);
            if (prev_tool >= 3 && tp->tool_fingers < 3 && out && emitted < out_cap) {
                out[emitted++] = (PsInputFrame){
                    .kind = PS_INPUT_EV_TOOL_LIFT,
                    .dev_index = dev_index,
                    .timestamp_ms = ev_ms
                };
            }
        }
    } else if (ev->type == EV_SYN) {
        if (ev->code == SYN_DROPPED) {
            ps_input_reset_slots(tp);
            resync_slots_ioctl(tp);
            if (out && emitted < out_cap) {
                out[emitted++] = (PsInputFrame){
                    .kind = PS_INPUT_EV_DROP_RESET,
                    .dev_index = dev_index,
                    .timestamp_ms = ev_ms
                };
            }
        } else if (tp->is_type_a && ev->code == SYN_MT_REPORT) {
            if (tp->type_a_count < PRECISLIDE_MAX_SLOTS) tp->type_a_count++;
        } else if (ev->code == SYN_REPORT) {
            double cx = 0.0, cy = 0.0, w = 100.0, h = 70.0, spread = 0.0, ang = 0.0;
            int valid_sp = 0;
            int active_slots = ps_input_compute_geometry(tp, &cx, &cy, &w, &h, &spread, &ang, &valid_sp);
            int fingers = (tp->tool_fingers > 0) ? tp->tool_fingers : active_slots;
            if (active_slots == 0 && tp->tool_fingers == 0) fingers = 0;

            if (active_slots > 0 && tp->anchor_pending) {
                tp->anchor_x = cx;
                tp->anchor_y = cy;
                tp->anchor_ms = ev_ms;
                tp->anchor_valid = 1;
                tp->anchor_pending = 0;
            }

            tp->last_frame_ms = ev_ms;
            if (out && emitted < out_cap) {
                out[emitted++] = (PsInputFrame){
                    .kind = PS_INPUT_EV_FRAME,
                    .dev_index = dev_index,
                    .finger_count = fingers,
                    .active_slots = active_slots,
                    .cx_mm = cx,
                    .cy_mm = cy,
                    .pad_w_mm = w,
                    .pad_h_mm = h,
                    .spread_mm = spread,
                    .angle_rad = ang,
                    .valid_spread = valid_sp,
                    .btn_left = tp->btn_left,
                    .timestamp_ms = ev_ms
                };
            }

            if (tp->is_type_a) {
                memset(tp->slot_active, 0, sizeof(tp->slot_active));
                tp->type_a_count = 0;
            }
        }
    }

    return emitted;
}

int ps_input_read_touchpad(PsInputManager *im, int dev_index, PsInputFrame *out, int out_cap) {
    if (!im || dev_index < 0 || dev_index >= im->count) return 0;
    PsTouchpadDevice *tp = &im->devs[dev_index];
    if (tp->fd < 0) return 0;

    int total = 0;
    struct input_event ev;
    while (total < out_cap) {
        ssize_t n = read(tp->fd, &ev, sizeof(ev));
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == ENODEV) {
                PS_WARN("Touchpad disconnected: %s (%s)", tp->path, tp->name);
#ifdef PRECISLIDE_HAVE_EVDEV
                if (tp->evdev_ctx) {
                    libevdev_free((struct libevdev *)tp->evdev_ctx);
                    tp->evdev_ctx = NULL;
                }
#endif
                close(tp->fd);
                tp->fd = -1;
                for (int i = dev_index; i < im->count - 1; i++) im->devs[i] = im->devs[i + 1];
                im->count--;
                if (out && total < out_cap) {
                    out[total++] = (PsInputFrame){
                        .kind = PS_INPUT_EV_DROP_RESET,
                        .dev_index = dev_index,
                        .timestamp_ms = ps_now_ms()
                    };
                }
                break;
            }
            break;
        }
        if ((size_t)n != sizeof(ev)) break;
        long long ev_ms = ps_now_ms();
        if (tp->has_mono_ev_time) {
#ifdef input_event_sec
            ev_ms = (long long)ev.input_event_sec * 1000LL + (long long)(ev.input_event_usec / 1000);
#else
            ev_ms = (long long)ev.time.tv_sec * 1000LL + (long long)(ev.time.tv_usec / 1000);
#endif
        }
        total += ps_input_process_event(tp, dev_index, &ev, ev_ms,
                                        out ? (out + total) : NULL, out_cap - total);
    }
    return total;
}

static void update_mod_mask(uint32_t *mask, uint16_t code, int32_t val) {
    uint32_t bit = 0;
    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL) bit = PS_MOD_CTRL;
    else if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) bit = PS_MOD_SHIFT;
    else if (code == KEY_LEFTALT || code == KEY_RIGHTALT) bit = PS_MOD_ALT;
    else if (code == KEY_LEFTMETA || code == KEY_RIGHTMETA) bit = PS_MOD_SUPER;
    if (!bit) return;
    if (val != 0) *mask |= bit;
    else *mask &= ~bit;
}

void ps_input_read_keyboard(PsInputManager *im, int kbd_index) {
    if (!im || kbd_index < 0 || kbd_index >= im->kbd_count) return;
    int fd = im->kbds[kbd_index].fd;
    if (fd < 0) return;

    struct input_event ev;
    while (1) {
        ssize_t n = read(fd, &ev, sizeof(ev));
        if (n < 0) {
            if (errno == ENODEV) {
                close(fd);
                for (int i = kbd_index; i < im->kbd_count - 1; i++) im->kbds[i] = im->kbds[i + 1];
                im->kbd_count--;
            }
            break;
        }
        if ((size_t)n != sizeof(ev)) break;
        if (ev.type == EV_KEY) {
            uint32_t prev = im->mod_mask;
            update_mod_mask(&im->mod_mask, ev.code, ev.value);
            if (im->mod_mask == prev && ev.value == 1) {
                im->last_typing_ms = ps_now_ms();
            }
        }
    }
}
