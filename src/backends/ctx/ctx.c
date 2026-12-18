#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static pthread_mutex_t g_ctx_mu = PTHREAD_MUTEX_INITIALIZER;
static PsFocusSnapshot g_snap = {0};
static pthread_t g_ctx_thread;
static int g_ctx_running = 0;
static int g_wake_pipe[2] = {-1, -1};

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

static void update_focus(const char *app, const char *title, int pid) {
    pthread_mutex_lock(&g_ctx_mu);
    if (app) snprintf(g_snap.app, sizeof(g_snap.app), "%s", app);
    if (title) snprintf(g_snap.title, sizeof(g_snap.title), "%s", title);
    if (pid >= 0) g_snap.pid = pid;
    pthread_mutex_unlock(&g_ctx_mu);
}

static int connect_unix_path(const char *path) {
    if (!path || !*path) return -1;
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    int n = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (n <= 0 || (size_t)n >= sizeof(addr.sun_path)) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int extract_json_str(const char *json, const char *key, char *out, size_t cap) {
    if (!json || !key || !out || cap == 0) return -1;
    out[0] = '\0';
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return -1;
    p = strchr(p + strlen(pat), ':');
    if (!p) return -1;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return -1;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
    return 0;
}

static int extract_json_int(const char *json, const char *key, int *out) {
    if (!json || !key || !out) return -1;
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return -1;
    p = strchr(p + strlen(pat), ':');
    if (!p) return -1;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (!isdigit((unsigned char)*p) && *p != '-') return -1;
    *out = atoi(p);
    return 0;
}

static void query_hypr_active(const char *sock1) {
    int fd = connect_unix_path(sock1);
    if (fd < 0) return;
    ssize_t unused = write(fd, "j/activewindow", 14);
    (void)unused;
    char buf[2048] = {0};
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return;
    char app[96] = "", title[192] = "";
    int pid = 0;
    extract_json_str(buf, "class", app, sizeof(app));
    if (!app[0]) extract_json_str(buf, "initialClass", app, sizeof(app));
    extract_json_str(buf, "title", title, sizeof(title));
    extract_json_int(buf, "pid", &pid);
    update_focus(app, title, pid);
}

static int run_hypr_watcher(void) {
    const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!sig || !*sig || !rt || !*rt) return -1;
    char sock1[256], sock2[256];
    snprintf(sock1, sizeof(sock1), "%s/hypr/%s/.socket.sock", rt, sig);
    snprintf(sock2, sizeof(sock2), "%s/hypr/%s/.socket2.sock", rt, sig);

    int fd = connect_unix_path(sock2);
    if (fd < 0) return -1;
    query_hypr_active(sock1);

    char line[1024];
    size_t len = 0;
    while (g_ctx_running) {
        struct pollfd pfds[2] = {
            {.fd = g_wake_pipe[0], .events = POLLIN},
            {.fd = fd, .events = POLLIN}
        };
        if (poll(pfds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[0].revents & POLLIN) break;
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            if (len >= sizeof(line) - 1) len = 0;
            size_t avail = sizeof(line) - 1 - len;
            ssize_t n = read(fd, line + len, avail);
            if (n <= 0) break;
            if ((size_t)n > avail) n = (ssize_t)avail;
            len += (size_t)n;
            line[len] = '\0';
            char *s = line, *nl = NULL;
            while ((nl = strchr(s, '\n')) != NULL) {
                *nl = '\0';
                if (strncmp(s, "activewindow>>", 14) == 0 ||
                    strncmp(s, "activewindowv2>>", 16) == 0) {
                    query_hypr_active(sock1);
                }
                s = nl + 1;
            }
            size_t rem = strlen(s);
            if (rem >= sizeof(line) - 1) rem = 0;
            if (rem > 0 && s != line) memmove(line, s, rem);
            len = rem;
        }
    }
    close(fd);
    return 0;
}

static int send_i3_ipc(int fd, uint32_t type, const char *payload) {
    uint32_t plen = payload ? (uint32_t)strlen(payload) : 0;
    unsigned char hdr[14];
    memcpy(hdr, "i3-ipc", 6);
    memcpy(hdr + 6, &plen, 4);
    memcpy(hdr + 10, &type, 4);
    if (write(fd, hdr, 14) != 14) return -1;
    if (plen > 0 && write(fd, payload, plen) != (ssize_t)plen) return -1;
    return 0;
}

