#include "precislide/actions.h"
#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <stdio.h>
#include <string.h>

int ps_actions_mpris(const char *method) {
    if (!method || !*method) method = "PlayPause";
    DBusConnection *conn = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (!conn) return -1;

    DBusMessage *list = dbus_message_new_method_call(
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ListNames");
    if (!list) return -1;

    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, list, 150, &err);
    dbus_message_unref(list);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return -1;
    }

    char target_owner[192] = "";
    DBusMessageIter it, arr;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&it, &arr);
        while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_STRING) {
            const char *name = NULL;
            dbus_message_iter_get_basic(&arr, &name);
            if (name && strncmp(name, "org.mpris.MediaPlayer2.", 23) == 0) {
                snprintf(target_owner, sizeof(target_owner), "%s", name);
                break;
            }
            dbus_message_iter_next(&arr);
        }
    }
    dbus_message_unref(reply);

    if (!target_owner[0]) return -1;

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
#else
int ps_actions_mpris(const char *method) {
    (void)method;
    return -1;
}
#endif
