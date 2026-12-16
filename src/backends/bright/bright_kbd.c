#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"

#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int use_dbus;
    int max_v;
    char sysfs_br[384];
    char sysfs_max[384];
} KbdCtx;

static int read_u32_file(const char *path, int *out) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    int v = 0;
    int ok = (fscanf(fp, "%d", &v) == 1);
    fclose(fp);
    if (!ok) return -1;
    *out = v;
    return 0;
}

static int find_sysfs_kbd(KbdCtx *ctx) {
    DIR *d = opendir("/sys/class/leds");
    if (!d) return -1;
    struct dirent *ent;
    int found = 0;
    while ((ent = readdir(d)) != NULL) {
        if (strstr(ent->d_name, "kbd_backlight") == NULL) continue;
        snprintf(ctx->sysfs_br, sizeof(ctx->sysfs_br), "/sys/class/leds/%s/brightness", ent->d_name);
        snprintf(ctx->sysfs_max, sizeof(ctx->sysfs_max), "/sys/class/leds/%s/max_brightness", ent->d_name);
        if (access(ctx->sysfs_br, W_OK) == 0 && read_u32_file(ctx->sysfs_max, &ctx->max_v) == 0 && ctx->max_v > 0) {
            found = 1;
            break;
        }
    }
    closedir(d);
    return found ? 0 : -1;
}

#ifdef PRECISLIDE_HAVE_DBUS
static int upower_kbd_call_int(DBusConnection *conn, const char *method, int *val_out) {
    DBusMessage *msg = dbus_message_new_method_call(
        "org.freedesktop.UPower",
        "/org/freedesktop/UPower/KbdBacklight",
        "org.freedesktop.UPower.KbdBacklight",
        method);
    if (!msg) return -1;
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 100, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }
    dbus_int32_t v = 0;
    int rc = -1;
    if (dbus_message_get_args(reply, NULL, DBUS_TYPE_INT32, &v, DBUS_TYPE_INVALID)) {
        *val_out = (int)v;
        rc = 0;
    }
    dbus_message_unref(reply);
    return rc;
}
#endif

static int kbd_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    KbdCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;

#ifdef PRECISLIDE_HAVE_DBUS
    DBusConnection *sys = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
    int max_v = 0;
    if (sys && ps_dbus_name_has_owner(sys, "org.freedesktop.UPower") &&
        upower_kbd_call_int(sys, "GetMaxBrightness", &max_v) == 0 && max_v > 0) {
        ctx->use_dbus = 1;
        ctx->max_v = max_v;
        self->native_max = max_v;
        self->handles_native_osd = 0;
        self->ctx = ctx;
        return 0;
    }
#endif

    if (find_sysfs_kbd(ctx) == 0) {
        ctx->use_dbus = 0;
        self->native_max = ctx->max_v;
        self->handles_native_osd = 0;
        self->ctx = ctx;
        return 0;
    }

    free(ctx);
    return -1;
}

static int kbd_fetch(PsBrightBackend *self, double *pct_out) {
    KbdCtx *ctx = (KbdCtx *)self->ctx;
    if (!ctx || ctx->max_v <= 0) return -1;
    int cur = 0;
#ifdef PRECISLIDE_HAVE_DBUS
    if (ctx->use_dbus) {
        DBusConnection *sys = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
        if (!sys || upower_kbd_call_int(sys, "GetBrightness", &cur) != 0) return -1;
        if (pct_out) *pct_out = 100.0 * (double)cur / (double)ctx->max_v;
        return 0;
    }
#endif
    if (read_u32_file(ctx->sysfs_br, &cur) != 0) return -1;
    if (pct_out) *pct_out = 100.0 * (double)cur / (double)ctx->max_v;
    return 0;
}

static int kbd_apply(PsBrightBackend *self, double raw_pct) {
    KbdCtx *ctx = (KbdCtx *)self->ctx;
    if (!ctx || ctx->max_v <= 0) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;
    int val = (int)llround((raw_pct / 100.0) * (double)ctx->max_v);

#ifdef PRECISLIDE_HAVE_DBUS
    if (ctx->use_dbus) {
        DBusConnection *sys = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
        if (!sys) return -1;
        DBusMessage *msg = dbus_message_new_method_call(
            "org.freedesktop.UPower",
            "/org/freedesktop/UPower/KbdBacklight",
            "org.freedesktop.UPower.KbdBacklight",
            "SetBrightness");
        if (!msg) return -1;
        dbus_int32_t v = (dbus_int32_t)val;
        dbus_message_append_args(msg, DBUS_TYPE_INT32, &v, DBUS_TYPE_INVALID);
        dbus_connection_send(sys, msg, NULL);
        dbus_connection_flush(sys);
        dbus_message_unref(msg);
        return 0;
    }
#endif
    int fd = open(ctx->sysfs_br, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%d\n", val);
    ssize_t w = (n > 0) ? write(fd, buf, (size_t)n) : -1;
    close(fd);
    return w > 0 ? 0 : -1;
}

static void kbd_destroy(PsBrightBackend *self) {
    free(self->ctx);
    self->ctx = NULL;
}

PsBrightBackend ps_bright_kbd = {
    .name = "kbd_backlight",
    .native_max = 3,
    .handles_native_osd = 0,
    .init = kbd_init,
    .fetch = kbd_fetch,
    .apply = kbd_apply,
    .destroy = kbd_destroy,
    .ctx = NULL
};