static int run_sway_i3_watcher(void) {
    const char *sp = getenv("SWAYSOCK");
    if (!sp || !*sp) sp = getenv("I3SOCK");
    int fd = connect_unix_path(sp);
    if (fd < 0) return -1;

    if (send_i3_ipc(fd, 2u, "[\"window\"]") != 0) {
        close(fd);
        return -1;
    }

    char payload[4096];
    while (g_ctx_running) {
        struct pollfd pfds[2] = {
            {.fd = g_wake_pipe[0], .events = POLLIN},
            {.fd = fd, .events = POLLIN}
        };
        if (poll(pfds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[0].revents & POLLIN) break;
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            unsigned char hdr[14];
            if (read(fd, hdr, 14) != 14) break;
            uint32_t plen = 0;
            memcpy(&plen, hdr + 6, 4);
            size_t to_read = plen < sizeof(payload) - 1 ? plen : sizeof(payload) - 1;
            size_t got = 0;
            while (got < to_read && to_read < sizeof(payload)) {
                size_t avail = to_read - got;
                if (avail >= sizeof(payload)) avail = sizeof(payload) - 1;
                ssize_t r = read(fd, payload + got, avail);
                if (r <= 0) break;
                if ((size_t)r > avail) r = (ssize_t)avail;
                got += (size_t)r;
            }
            payload[got] = '\0';
            /* Drain excess if huge JSON tree */
            size_t rem = plen > got ? (size_t)plen - got : 0;
            char sink[256];
            while (rem > 0) {
                size_t chunk = rem < sizeof(sink) ? rem : sizeof(sink);
                ssize_t r = read(fd, sink, chunk);
                if (r <= 0) break;
                rem -= (size_t)r;
            }
            if (strstr(payload, "\"focus\"") != NULL) {
                char app[96] = "", title[192] = "";
                int pid = 0;
                extract_json_str(payload, "app_id", app, sizeof(app));
                if (!app[0]) extract_json_str(payload, "class", app, sizeof(app));
                extract_json_str(payload, "name", title, sizeof(title));
                extract_json_int(payload, "pid", &pid);
                if (app[0] || title[0]) update_focus(app, title, pid);
            }
        }
    }
    close(fd);
    return 0;
}

static int x11_nonfatal_error_handler(void *dpy, void *err) {
    (void)dpy;
    (void)err;
    return 0;
}

static int x11_io_error_handler(void *dpy) {
    (void)dpy;
    pthread_exit(NULL);
    return 0;
}

