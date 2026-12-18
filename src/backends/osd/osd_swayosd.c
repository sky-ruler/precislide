#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <stdio.h>

static const char *SWAYOSD_DEST  = "org.erikreider.swayosd-server";
static const char *SWAYOSD_PATH  = "/org/erikreider/swayosd";
static const char *SWAYOSD_IFACE = "org.erikreider.swayosd";

static void append_swayosd_flag(DBusMessageIter *arr, const char *key, const char *val) {
    DBusMessageIter st;
    dbus_message_iter_open_container(arr, DBUS_TYPE_STRUCT, NULL, &st);
    dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &key);
    dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &val);
    dbus_message_iter_close_container(arr, &st);
}

DBusMessage *ps_osd_swayosd_build_msg(const char *icon, const char *label, int pct) {
    if (pct < 0) pct = 0;
    if (pct > 150) pct = 150;

    double frac = (double)pct / 100.0;
    if (frac > 1.0) frac = 1.0;

    char frac_buf[16];
    snprintf(frac_buf, sizeof(frac_buf), "%.3f", frac);
    const char *frac_ptr = frac_buf;

    char text_buf[96];
    if (label && *label) {
        snprintf(text_buf, sizeof(text_buf), "%s %d%%", label, pct);
    } else {
        snprintf(text_buf, sizeof(text_buf), "%d%%", pct);
    }
    const char *text_ptr = text_buf;

    DBusMessage *msg = dbus_message_new_method_call(
        SWAYOSD_DEST, SWAYOSD_PATH, SWAYOSD_IFACE, "HandleAction");
    if (!msg) return NULL;

    const char *arg_type = "CUSTOM-PROGRESS";
    const char *ic = (icon && *icon) ? icon : "audio-volume-medium-symbolic";

    DBusMessageIter it, arr;
    dbus_message_iter_init_append(msg, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &arg_type);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &frac_ptr);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "(ss)", &arr);
    append_swayosd_flag(&arr, "CUSTOM-ICON", ic);
    append_swayosd_flag(&arr, "CUSTOM-PROGRESS-TEXT", text_ptr);
    dbus_message_iter_close_container(&it, &arr);

    return msg;
}

static int swayosd_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_name_has_owner(conn, SWAYOSD_DEST)) return -1;
    return 0;
}

static void swayosd_send(const char *icon, const char *label, int pct) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return;
    DBusMessage *msg = ps_osd_swayosd_build_msg(icon, label, pct);
    if (!msg) return;
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
}

static void swayosd_osd_vol(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    const char *ic = (icon && *icon) ? icon :
                     (pct <= 0) ? "audio-volume-muted-symbolic" :
                     (pct < 34) ? "audio-volume-low-symbolic" :
                     (pct < 67) ? "audio-volume-medium-symbolic" :
                                  "audio-volume-high-symbolic";
    swayosd_send(ic, label, pct);
}

static void swayosd_osd_bright(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    const char *ic = (icon && *icon) ? icon : "display-brightness-symbolic";
    swayosd_send(ic, label, pct);
}

static void swayosd_osd_destroy(PsOsdBackend *self) {
    (void)self;
}

PsOsdBackend ps_osd_swayosd = {
    .name = "swayosd",
    .init = swayosd_osd_init,
    .show_volume = swayosd_osd_vol,
    .show_brightness = swayosd_osd_bright,
    .destroy = swayosd_osd_destroy,
    .ctx = NULL
};
#endif
