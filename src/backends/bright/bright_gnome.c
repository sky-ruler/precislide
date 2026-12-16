#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <math.h>

static const char *GSD_DEST  = "org.gnome.SettingsDaemon.Power";
static const char *GSD_PATH  = "/org/gnome/SettingsDaemon/Power";
static const char *GSD_IFACE = "org.gnome.SettingsDaemon.Power.Screen";

static int gnome_get_bright(DBusConnection *conn, dbus_int32_t *out) {
    DBusMessage *msg = dbus_message_new_method_call(
        GSD_DEST, GSD_PATH, "org.freedesktop.DBus.Properties", "Get");
    if (!msg) return -1;
    const char *prop = "Brightness";
    dbus_message_append_args(msg,
                             DBUS_TYPE_STRING, &GSD_IFACE,
                             DBUS_TYPE_STRING, &prop,
                             DBUS_TYPE_INVALID);

    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 150, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }

    int rc = -1;
    DBusMessageIter it, sub;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&it, &sub);
        if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_INT32) {
            dbus_message_iter_get_basic(&sub, out);
            rc = (*out >= 0) ? 0 : -1;
        }
    }
    dbus_message_unref(reply);
    return rc;
}

static int gnome_bright_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_name_has_owner(conn, GSD_DEST)) return -1;
    dbus_int32_t val = -1;
    if (gnome_get_bright(conn, &val) != 0) return -1;
    self->native_max = 100;
    return 0;
}

static int gnome_bright_fetch(PsBrightBackend *self, double *pct_out) {
    (void)self;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return -1;
    dbus_int32_t val = 0;
    if (gnome_get_bright(conn, &val) != 0) return -1;
    *pct_out = (double)val;
    return 0;
}

static int gnome_bright_apply(PsBrightBackend *self, double raw_pct) {
    (void)self;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    DBusMessage *msg = dbus_message_new_method_call(
        GSD_DEST, GSD_PATH, "org.freedesktop.DBus.Properties", "Set");
    if (!msg) return -1;

    const char *prop = "Brightness";
    dbus_int32_t val = (dbus_int32_t)llround(raw_pct);
    DBusMessageIter it, sub;
    dbus_message_iter_init_append(msg, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &GSD_IFACE);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &prop);
    dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, "i", &sub);
    dbus_message_iter_append_basic(&sub, DBUS_TYPE_INT32, &val);
    dbus_message_iter_close_container(&it, &sub);

    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
    return 0;
}

static void gnome_bright_destroy(PsBrightBackend *self) {
    (void)self;
}

PsBrightBackend ps_bright_gnome = {
    .name = "gnome",
    .native_max = 100,
    .handles_native_osd = 1,
    .init = gnome_bright_init,
    .fetch = gnome_bright_fetch,
    .apply = gnome_bright_apply,
    .destroy = gnome_bright_destroy,
    .ctx = NULL
};
#endif