static int run_x11_watcher(void) {
    if (getenv("WAYLAND_DISPLAY") != NULL) return -1;
    const char *disp = getenv("DISPLAY");
    if (!disp || !*disp) return -1;

    void *lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return -1;

    typedef void *(*FnOpenDisp)(const char *);
    typedef int (*FnCloseDisp)(void *);
    typedef unsigned long (*FnDefaultRoot)(void *);
    typedef int (*FnConnNum)(void *);
    typedef unsigned long (*FnInternAtom)(void *, const char *, int);
    typedef int (*FnSelectInput)(void *, unsigned long, long);
    typedef int (*FnPending)(void *);
    typedef int (*FnNextEvent)(void *, void *);
    typedef int (*FnGetWinProp)(void *, unsigned long, unsigned long, long, long,
                                int, unsigned long, unsigned long *, int *,
                                unsigned long *, unsigned long *, unsigned char **);
    typedef int (*FnXErrHandler)(void *, void *);
    typedef int (*FnXIOErrHandler)(void *);
    typedef FnXErrHandler (*FnSetXErrHandler)(FnXErrHandler);
    typedef FnXIOErrHandler (*FnSetXIOErrHandler)(FnXIOErrHandler);
    typedef int (*FnFree)(void *);

    FnOpenDisp xopen = NULL;
    FnCloseDisp xclose = NULL;
    FnDefaultRoot xroot = NULL;
    FnConnNum xfd = NULL;
    FnInternAtom xatom = NULL;
    FnSelectInput xselect = NULL;
    FnPending xpend = NULL;
    FnNextEvent xnext = NULL;
    FnGetWinProp xprop = NULL;
    FnSetXErrHandler xseterr = NULL;
    FnSetXIOErrHandler xsetioerr = NULL;
    FnFree xfree = NULL;

    void *s;
    s = dlsym(lib, "XOpenDisplay"); memcpy(&xopen, &s, sizeof(s));
    s = dlsym(lib, "XCloseDisplay"); memcpy(&xclose, &s, sizeof(s));
    s = dlsym(lib, "XDefaultRootWindow"); memcpy(&xroot, &s, sizeof(s));
    s = dlsym(lib, "XConnectionNumber"); memcpy(&xfd, &s, sizeof(s));
    s = dlsym(lib, "XInternAtom"); memcpy(&xatom, &s, sizeof(s));
    s = dlsym(lib, "XSelectInput"); memcpy(&xselect, &s, sizeof(s));
    s = dlsym(lib, "XPending"); memcpy(&xpend, &s, sizeof(s));
    s = dlsym(lib, "XNextEvent"); memcpy(&xnext, &s, sizeof(s));
    s = dlsym(lib, "XGetWindowProperty"); memcpy(&xprop, &s, sizeof(s));
    s = dlsym(lib, "XSetErrorHandler"); memcpy(&xseterr, &s, sizeof(s));
    s = dlsym(lib, "XSetIOErrorHandler"); memcpy(&xsetioerr, &s, sizeof(s));
    s = dlsym(lib, "XFree"); memcpy(&xfree, &s, sizeof(s));

    if (!xopen || !xclose || !xroot || !xfd || !xatom || !xselect || !xpend || !xnext || !xprop || !xfree) {
        dlclose(lib);
        return -1;
    }

    void *dpy = xopen(NULL);
    if (!dpy) {
        dlclose(lib);
        return -1;
    }

    FnXErrHandler prev_err = xseterr ? xseterr(x11_nonfatal_error_handler) : NULL;
    FnXIOErrHandler prev_io = xsetioerr ? xsetioerr(x11_io_error_handler) : NULL;

    unsigned long root = xroot(dpy);
    unsigned long atom_active = xatom(dpy, "_NET_ACTIVE_WINDOW", 0);
    unsigned long atom_pid = xatom(dpy, "_NET_WM_PID", 0);
    unsigned long atom_name = xatom(dpy, "_NET_WM_NAME", 0);
    unsigned long atom_class = xatom(dpy, "WM_CLASS", 0);
    xselect(dpy, root, (1L << 22) /* PropertyChangeMask */);

    int conn_fd = xfd(dpy);
    unsigned char evbuf[256];
    while (g_ctx_running) {
        unsigned long act_type = 0, nitems = 0, bytes_after = 0;
        int act_fmt = 0;
        unsigned char *data = NULL;
        if (xprop(dpy, root, atom_active, 0, 1, 0, 0 /* AnyPropertyType */,
                  &act_type, &act_fmt, &nitems, &bytes_after, &data) == 0 && data) {
            if (nitems > 0) {
                unsigned long win = 0;
                memcpy(&win, data, sizeof(unsigned long));
                if (win != 0) {
                    char app[96] = "", title[192] = "";
                    int pid = 0;
                    unsigned char *pd = NULL;
                    unsigned long t2 = 0, ni2 = 0, ba2 = 0;
                    int f2 = 0;
                    if (xprop(dpy, win, atom_pid, 0, 1, 0, 0, &t2, &f2, &ni2, &ba2, &pd) == 0 && pd) {
                        if (ni2 > 0 && f2 == 32) {
                            unsigned long lpid = 0;
                            memcpy(&lpid, pd, sizeof(lpid));
                            pid = (int)lpid;
                        }
                        xfree(pd);
                    }
                    if (xprop(dpy, win, atom_class, 0, 64, 0, 0, &t2, &f2, &ni2, &ba2, &pd) == 0 && pd) {
                        if (f2 == 8 && ni2 > 0) {
                            const char *raw = (const char *)pd;
                            size_t first_len = strnlen(raw, (size_t)ni2);
                            if (first_len + 1 < (size_t)ni2 && raw[first_len + 1] != '\0') {
                                snprintf(app, sizeof(app), "%.*s",
                                         (int)((size_t)ni2 - (first_len + 1)), raw + first_len + 1);
                            } else {
                                snprintf(app, sizeof(app), "%.*s", (int)first_len, raw);
                            }
                        }
                        xfree(pd);
                    }
                    if (xprop(dpy, win, atom_name, 0, 64, 0, 0, &t2, &f2, &ni2, &ba2, &pd) == 0 && pd) {
                        snprintf(title, sizeof(title), "%s", (char *)pd);
                        xfree(pd);
                    }
                    update_focus(app, title, pid);
                }
            }
            xfree(data);
        }

        struct pollfd pfds[2] = {
            {.fd = g_wake_pipe[0], .events = POLLIN},
            {.fd = conn_fd, .events = POLLIN}
        };
        if (poll(pfds, 2, 2000) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[0].revents & POLLIN) break;
        while (xpend(dpy) > 0) xnext(dpy, evbuf);
    }

    if (xseterr) xseterr(prev_err);
    if (xsetioerr) xsetioerr(prev_io);
    xclose(dpy);
    dlclose(lib);
    return 0;
}

