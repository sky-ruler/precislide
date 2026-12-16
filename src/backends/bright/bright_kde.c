#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <math.h>
#include <stdlib.h>

typedef struct {
    dbus_int32_t min_v;
    dbus_int32_t max_v;
} KdeBrightCtx;

static const char *KDE_DEST  = "org.kde.Solid.PowerManagement";
static const char *KDE_PATH  = "/org/kde/Solid/PowerManagement/Actions/BrightnessControl";
static const char *KDE_IFACE = "org.kde.Solid.PowerManagement.Actions.BrightnessControl";

static int kde_get_int(DBusConnection *conn, const char *method, dbus_int32_t *out) {
    DBusMessage *msg = dbus_message_new_method_call(KDE_DEST, KDE_PATH, KDE_IFACE, method);
    if (!msg) return -1;
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 150, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }
    DBusMessageIter it;
    int rc = -1;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_INT32) {
        dbus_message_iter_get_basic(&it, out);
        rc = 0;
    }
    dbus_message_unref(reply);
    return rc;
}

static int kde_bright_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn || !ps_dbus_name_has_owner(conn, KDE_DEST)) return -1;

    dbus_int32_t cur = 0;
    if (kde_get_int(conn, "brightness", &cur) != 0) return -1;

    KdeBrightCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;
    ctx->min_v = 0;
    ctx->max_v = 10000;
    self->native_max = 100; /* handles_native_osd=1: avoid spamming PowerDevil animation steps */
    self->ctx = ctx;
    return 0;
}

static int kde_bright_fetch(PsBrightBackend *self, double *pct_out) {
    KdeBrightCtx *ctx = (KdeBrightCtx *)self->ctx;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!ctx || !conn) return -1;

    dbus_int32_t cur = 0, max_v = 10000, min_v = 0;
    if (kde_get_int(conn, "brightness", &cur) != 0) return -1;
    if (kde_get_int(conn, "brightnessMax", &max_v) != 0) max_v = 10000;
    if (kde_get_int(conn, "brightnessMin", &min_v) != 0) min_v = 0;

    ctx->min_v = min_v;
    ctx->max_v = (max_v > min_v) ? max_v : 10000;
    *pct_out = 100.0 * (double)(cur - ctx->min_v) / (double)(ctx->max_v - ctx->min_v);
    return 0;
}

static int kde_bright_apply(PsBrightBackend *self, double raw_pct) {
    KdeBrightCtx *ctx = (KdeBrightCtx *)self->ctx;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!ctx || !conn) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    dbus_int32_t val = ctx->min_v +
        (dbus_int32_t)llround(((double)(ctx->max_v - ctx->min_v) * raw_pct) / 100.0);
    DBusMessage *msg = dbus_message_new_method_call(KDE_DEST, KDE_PATH, KDE_IFACE, "setBrightness");
    if (!msg) return -1;
    dbus_message_append_args(msg, DBUS_TYPE_INT32, &val, DBUS_TYPE_INVALID);
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
    return 0;
}

static void kde_bright_destroy(PsBrightBackend *self) {
    free(self->ctx);
    self->ctx = NULL;
}

PsBrightBackend ps_bright_kde = {
    .name = "kde",
    .native_max = 100,
    .handles_native_osd = 1,
    .init = kde_bright_init,
    .fetch = kde_bright_fetch,
    .apply = kde_bright_apply,
    .destroy = kde_bright_destroy,
    .ctx = NULL
};
#endif
