#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
static const char *GNOME_DEST  = "org.gnome.Shell";
static const char *GNOME_PATH  = "/org/gnome/Shell";
static const char *GNOME_IFACE = "org.gnome.Shell";

static int gnome_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_name_has_owner(conn, GNOME_DEST)) return -1;
    return 0;
}

static void append_dict_str(DBusMessageIter *dict, const char *k, const char *v) {
    DBusMessageIter entry, var;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
    dbus_message_iter_close_container(&entry, &var);
    dbus_message_iter_close_container(dict, &entry);
}

static void append_dict_double(DBusMessageIter *dict, const char *k, double v) {
    DBusMessageIter entry, var;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "d", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_DOUBLE, &v);
    dbus_message_iter_close_container(&entry, &var);
    dbus_message_iter_close_container(dict, &entry);
}

static void gnome_show_osd(const char *icon, int pct, const char *label) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return;
    DBusMessage *msg = dbus_message_new_method_call(GNOME_DEST, GNOME_PATH, GNOME_IFACE, "ShowOSD");
    if (!msg) return;

    double level = (double)pct / 100.0;
    if (level < 0.0) level = 0.0;
    if (level > 1.0) level = 1.0;

    DBusMessageIter it, dict;
    dbus_message_iter_init_append(msg, &it);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    append_dict_str(&dict, "icon", icon);
    append_dict_double(&dict, "level", level);
    if (label && *label) append_dict_str(&dict, "label", label);
    dbus_message_iter_close_container(&it, &dict);

    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
}

static void gnome_osd_vol(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    const char *ic = (icon && *icon) ? icon :
                     (pct <= 0) ? "audio-volume-muted-symbolic" :
                     (pct < 34) ? "audio-volume-low-symbolic" :
                     (pct < 67) ? "audio-volume-medium-symbolic" :
                                  "audio-volume-high-symbolic";
    gnome_show_osd(ic, pct, label);
}

static void gnome_osd_bright(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    const char *ic = (icon && *icon) ? icon : "display-brightness-symbolic";
    gnome_show_osd(ic, pct, label);
}

static void gnome_osd_destroy(PsOsdBackend *self) {
    (void)self;
}

PsOsdBackend ps_osd_gnome = {
    .name = "gnome",
    .init = gnome_osd_init,
    .show_volume = gnome_osd_vol,
    .show_brightness = gnome_osd_bright,
    .destroy = gnome_osd_destroy,
    .ctx = NULL
};
#endif