static int run_niri_watcher(void) {
    const char *sock = getenv("NIRI_SOCKET");
    int fd = connect_unix_path(sock);
    if (fd < 0) return -1;

    ssize_t wr = write(fd, "\"EventStream\"\n", 14);
    if (wr != 14) {
        close(fd);
        return -1;
    }

    char line[4096];
    size_t len = 0;
    while (g_ctx_running) {
        struct pollfd pfds[2] = {
            {.fd = g_wake_pipe[0], .events = POLLIN},
            {.fd = fd, .events = POLLIN}
        };
        if (poll(pfds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[0].revents & POLLIN) break;
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            if (len >= sizeof(line) - 1) len = 0;
            size_t avail = sizeof(line) - 1 - len;
            ssize_t n = read(fd, line + len, avail);
            if (n <= 0) break;
            if ((size_t)n > avail) n = (ssize_t)avail;
            len += (size_t)n;
            line[len] = '\0';
            char *s = line, *nl = NULL;
            while ((nl = strchr(s, '\n')) != NULL) {
                *nl = '\0';
                if (strstr(s, "WindowFocusChanged") != NULL || strstr(s, "WindowOpenedOrChanged") != NULL) {
                    char app[96] = "", title[192] = "";
                    int pid = 0;
                    extract_json_str(s, "app_id", app, sizeof(app));
                    extract_json_str(s, "title", title, sizeof(title));
                    extract_json_int(s, "pid", &pid);
                    if (app[0] || title[0]) update_focus(app, title, pid);
                }
                s = nl + 1;
            }
            size_t rem = strlen(s);
            if (rem >= sizeof(line) - 1) rem = 0;
            if (rem > 0 && s != line) memmove(line, s, rem);
            len = rem;
        }
    }
    close(fd);
    return 0;
}

