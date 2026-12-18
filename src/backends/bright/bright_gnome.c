#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *GSD_DEST    = "org.gnome.SettingsDaemon.Power";
static const char *GSD_PATH    = "/org/gnome/SettingsDaemon/Power";
static const char *GSD_IFACE   = "org.gnome.SettingsDaemon.Power.Screen";

static const char *MUTTER_DEST  = "org.gnome.Mutter.DisplayConfig";
static const char *MUTTER_PATH  = "/org/gnome/Mutter/DisplayConfig";
static const char *MUTTER_IFACE = "org.gnome.Mutter.DisplayConfig";

enum {
    GNOME_MODE_GSD    = 0,
    GNOME_MODE_MUTTER = 1
};

typedef struct {
    int mode;
    PsMutterBacklightState mutter;
} GnomeBrightCtx;

static int parse_int32_variant(DBusMessageIter *val_it, dbus_int32_t *out) {
    int t = dbus_message_iter_get_arg_type(val_it);
    if (t == DBUS_TYPE_INT32) {
        dbus_message_iter_get_basic(val_it, out);
        return 0;
    }
    if (t == DBUS_TYPE_UINT32) {
        dbus_uint32_t u = 0;
        dbus_message_iter_get_basic(val_it, &u);
        *out = (dbus_int32_t)u;
        return 0;
    }
    return -1;
}

int ps_gnome_parse_mutter_backlight(DBusMessage *reply, PsMutterBacklightState *out) {
    if (!reply || !out) return -1;
    memset(out, 0, sizeof(*out));

    DBusMessageIter root;
    if (!dbus_message_iter_init(reply, &root)) return -1;

    DBusMessageIter outer_var = root;
    DBusMessageIter st;
    if (dbus_message_iter_get_arg_type(&outer_var) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&outer_var, &st);
    } else {
        st = outer_var;
    }
    if (dbus_message_iter_get_arg_type(&st) != DBUS_TYPE_STRUCT) return -1;

    DBusMessageIter tuple;
    dbus_message_iter_recurse(&st, &tuple);
    if (dbus_message_iter_get_arg_type(&tuple) != DBUS_TYPE_UINT32) return -1;
    dbus_uint32_t serial = 0;
    dbus_message_iter_get_basic(&tuple, &serial);

    if (!dbus_message_iter_next(&tuple) ||
        dbus_message_iter_get_arg_type(&tuple) != DBUS_TYPE_ARRAY) {
        return -1;
    }

    DBusMessageIter arr;
    dbus_message_iter_recurse(&tuple, &arr);

    PsMutterBacklightState fallback = {.serial = serial};
    int have_fallback = 0;

    while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_ARRAY) {
        DBusMessageIter dict;
        dbus_message_iter_recurse(&arr, &dict);

        PsMutterBacklightState cand = {
            .serial = serial,
            .min_val = 0,
            .max_val = 100,
            .value = -1
        };
        dbus_bool_t active = TRUE;

        while (dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY) {
            DBusMessageIter entry, v;
            dbus_message_iter_recurse(&dict, &entry);
            if (dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_STRING) {
                const char *key = NULL;
                dbus_message_iter_get_basic(&entry, &key);
                if (key && dbus_message_iter_next(&entry) &&
                    dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_VARIANT) {
                    dbus_message_iter_recurse(&entry, &v);
                    if (strcmp(key, "connector") == 0 &&
                        dbus_message_iter_get_arg_type(&v) == DBUS_TYPE_STRING) {
                        const char *conn_name = NULL;
                        dbus_message_iter_get_basic(&v, &conn_name);
                        if (conn_name) snprintf(cand.connector, sizeof(cand.connector), "%s", conn_name);
                    } else if (strcmp(key, "active") == 0 &&
                               dbus_message_iter_get_arg_type(&v) == DBUS_TYPE_BOOLEAN) {
                        dbus_message_iter_get_basic(&v, &active);
                    } else if (strcmp(key, "min") == 0) {
                        parse_int32_variant(&v, &cand.min_val);
                    } else if (strcmp(key, "max") == 0) {
                        parse_int32_variant(&v, &cand.max_val);
                    } else if (strcmp(key, "value") == 0) {
                        parse_int32_variant(&v, &cand.value);
                    }
                }
            }
            dbus_message_iter_next(&dict);
        }

        if (cand.connector[0] && cand.value >= 0 && cand.max_val > cand.min_val) {
            if (active) {
                *out = cand;
                return 0;
            }
            if (!have_fallback) {
                fallback = cand;
                have_fallback = 1;
            }
        }
        dbus_message_iter_next(&arr);
    }

    if (have_fallback) {
        *out = fallback;
        return 0;
    }
    return -1;
}

