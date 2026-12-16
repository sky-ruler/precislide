#define _POSIX_C_SOURCE 200809L
#include "input.h"
#include "precislide.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TEST_BIT(arr, bit) (((arr)[(bit) / 8] >> ((bit) % 8)) & 1)

/* musl declares POSIX ioctl(int, int, ...); glibc uses unsigned long. */
#ifdef __GLIBC__
#define PS_IOCTL(fd, req, arg) ioctl((fd), (unsigned long)(req), (arg))
#else
#define PS_IOCTL(fd, req, arg) ioctl((fd), (int)(unsigned int)(req), (arg))
#endif

static int dev_already_open(const InputManager *im, const char *path) {
    for (int i = 0; i < im->count; i++) {
        if (strcmp(im->devs[i].path, path) == 0) return 1;
    }
    return 0;
}

static int probe_evdev_touchpad(int fd, const char *path, const char *filter, TouchpadDevice *out) {
    unsigned char evbit[(EV_MAX / 8) + 1] = {0};
    unsigned char absbit[(ABS_MAX / 8) + 1] = {0};
    unsigned char keybit[(KEY_MAX / 8) + 1] = {0};
    unsigned char propbit[(INPUT_PROP_MAX / 8) + 1] = {0};

    if (PS_IOCTL(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) return -1;
    if (!TEST_BIT(evbit, EV_ABS) || !TEST_BIT(evbit, EV_KEY)) return -1;

    if (PS_IOCTL(fd, EVIOCGBIT(EV_ABS, sizeof(absbit)), absbit) < 0) return -1;
    if (!TEST_BIT(absbit, ABS_MT_POSITION_X) ||
        !TEST_BIT(absbit, ABS_MT_POSITION_Y) ||
        !TEST_BIT(absbit, ABS_MT_SLOT) ||
        !TEST_BIT(absbit, ABS_MT_TRACKING_ID)) {
        return -1;
    }

    if (PS_IOCTL(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return -1;
    if (PS_IOCTL(fd, EVIOCGPROP(sizeof(propbit)), propbit) < 0) {
        memset(propbit, 0, sizeof(propbit));
    }

    /* Never attach to direct touchscreens or pen tablets. */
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
    out->res_x = abs_x.resolution;
    out->min_y = abs_y.minimum;
    out->max_y = abs_y.maximum;
    out->res_y = abs_y.resolution;
    return 0;
}

int input_manager_rescan(InputManager *im) {
    if (!im) return -1;
    DIR *d = opendir("/dev/input");
    if (!d) return -1;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (im->count >= PS_MAX_TOUCHPADS) break;
        if (strncmp(ent->d_name, "event", 5) != 0) continue;

        char path[128];
        int n = snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(path)) continue;
        if (dev_already_open(im, path)) continue;

        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        TouchpadDevice dev;
        if (probe_evdev_touchpad(fd, path, im->filter, &dev) == 0) {
            im->devs[im->count++] = dev;
            PS_INFO("Attached touchpad [%s] (%s): x=[%d..%d] res=%d/mm, y=[%d..%d] res=%d/mm",
                    dev.path, dev.name, dev.min_x, dev.max_x, dev.res_x,
                    dev.min_y, dev.max_y, dev.res_y);
        } else {
            close(fd);
        }
    }
    closedir(d);
    return im->count;
}

int input_manager_init(InputManager *im, const char *device_filter) {
    if (!im) return -1;
    memset(im, 0, sizeof(*im));
    for (int i = 0; i < PS_MAX_TOUCHPADS; i++) im->devs[i].fd = -1;
    if (device_filter && *device_filter) {
        snprintf(im->filter, sizeof(im->filter), "%s", device_filter);
    } else {
        snprintf(im->filter, sizeof(im->filter), "auto");
    }

    im->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (im->inotify_fd >= 0) {
        inotify_add_watch(im->inotify_fd, "/dev/input", IN_CREATE | IN_ATTRIB);
    }

    input_manager_rescan(im);
    return im->count > 0 ? 0 : -1;
}

void input_manager_destroy(InputManager *im) {
    if (!im) return;
    for (int i = 0; i < im->count; i++) {
        if (im->devs[i].fd >= 0) {
            close(im->devs[i].fd);
            im->devs[i].fd = -1;
        }
    }
    if (im->inotify_fd >= 0) {
        close(im->inotify_fd);
        im->inotify_fd = -1;
    }
    im->count = 0;
}

int input_manager_handle_inotify(InputManager *im) {
    if (!im || im->inotify_fd < 0) return 0;
    char buf[1024];
    int saw_event = 0;
    while (read(im->inotify_fd, buf, sizeof(buf)) > 0) {
        saw_event = 1;
    }
    if (saw_event) {
        input_manager_rescan(im);
    }
    return saw_event;
}

int input_manager_list_devices(const char *filter) {
    DIR *d = opendir("/dev/input");
    if (!d) {
        perror("opendir(/dev/input)");
        return -1;
    }
    int found = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[128];
        int n = snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(path)) continue;

        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        TouchpadDevice dev;
        if (probe_evdev_touchpad(fd, path, filter, &dev) == 0) {
            printf("%-20s  %-36s  X:[%d..%d] (%d/mm)  Y:[%d..%d] (%d/mm)\n",
                   dev.path, dev.name,
                   dev.min_x, dev.max_x, dev.res_x,
                   dev.min_y, dev.max_y, dev.res_y);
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

int input_compute_centroid(const TouchpadDevice *tp, double *cx, double *cy) {
    if (!tp || !cx || !cy) return 0;
    double sx = 0.0, sy = 0.0;
    int cnt = 0;
    for (int i = 0; i < PS_MAX_SLOTS; i++) {
        if (tp->slot_active[i]) {
            sx += (double)tp->slot_x[i];
            sy += (double)tp->slot_y[i];
            cnt++;
        }
    }
    if (cnt == 0) return 0;
    *cx = sx / (double)cnt;
    *cy = sy / (double)cnt;
    return cnt;
}

int input_process_event(TouchpadDevice *tp, int dev_index, const struct input_event *ev,
                        long long ev_ms, InputDispatchEvent *out_events, int out_cap) {
    if (!tp || !ev) return 0;
    int emitted = 0;

    if (ev->type == EV_ABS) {
        if (ev->code == ABS_MT_SLOT && ev->value >= 0 && ev->value < PS_MAX_SLOTS) {
            tp->cur_slot = ev->value;
        } else if (ev->code == ABS_MT_TRACKING_ID) {
            tp->slot_active[tp->cur_slot] = (ev->value >= 0) ? 1 : 0;
        } else if (ev->code == ABS_MT_POSITION_X) {
            tp->slot_x[tp->cur_slot] = ev->value;
        } else if (ev->code == ABS_MT_POSITION_Y) {
            tp->slot_y[tp->cur_slot] = ev->value;
        }
    } else if (ev->type == EV_KEY && ev->code == BTN_TOOL_QUADTAP) {
        if (ev->value == 1 && !tp->quad_down) {
            tp->quad_down = 1;
            tp->anchor_pending = 1;
        } else if (ev->value == 0) {
            tp->quad_down = 0;
            tp->anchor_pending = 0;
            tp->anchor_valid = 0;
            if (out_events && emitted < out_cap) {
                out_events[emitted++] = (InputDispatchEvent){
                    .kind = INPUT_EV_QUAD_LIFT,
                    .dev_index = dev_index,
                    .timestamp_ms = ev_ms
                };
            }
        }
    } else if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
        double cx = 0.0, cy = 0.0;
        if (input_compute_centroid(tp, &cx, &cy) > 0) {
            if (tp->anchor_pending) {
                tp->anchor_x = cx;
                tp->anchor_y = cy;
                tp->anchor_ms = ev_ms;
                tp->anchor_valid = 1;
                tp->anchor_pending = 0;
            }
            if (out_events && emitted < out_cap) {
                out_events[emitted++] = (InputDispatchEvent){
                    .kind = INPUT_EV_FRAME,
                    .dev_index = dev_index,
                    .cx = cx,
                    .cy = cy,
                    .timestamp_ms = ev_ms
                };
            }
        }
    }

    return emitted;
}

int input_device_read(InputManager *im, int dev_index, InputDispatchEvent *out_events, int max_events) {
    if (!im || dev_index < 0 || dev_index >= im->count) return 0;
    TouchpadDevice *tp = &im->devs[dev_index];
    if (tp->fd < 0) return 0;

    int total = 0;
    struct input_event ev;
    while (1) {
        ssize_t n = read(tp->fd, &ev, sizeof(ev));
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == ENODEV) {
                PS_WARN("Touchpad disconnected: %s (%s)", tp->path, tp->name);
                close(tp->fd);
                tp->fd = -1;
                for (int i = dev_index; i < im->count - 1; i++) {
                    im->devs[i] = im->devs[i + 1];
                }
                im->count--;
                break;
            }
            break;
        }
        if (n != sizeof(ev)) break;
        long long now = precislide_now_ms();
        total += input_process_event(tp, dev_index, &ev, now,
                                     out_events + total, max_events - total);
        if (total >= max_events) break;
    }
    return total;
}
