#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    dbus_uint32_t vol_id;
    dbus_uint32_t bright_id;
} NotifyCtx;

static const char *NOTIF_DEST  = "org.freedesktop.Notifications";
static const char *NOTIF_PATH  = "/org/freedesktop/Notifications";
static const char *NOTIF_IFACE = "org.freedesktop.Notifications";

static int notify_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_is_available(conn, NOTIF_DEST)) return -1;
    NotifyCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;
    self->ctx = ctx;
    return 0;
}

static void add_hint_str(DBusMessageIter *dict, const char *k, const char *v) {
    DBusMessageIter entry, var;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
    dbus_message_iter_close_container(&entry, &var);
    dbus_message_iter_close_container(dict, &entry);
}

static void add_hint_int(DBusMessageIter *dict, const char *k, dbus_int32_t v) {
    DBusMessageIter entry, var;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "i", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_INT32, &v);
    dbus_message_iter_close_container(&entry, &var);
    dbus_message_iter_close_container(dict, &entry);
}

static void send_notif(dbus_uint32_t *id_slot, const char *sync_tag,
                       const char *icon, const char *title, int pct) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return;

    DBusMessage *msg = dbus_message_new_method_call(NOTIF_DEST, NOTIF_PATH, NOTIF_IFACE, "Notify");
    if (!msg) return;

    const char *app = "precislide";
    const char *body = "";
    char summary[96];
    snprintf(summary, sizeof(summary), "%s: %d%%", title, pct);
    const char *summary_ptr = summary;
    dbus_int32_t timeout_ms = 1400;

    DBusMessageIter it, actions, hints;
    dbus_message_iter_init_append(msg, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &app);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, id_slot);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &icon);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &summary_ptr);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &body);

    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &actions);
    dbus_message_iter_close_container(&it, &actions);

    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &hints);
    add_hint_str(&hints, "x-canonical-private-synchronous", sync_tag);
    add_hint_int(&hints, "value", (dbus_int32_t)pct);
    dbus_message_iter_close_container(&it, &hints);

    dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &timeout_ms);

    if (*id_slot == 0) {
        DBusError err;
        dbus_error_init(&err);
        DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 40, &err);
        if (!dbus_error_is_set(&err) && reply) {
            DBusMessageIter rit;
            if (dbus_message_iter_init(reply, &rit) &&
                dbus_message_iter_get_arg_type(&rit) == DBUS_TYPE_UINT32) {
                dbus_message_iter_get_basic(&rit, id_slot);
            }
            dbus_message_unref(reply);
        } else {
            dbus_error_free(&err);
        }
    } else {
        dbus_connection_send(conn, msg, NULL);
        dbus_connection_flush(conn);
    }
    dbus_message_unref(msg);
}

static void notify_osd_vol(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    NotifyCtx *ctx = (NotifyCtx *)self->ctx;
    if (!ctx) return;
    const char *ic = (icon && *icon) ? icon :
                     (pct <= 0) ? "audio-volume-muted" :
                     (pct < 34) ? "audio-volume-low" :
                     (pct < 67) ? "audio-volume-medium" : "audio-volume-high";
    const char *lbl = (label && *label) ? label : "Volume";
    send_notif(&ctx->vol_id, "precislide-volume", ic, lbl, pct);
}

static void notify_osd_bright(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    NotifyCtx *ctx = (NotifyCtx *)self->ctx;
    if (!ctx) return;
    const char *ic = (icon && *icon) ? icon : "display-brightness";
    const char *lbl = (label && *label) ? label : "Brightness";
    send_notif(&ctx->bright_id, "precislide-brightness", ic, lbl, pct);
}

static void notify_osd_destroy(PsOsdBackend *self) {
    free(self->ctx);
    self->ctx = NULL;
}

PsOsdBackend ps_osd_notify = {
    .name = "notify",
    .init = notify_osd_init,
    .show_volume = notify_osd_vol,
    .show_brightness = notify_osd_bright,
    .destroy = notify_osd_destroy,
    .ctx = NULL
};
#endif