DBusMessage *ps_gnome_mutter_set_msg(dbus_uint32_t serial, const char *connector, dbus_int32_t val) {
    if (!connector || !*connector) return NULL;
    DBusMessage *msg = dbus_message_new_method_call(
        MUTTER_DEST, MUTTER_PATH, MUTTER_IFACE, "SetBacklight");
    if (!msg) return NULL;
    if (!dbus_message_append_args(msg,
                                  DBUS_TYPE_UINT32, &serial,
                                  DBUS_TYPE_STRING, &connector,
                                  DBUS_TYPE_INT32, &val,
                                  DBUS_TYPE_INVALID)) {
        dbus_message_unref(msg);
        return NULL;
    }
    return msg;
}

static int mutter_fetch_state(DBusConnection *conn, PsMutterBacklightState *out) {
    DBusMessage *msg = dbus_message_new_method_call(
        MUTTER_DEST, MUTTER_PATH, "org.freedesktop.DBus.Properties", "Get");
    if (!msg) return -1;
    const char *prop = "Backlight";
    dbus_message_append_args(msg,
                             DBUS_TYPE_STRING, &MUTTER_IFACE,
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

    int rc = ps_gnome_parse_mutter_backlight(reply, out);
    dbus_message_unref(reply);
    return rc;
}

static int gsd_get_bright(DBusConnection *conn, dbus_int32_t *out) {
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
    if (!conn) return -1;

    dbus_int32_t gsd_val = -1;
    if (ps_dbus_name_has_owner(conn, GSD_DEST) && gsd_get_bright(conn, &gsd_val) == 0) {
        GnomeBrightCtx *ctx = calloc(1, sizeof(*ctx));
        if (!ctx) return -1;
        ctx->mode = GNOME_MODE_GSD;
        self->native_max = 100;
        self->handles_native_osd = 1;
        self->ctx = ctx;
        return 0;
    }

    PsMutterBacklightState ms;
    if (ps_dbus_name_has_owner(conn, MUTTER_DEST) && mutter_fetch_state(conn, &ms) == 0) {
        GnomeBrightCtx *ctx = calloc(1, sizeof(*ctx));
        if (!ctx) return -1;
        ctx->mode = GNOME_MODE_MUTTER;
        ctx->mutter = ms;
        self->native_max = (int)(ms.max_val - ms.min_val);
        if (self->native_max <= 0) self->native_max = 100;
        /* Mutter SetBacklight adjusts panel without emitting GNOME Shell ShowOSD */
        self->handles_native_osd = 0;
        self->ctx = ctx;
        return 0;
    }

    return -1;
}

static int gnome_bright_fetch(PsBrightBackend *self, double *pct_out) {
    GnomeBrightCtx *ctx = (GnomeBrightCtx *)self->ctx;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!ctx || !conn || !pct_out) return -1;

    if (ctx->mode == GNOME_MODE_GSD) {
        dbus_int32_t val = 0;
        if (gsd_get_bright(conn, &val) != 0) return -1;
        *pct_out = (double)val;
        return 0;
    }

    PsMutterBacklightState ms;
    if (mutter_fetch_state(conn, &ms) != 0) return -1;
    ctx->mutter = ms;
    self->native_max = (int)(ms.max_val - ms.min_val);
    if (self->native_max <= 0) self->native_max = 100;

    double pct = 100.0 * (double)(ms.value - ms.min_val) / (double)(ms.max_val - ms.min_val);
    if (pct < 0.0) pct = 0.0;
    if (pct > 100.0) pct = 100.0;
    *pct_out = pct;
    return 0;
}

static int gnome_bright_apply(PsBrightBackend *self, double raw_pct) {
    GnomeBrightCtx *ctx = (GnomeBrightCtx *)self->ctx;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!ctx || !conn) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    if (ctx->mode == GNOME_MODE_GSD) {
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

    dbus_int32_t span = ctx->mutter.max_val - ctx->mutter.min_val;
    dbus_int32_t target = ctx->mutter.min_val + (dbus_int32_t)llround(((double)span * raw_pct) / 100.0);
    if (target < ctx->mutter.min_val) target = ctx->mutter.min_val;
    if (target > ctx->mutter.max_val) target = ctx->mutter.max_val;

    DBusMessage *msg = ps_gnome_mutter_set_msg(ctx->mutter.serial, ctx->mutter.connector, target);
    if (!msg) return -1;
    dbus_connection_send(conn, msg, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(msg);
    ctx->mutter.value = target;
    return 0;
}

static void gnome_bright_destroy(PsBrightBackend *self) {
    if (!self) return;
    free(self->ctx);
    self->ctx = NULL;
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
