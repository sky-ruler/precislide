#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_numeric_str(const char *s) {
    if (!s || !*s) return 0;
    while (*s) {
        if (!isdigit((unsigned char)*s)) return 0;
        s++;
    }
    return 1;
}

int ps_ctx_detect_competing_daemons(char *out_buf, size_t out_cap) {
    int count = 0;
    size_t off = 0;
    if (out_buf && out_cap > 0) out_buf[0] = '\0';

#ifdef PRECISLIDE_HAVE_DBUS
    DBusConnection *sess = ps_dbus_get_bus(DBUS_BUS_SESSION);
    if (sess && ps_dbus_name_has_owner(sess, "org.inputactions.InputActions")) {
        count++;
        if (out_buf && off + 32 < out_cap) {
            off += (size_t)snprintf(out_buf + off, out_cap - off, "%sInputActions", off ? "," : "");
        }
    }
#endif

    DIR *d = opendir("/proc");
    if (d) {
        const char *peers[] = {"libinput-gestures", "fusuma", "touchegg", "gebaar", "inputactionsd"};
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (!is_numeric_str(ent->d_name)) continue;
            char path[384], cmd[256] = "";
            snprintf(path, sizeof(path), "/proc/%s/cmdline", ent->d_name);
            FILE *fp = fopen(path, "r");
            if (!fp) continue;
            size_t n = fread(cmd, 1, sizeof(cmd) - 1, fp);
            fclose(fp);
            for (size_t k = 0; k < n; k++) {
                if (cmd[k] == '\0') cmd[k] = ' ';
            }
            for (size_t p = 0; p < sizeof(peers) / sizeof(peers[0]); p++) {
                if (strstr(cmd, peers[p]) != NULL) {
                    count++;
                    if (out_buf && off + 48 < out_cap) {
                        off += (size_t)snprintf(out_buf + off, out_cap - off, "%s%s",
                                                off ? "," : "", peers[p]);
                    }
                    break;
                }
            }
        }
        closedir(d);
    }

    return count;
}

int ps_ctx_is_session_locked(void) {
#ifdef PRECISLIDE_HAVE_DBUS
    DBusConnection *sys = ps_dbus_get_bus(DBUS_BUS_SYSTEM);
    if (sys && ps_dbus_name_has_owner(sys, "org.freedesktop.login1")) {
        DBusMessage *msg = dbus_message_new_method_call(
            "org.freedesktop.login1",
            "/org/freedesktop/login1/session/auto",
            "org.freedesktop.DBus.Properties",
            "Get");
        if (msg) {
            const char *iface = "org.freedesktop.login1.Session";
            const char *prop = "LockedHint";
            dbus_message_append_args(msg, DBUS_TYPE_STRING, &iface,
                                     DBUS_TYPE_STRING, &prop, DBUS_TYPE_INVALID);
            DBusError err;
            dbus_error_init(&err);
            DBusMessage *reply = dbus_connection_send_with_reply_and_block(sys, msg, 40, &err);
            dbus_message_unref(msg);
            if (!dbus_error_is_set(&err) && reply) {
                dbus_bool_t locked = FALSE;
                DBusMessageIter it, sub;
                if (dbus_message_iter_init(reply, &it) &&
                    dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
                    dbus_message_iter_recurse(&it, &sub);
                    if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_BOOLEAN) {
                        dbus_message_iter_get_basic(&sub, &locked);
                    }
                }
                dbus_message_unref(reply);
                if (locked) return 1;
            } else {
                dbus_error_free(&err);
                if (reply) dbus_message_unref(reply);
            }
        }
    }
#endif
    return 0;
}

void ps_ctx_refresh_active_window(char *app_buf, size_t app_cap, char *title_buf, size_t title_cap) {
    if (app_buf && app_cap > 0) app_buf[0] = '\0';
    if (title_buf && title_cap > 0) title_buf[0] = '\0';
}
