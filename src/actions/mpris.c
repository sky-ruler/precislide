#define _POSIX_C_SOURCE 200809L
#include "precislide/actions.h"
#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <stdio.h>
#include <string.h>

static int mpris_is_playing(DBusConnection *conn, const char *owner) {
    DBusMessage *msg = dbus_message_new_method_call(
        owner, "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties", "Get");
    if (!msg) return 0;
    const char *iface = "org.mpris.MediaPlayer2.Player";
    const char *prop = "PlaybackStatus";
    dbus_message_append_args(msg, DBUS_TYPE_STRING, &iface,
                             DBUS_TYPE_STRING, &prop, DBUS_TYPE_INVALID);
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 40, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return 0;
    }
    int playing = 0;
    DBusMessageIter it, sub;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&it, &sub);
        if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_STRING) {
            const char *st = NULL;
            dbus_message_iter_get_basic(&sub, &st);
            if (st && strcmp(st, "Playing") == 0) playing = 1;
        }
    }
    dbus_message_unref(reply);
    return playing;
}

static int find_active_mpris_owner(DBusConnection *conn, char *out, size_t cap,
                                   char *list_out, size_t list_cap) {
    if (out && cap > 0) out[0] = '\0';
    if (list_out && list_cap > 0) list_out[0] = '\0';
    if (!conn) return -1;

    DBusMessage *list = dbus_message_new_method_call(
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ListNames");
    if (!list) return -1;

    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, list, 120, &err);
    dbus_message_unref(list);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }

    char first_owner[192] = "";
    char playing_owner[192] = "";
    size_t loff = 0;
    int count = 0;

    DBusMessageIter it, arr;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&it, &arr);
        while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_STRING) {
            const char *name = NULL;
            dbus_message_iter_get_basic(&arr, &name);
            if (name && strncmp(name, "org.mpris.MediaPlayer2.", 23) == 0) {
                count++;
                if (!first_owner[0]) snprintf(first_owner, sizeof(first_owner), "%s", name);
                if (!playing_owner[0] && mpris_is_playing(conn, name)) {
                    snprintf(playing_owner, sizeof(playing_owner), "%s", name);
                }
                if (list_out && loff + 64 < list_cap) {
                    loff += (size_t)snprintf(list_out + loff, list_cap - loff, "%s%s",
                                             loff ? "," : "", name + 23);
                }
            }
            dbus_message_iter_next(&arr);
        }
    }
    dbus_message_unref(reply);

    const char *chosen = playing_owner[0] ? playing_owner : first_owner;
    if (!chosen[0]) return -1;
    if (out && cap > 0) snprintf(out, cap, "%s", chosen);
    return count;
}

int ps_actions_mpris(const char *method) {
    if (!method || !*method) method = "PlayPause";
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    char target_owner[192] = "";
    if (find_active_mpris_owner(conn, target_owner, sizeof(target_owner), NULL, 0) <= 0) return -1;

    DBusMessage *call = dbus_message_new_method_call(
        target_owner,
        "/org/mpris/MediaPlayer2",
        "org.mpris.MediaPlayer2.Player",
        method);
    if (!call) return -1;
    dbus_connection_send(conn, call, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(call);
    return 0;
}

int ps_actions_mpris_seek(long long offset_us) {
    if (offset_us == 0) return 0;
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    char target_owner[192] = "";
    if (find_active_mpris_owner(conn, target_owner, sizeof(target_owner), NULL, 0) <= 0) return -1;

    DBusMessage *call = dbus_message_new_method_call(
        target_owner,
        "/org/mpris/MediaPlayer2",
        "org.mpris.MediaPlayer2.Player",
        "Seek");
    if (!call) return -1;
    dbus_int64_t val = (dbus_int64_t)offset_us;
    dbus_message_append_args(call, DBUS_TYPE_INT64, &val, DBUS_TYPE_INVALID);
    dbus_connection_send(conn, call, NULL);
    dbus_connection_flush(conn);
    dbus_message_unref(call);
    return 0;
}

int ps_actions_mpris_list(char *out_buf, size_t out_cap) {
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    int rc = find_active_mpris_owner(conn, NULL, 0, out_buf, out_cap);
    return rc > 0 ? rc : 0;
}
#else
int ps_actions_mpris(const char *method) {
    (void)method;
    return -1;
}
int ps_actions_mpris_seek(long long offset_us) {
    (void)offset_us;
    return -1;
}
int ps_actions_mpris_list(char *out_buf, size_t out_cap) {
    if (out_buf && out_cap > 0) out_buf[0] = '\0';
    return 0;
}
#endif
