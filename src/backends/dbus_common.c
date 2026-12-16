#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_DBUS
#include <pthread.h>
#include <string.h>

static pthread_mutex_t g_bus_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_threads_inited = 0;
static DBusConnection *g_session_bus = NULL;
static DBusConnection *g_system_bus = NULL;

DBusConnection *ps_dbus_get_bus(DBusBusType type) {
    pthread_mutex_lock(&g_bus_mu);
    if (!g_threads_inited) {
        dbus_threads_init_default();
        g_threads_inited = 1;
    }

    DBusConnection **slot = (type == DBUS_BUS_SYSTEM) ? &g_system_bus : &g_session_bus;
    if (*slot && dbus_connection_get_is_connected(*slot)) {
        DBusConnection *res = *slot;
        pthread_mutex_unlock(&g_bus_mu);
        return res;
    }
    if (*slot) {
        dbus_connection_close(*slot);
        dbus_connection_unref(*slot);
        *slot = NULL;
    }

    DBusError err;
    dbus_error_init(&err);
    /* Private connection prevents third-party libs (e.g. libddcutil sleep_watch_thr)
     * from holding the shared singleton D-Bus I/O lock inside read_write_dispatch(). */
    *slot = dbus_bus_get_private(type, &err);
    if (dbus_error_is_set(&err) || !*slot) {
        PS_DBG("D-Bus connect (%s) failed: %s",
               type == DBUS_BUS_SYSTEM ? "system" : "session",
               dbus_error_is_set(&err) ? err.message : "unknown");
        dbus_error_free(&err);
        *slot = NULL;
    } else {
        dbus_connection_set_exit_on_disconnect(*slot, FALSE);
    }
    DBusConnection *res = *slot;
    pthread_mutex_unlock(&g_bus_mu);
    return res;
}

void ps_dbus_shutdown(void) {
    pthread_mutex_lock(&g_bus_mu);
    if (g_session_bus) {
        dbus_connection_close(g_session_bus);
        dbus_connection_unref(g_session_bus);
        g_session_bus = NULL;
    }
    if (g_system_bus) {
        dbus_connection_close(g_system_bus);
        dbus_connection_unref(g_system_bus);
        g_system_bus = NULL;
    }
    pthread_mutex_unlock(&g_bus_mu);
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
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 150, &err);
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

int ps_dbus_is_available(DBusConnection *conn, const char *service) {
    if (ps_dbus_name_has_owner(conn, service)) return 1;
    if (!conn || !service) return 0;

    DBusMessage *msg = dbus_message_new_method_call(
        "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ListActivatableNames");
    if (!msg) return 0;

    DBusError err;
    dbus_error_init(&err);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(conn, msg, 150, &err);
    dbus_message_unref(msg);
    if (dbus_error_is_set(&err) || !reply) {
        dbus_error_free(&err);
        if (reply) dbus_message_unref(reply);
        return 0;
    }

    int found = 0;
    DBusMessageIter it, arr;
    if (dbus_message_iter_init(reply, &it) &&
        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&it, &arr);
        while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_STRING) {
            const char *name = NULL;
            dbus_message_iter_get_basic(&arr, &name);
            if (name && strcmp(name, service) == 0) {
                found = 1;
                break;
            }
            dbus_message_iter_next(&arr);
        }
    }
    dbus_message_unref(reply);
    return found;
}
#else
typedef int ps_dbus_stub_t;
#endif
