#include "precislide/backends.h"
#include "bright_sysfs_common.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <math.h>
#include <stdlib.h>

static int logind_bright_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
    if (!conn || !ps_dbus_name_has_owner(conn, "org.freedesktop.login1")) return -1;

    SysfsBacklight *bl = calloc(1, sizeof(*bl));
    if (!bl) return -1;
    const char *pref = cfg ? cfg->backlight_device : "auto";
    if (sysfs_backlight_find(pref, bl) != 0) {
        free(bl);
        return -1;
    }

    DBusMessage *msg = dbus_message_new_method_call(
        "org.freedesktop.login1",
        "/org/freedesktop/login1/session/auto",
        "org.freedesktop.DBus.Properties",
        "Get");
    if (!msg) {
        free(bl);
        return -1;
    }
    const char *iface = "org.freedesktop.login1.Session";
    const char *prop = "Active";
    dbus_message_append_args(msg, DBUS_TYPE_STRING, &iface, DBUS_TYPE_STRING, &prop, DBUS_TYPE_INVALID);
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 150, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        free(bl);
        return -1;
    }
    dbus_message_unref(reply);

    self->native_max = (bl->max_val > 100U && bl->max_val < 1000000U) ? (int)bl->max_val : 100;
    self->ctx = bl;
    return 0;
}

static int logind_bright_fetch(PsBrightBackend *self, double *pct_out) {
    SysfsBacklight *bl = (SysfsBacklight *)self->ctx;
    if (!bl || bl->max_val == 0) return -1;
    uint32_t cur = 0;
    if (sysfs_backlight_read_raw(bl, &cur) != 0) return -1;
    *pct_out = 100.0 * (double)cur / (double)bl->max_val;
    if (*pct_out < 0.0) *pct_out = 0.0;
    if (*pct_out > 100.0) *pct_out = 100.0;
    return 0;
}

static int logind_bright_apply(PsBrightBackend *self, double raw_pct) {
    SysfsBacklight *bl = (SysfsBacklight *)self->ctx;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
    if (!bl || !conn || bl->max_val == 0) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    const char *subsys = "backlight";
    const char *name = bl->name;
    dbus_uint32_t raw = (dbus_uint32_t)llround((raw_pct / 100.0) * (double)bl->max_val);

    DBusMessage *msg = dbus_message_new_method_call(
        "org.freedesktop.login1",
        "/org/freedesktop/login1/session/auto",
        "org.freedesktop.login1.Session",
        "SetBrightness");
    if (!msg) return -1;
    dbus_message_append_args(msg,
                             DBUS_TYPE_STRING, &subsys,
                             DBUS_TYPE_STRING, &name,
                             DBUS_TYPE_UINT32, &raw,
                             DBUS_TYPE_INVALID);
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
    return 0;
}

static void logind_bright_destroy(PsBrightBackend *self) {
    free(self->ctx);
    self->ctx = NULL;
}

PsBrightBackend ps_bright_logind = {
    .name = "logind",
    .native_max = 100,
    .handles_native_osd = 0,
    .init = logind_bright_init,
    .fetch = logind_bright_fetch,
    .apply = logind_bright_apply,
    .destroy = logind_bright_destroy,
    .ctx = NULL
};
#endif
