#include "backends.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <string.h>

static DBusConnection *g_session_bus = NULL;
static DBusConnection *g_system_bus = NULL;

DBusConnection *ps_dbus_get_bus(DBusBusType type) {
    DBusConnection **slot = (type == DBUS_BUS_SYSTEM) ? &g_system_bus : &g_session_bus;
    if (*slot && dbus_connection_get_is_connected(*slot)) {
        return *slot;
    }
    if (*slot) {
        dbus_connection_unref(*slot);
        *slot = NULL;
    }

    DBusError err;
    dbus_error_init(&err);
    *slot = dbus_bus_get(type, &err);
    if (dbus_error_is_set(&err)) {
        PS_DBG("D-Bus connect (%s) failed: %s",
               type == DBUS_BUS_SYSTEM ? "system" : "session", err.message);
        dbus_error_free(&err);
        *slot = NULL;
    }
    return *slot;
}

int ps_dbus_name_has_owner(DBusConnection *conn, const char *service) {
    if (!conn || !service) return 0;
    DBusMessage *msg = dbus_message_new_method_call(
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "NameHasOwner");
    if (!msg) return 0;

    dbus_message_append_args(msg, DBUS_TYPE_STRING, &service, DBUS_TYPE_INVALID);
    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 250, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return 0;
    }

    dbus_bool_t owned = FALSE;
    DBusMessageIter it;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_BOOLEAN) {
        dbus_message_iter_get_basic(&it, &owned);
    }
    dbus_message_unref(reply);
    return owned ? 1 : 0;
}
#else
typedef int ps_dbus_stub_t;
#endif