#ifdef PRECISLIDE_HAVE_DBUS
static DBusHandlerResult dbus_focus_handler(DBusConnection *conn, DBusMessage *msg, void *user) {
    (void)conn;
    (void)user;
    if (dbus_message_is_method_call(msg, "io.github.sky_ruler.precislide.Focus", "Changed") ||
        dbus_message_is_signal(msg, "org.gnome.Shell.Extensions.FocusedWindow", "FocusedWindowChanged")) {
        const char *app = NULL;
        const char *title = NULL;
        dbus_int32_t pid = 0;
        DBusMessageIter it;
        if (dbus_message_iter_init(msg, &it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
            dbus_message_iter_get_basic(&it, &app);
            if (dbus_message_iter_next(&it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
                dbus_message_iter_get_basic(&it, &title);
            }
            if (dbus_message_iter_next(&it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_INT32) {
                dbus_message_iter_get_basic(&it, &pid);
            } else if (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_UINT32) {
                dbus_uint32_t up = 0;
                dbus_message_iter_get_basic(&it, &up);
                pid = (dbus_int32_t)up;
            }
        }
        if (app || title) update_focus(app ? app : "", title ? title : "", (int)pid);
        if (dbus_message_get_type(msg) == DBUS_MESSAGE_TYPE_METHOD_CALL) {
            DBusMessage *rep = dbus_message_new_method_return(msg);
            if (rep) {
                dbus_connection_send(conn, rep, NULL);
                dbus_message_unref(rep);
            }
        }
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static int run_dbus_desktop_focus_watcher(void) {
    int is_kde = (getenv("KDE_FULL_SESSION") != NULL);
    const char *cur_de = getenv("XDG_CURRENT_DESKTOP");
    int is_gnome = (cur_de && strstr(cur_de, "GNOME") != NULL);
    if (!is_kde && !is_gnome) return -1;

    DBusError err;
    dbus_error_init(&err);
    DBusConnection *conn = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (!conn || dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        if (conn) dbus_connection_unref(conn);
        return -1;
    }
    dbus_connection_set_exit_on_disconnect(conn, FALSE);
    dbus_bus_request_name(conn, "io.github.sky_ruler.precislide", DBUS_NAME_FLAG_REPLACE_EXISTING, &err);
    dbus_error_free(&err);
    dbus_connection_add_filter(conn, dbus_focus_handler, NULL, NULL);
    dbus_bus_add_match(conn, "type='signal',interface='org.gnome.Shell.Extensions.FocusedWindow'", &err);
    dbus_error_free(&err);

    char js_path[256] = "";
    int kwin_loaded = 0;
    if (is_kde && ps_dbus_name_has_owner(conn, "org.kde.KWin")) {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        snprintf(js_path, sizeof(js_path), "%s/precislide-kwin-focus-%ld.js",
                 (rt && *rt) ? rt : "/tmp", (long)getpid());
        FILE *fp = fopen(js_path, "w");
        if (fp) {
            fprintf(fp,
                    "function _psReport(w){if(!w)return;"
                    "callDBus('io.github.sky_ruler.precislide','/Focus',"
                    "'io.github.sky_ruler.precislide.Focus','Changed',"
                    "String(w.resourceClass||''),String(w.caption||''),"
                    "Math.round(Number(w.pid||0)));}\n"
                    "if(workspace.windowActivated)workspace.windowActivated.connect(_psReport);\n"
                    "if(workspace.activeWindow)_psReport(workspace.activeWindow);\n");
            fclose(fp);
            DBusMessage *unload = dbus_message_new_method_call(
                "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript");
            if (unload) {
                const char *pn = "precislide_focus";
                dbus_message_append_args(unload, DBUS_TYPE_STRING, &pn, DBUS_TYPE_INVALID);
                DBusMessage *ur = dbus_connection_send_with_reply_and_block(conn, unload, 150, &err);
                dbus_error_free(&err);
                dbus_message_unref(unload);
                if (ur) dbus_message_unref(ur);
            }
            DBusMessage *load = dbus_message_new_method_call(
                "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "loadScript");
            if (load) {
                const char *sp = js_path;
                const char *pn = "precislide_focus";
                dbus_message_append_args(load, DBUS_TYPE_STRING, &sp,
                                         DBUS_TYPE_STRING, &pn, DBUS_TYPE_INVALID);
                DBusMessage *lr = dbus_connection_send_with_reply_and_block(conn, load, 200, &err);
                dbus_error_free(&err);
                dbus_message_unref(load);
                if (lr) {
                    dbus_int32_t sid = -1;
                    dbus_message_get_args(lr, &err, DBUS_TYPE_INT32, &sid, DBUS_TYPE_INVALID);
                    dbus_error_free(&err);
                    dbus_message_unref(lr);
                    if (sid >= 0) {
                        kwin_loaded = 1;
                        DBusMessage *start = dbus_message_new_method_call(
                            "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "start");
                        if (start) {
                            dbus_connection_send(conn, start, NULL);
                            dbus_connection_flush(conn);
                            dbus_message_unref(start);
                        }
                    }
                }
            }
        }
    }

    int dfd = -1;
    (void)dbus_connection_get_unix_fd(conn, &dfd);
    while (g_ctx_running) {
        if (dfd >= 0) {
            struct pollfd pfds[2] = {
                {.fd = g_wake_pipe[0], .events = POLLIN},
                {.fd = dfd, .events = POLLIN}
            };
            if (poll(pfds, 2, 250) < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (pfds[0].revents & POLLIN) break;
        } else {
            struct pollfd pfd = {.fd = g_wake_pipe[0], .events = POLLIN};
            if (poll(&pfd, 1, 200) > 0 && (pfd.revents & POLLIN)) break;
        }
        dbus_connection_read_write_dispatch(conn, 0);
    }

    if (kwin_loaded) {
        DBusMessage *unload = dbus_message_new_method_call(
            "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript");
        if (unload) {
            const char *pn = "precislide_focus";
            dbus_message_append_args(unload, DBUS_TYPE_STRING, &pn, DBUS_TYPE_INVALID);
            DBusMessage *ur = dbus_connection_send_with_reply_and_block(conn, unload, 150, &err);
            dbus_error_free(&err);
            dbus_message_unref(unload);
            if (ur) dbus_message_unref(ur);
        }
    }
    if (js_path[0]) unlink(js_path);
    dbus_connection_close(conn);
    dbus_connection_unref(conn);
    return 0;
}
#endif

static void *ctx_thread_main(void *arg) {
    (void)arg;
    if (run_hypr_watcher() == 0) return NULL;
    if (run_sway_i3_watcher() == 0) return NULL;
    if (run_niri_watcher() == 0) return NULL;
#ifdef PRECISLIDE_HAVE_DBUS
    if (run_dbus_desktop_focus_watcher() == 0) return NULL;
#endif
    if (run_x11_watcher() == 0) return NULL;
    return NULL;
}

void ps_ctx_refresh_power_lid(int *power_mode, int *lid_closed) {
    if (power_mode) {
        *power_mode = 0;
        DIR *d = opendir("/sys/class/power_supply");
        if (d) {
            struct dirent *ent;
            int saw_battery = 0;
            while ((ent = readdir(d)) != NULL) {
                if (ent->d_name[0] == '.') continue;
                char tp[384], tbuf[32] = "";
                snprintf(tp, sizeof(tp), "/sys/class/power_supply/%s/type", ent->d_name);
                FILE *fp = fopen(tp, "r");
                if (!fp) continue;
                if (fgets(tbuf, sizeof(tbuf), fp)) {
                    if (strncmp(tbuf, "Mains", 5) == 0) {
                        char op[384], obuf[16] = "";
                        snprintf(op, sizeof(op), "/sys/class/power_supply/%s/online", ent->d_name);
                        FILE *ofp = fopen(op, "r");
                        if (ofp) {
                            if (fgets(obuf, sizeof(obuf), ofp) && atoi(obuf) == 1) *power_mode = 1;
                            fclose(ofp);
                        }
                    } else if (strncmp(tbuf, "Battery", 7) == 0) {
                        saw_battery = 1;
                    }
                }
                fclose(fp);
            }
            closedir(d);
            if (*power_mode == 0 && saw_battery) *power_mode = 2;
        }
    }
    if (lid_closed) {
        *lid_closed = 0;
        DIR *ld = opendir("/proc/acpi/button/lid");
        if (ld) {
            struct dirent *ent;
            while ((ent = readdir(ld)) != NULL) {
                if (ent->d_name[0] == '.') continue;
                char lp[384], lbuf[64] = "";
                snprintf(lp, sizeof(lp), "/proc/acpi/button/lid/%s/state", ent->d_name);
                FILE *fp = fopen(lp, "r");
                if (fp) {
                    if (fgets(lbuf, sizeof(lbuf), fp) && strstr(lbuf, "closed") != NULL) {
                        *lid_closed = 1;
                    }
                    fclose(fp);
                }
            }
            closedir(ld);
        }
    }
}

void ps_ctx_init(void) {
    if (g_ctx_running) return;
    if (pipe(g_wake_pipe) != 0) return;
    (void)fcntl(g_wake_pipe[0], F_SETFL, O_NONBLOCK);
    (void)fcntl(g_wake_pipe[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(g_wake_pipe[1], F_SETFD, FD_CLOEXEC);
    g_ctx_running = 1;
    if (pthread_create(&g_ctx_thread, NULL, ctx_thread_main, NULL) != 0) {
        g_ctx_running = 0;
        close(g_wake_pipe[0]);
        close(g_wake_pipe[1]);
        g_wake_pipe[0] = g_wake_pipe[1] = -1;
    }
}

void ps_ctx_destroy(void) {
    if (!g_ctx_running) return;
    g_ctx_running = 0;
    if (g_wake_pipe[1] >= 0) {
        ssize_t unused = write(g_wake_pipe[1], "x", 1);
        (void)unused;
    }
    pthread_join(g_ctx_thread, NULL);
    if (g_wake_pipe[0] >= 0) close(g_wake_pipe[0]);
    if (g_wake_pipe[1] >= 0) close(g_wake_pipe[1]);
    g_wake_pipe[0] = g_wake_pipe[1] = -1;
}

void ps_ctx_get_snapshot(PsFocusSnapshot *out) {
    if (!out) return;
    pthread_mutex_lock(&g_ctx_mu);
    *out = g_snap;
    pthread_mutex_unlock(&g_ctx_mu);
}

void ps_ctx_refresh_active_window(char *app_buf, size_t app_cap, char *title_buf, size_t title_cap) {
    PsFocusSnapshot snap;
    ps_ctx_get_snapshot(&snap);
    if (app_buf && app_cap > 0) snprintf(app_buf, app_cap, "%s", snap.app);
    if (title_buf && title_cap > 0) snprintf(title_buf, title_cap, "%s", snap.title);
}
