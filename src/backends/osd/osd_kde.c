#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
static const char *KDE_OSD_DEST  = "org.kde.plasmashell";
static const char *KDE_OSD_PATH  = "/org/kde/osdService";
static const char *KDE_OSD_IFACE = "org.kde.osdService";

static int kde_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_name_has_owner(conn, KDE_OSD_DEST)) return -1;
    return 0;
}

static void kde_osd_send(const char *method, int pct) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return;
    DBusMessage *msg = dbus_message_new_method_call(KDE_OSD_DEST, KDE_OSD_PATH, KDE_OSD_IFACE, method);
    if (!msg) return;
    dbus_int32_t v = (dbus_int32_t)pct;
    dbus_message_append_args(msg, DBUS_TYPE_INT32, &v, DBUS_TYPE_INVALID);
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
}

static void kde_osd_vol(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    (void)icon;
    (void)label;
    kde_osd_send("volumeChanged", pct);
}

static void kde_osd_bright(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    (void)icon;
    (void)label;
    kde_osd_send("brightnessChanged", pct);
}

static void kde_osd_destroy(PsOsdBackend *self) {
    (void)self;
}

PsOsdBackend ps_osd_kde = {
    .name = "kde",
    .init = kde_osd_init,
    .show_volume = kde_osd_vol,
    .show_brightness = kde_osd_bright,
    .destroy = kde_osd_destroy,
    .ctx = NULL
};
#endif
