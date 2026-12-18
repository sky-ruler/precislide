#define _POSIX_C_SOURCE 200809L
#include "precislide/ipc.h"
#include "precislide/log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

int ps_ipc_acquire_lock(const char *lock_path) {
    if (!lock_path || !*lock_path) return -1;
    int fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        PS_ERR("Cannot open lockfile %s: %s", lock_path, strerror(errno));
        return -1;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        if (errno == EWOULDBLOCK || errno == EAGAIN) {
            PS_ERR("Another precislided instance is already running (lock: %s)", lock_path);
        } else {
            PS_ERR("flock(%s) failed: %s", lock_path, strerror(errno));
        }
        close(fd);
        return -1;
    }
    if (ftruncate(fd, 0) == 0) {
        char pidbuf[32];
        int n = snprintf(pidbuf, sizeof(pidbuf), "%ld\n", (long)getpid());
        if (n > 0) {
            ssize_t unused = write(fd, pidbuf, (size_t)n);
            (void)unused;
        }
    }
    return fd;
}

void ps_ipc_release_lock(int lock_fd, const char *lock_path) {
    if (lock_fd >= 0) {
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
    }
    if (lock_path && *lock_path) unlink(lock_path);
}

int ps_ipc_server_open(const char *socket_path) {
    if (!socket_path || !*socket_path) return -1;

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    int n = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", socket_path);
    if (n < 0 || (size_t)n >= sizeof(addr.sun_path)) {
        PS_ERR("Socket path exceeds UNIX limit (%zu): %s", sizeof(addr.sun_path), socket_path);
        return -1;
    }

    unlink(addr.sun_path);
    int sfd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (sfd < 0) {
        PS_ERR("socket() failed: %s", strerror(errno));
        return -1;
    }

    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        PS_ERR("bind(%s) failed: %s", addr.sun_path, strerror(errno));
        close(sfd);
        return -1;
    }
    chmod(addr.sun_path, 0600);
    return sfd;
}

void ps_ipc_server_close(int sfd, const char *socket_path) {
    if (sfd >= 0) close(sfd);
    if (socket_path && *socket_path) unlink(socket_path);
}

static int cmd_prefix_eq(const char *msg, const char *kw) {
    size_t len = strlen(kw);
    if (strncmp(msg, kw, len) != 0) return 0;
    char next = msg[len];
    return next == '\0' || next == ' ' || next == '\t' || next == '\n' || next == '\r';
}

int ps_ipc_parse_message(const char *msg, PsIpcCommand *cmd) {
    if (!msg || !cmd) return -1;
    memset(cmd, 0, sizeof(*cmd));

    if (cmd_prefix_eq(msg, "stop")) {
        cmd->type = PS_IPC_STOP;
        return 0;
    }
    if (cmd_prefix_eq(msg, "status")) {
        cmd->type = PS_IPC_STATUS;
        return 0;
    }
    if (cmd_prefix_eq(msg, "reload")) {
        cmd->type = PS_IPC_RELOAD;
        return 0;
    }
    if (cmd_prefix_eq(msg, "ping")) {
        cmd->type = PS_IPC_PING;
        return 0;
    }
    if (cmd_prefix_eq(msg, "explain")) {
        cmd->type = PS_IPC_EXPLAIN;
        return 0;
    }
    if (cmd_prefix_eq(msg, "targets")) {
        cmd->type = PS_IPC_TARGETS;
        return 0;
    }
    if (cmd_prefix_eq(msg, "profile")) {
        cmd->type = PS_IPC_PROFILE;
        const char *p = msg + 7;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) return -1;
        snprintf(cmd->arg, sizeof(cmd->arg), "%s", p);
        size_t len = strlen(cmd->arg);
        while (len > 0 && (cmd->arg[len - 1] == '\n' || cmd->arg[len - 1] == '\r' || cmd->arg[len - 1] == ' ')) {
            cmd->arg[--len] = '\0';
        }
        return cmd->arg[0] ? 0 : -1;
    }
    if (cmd_prefix_eq(msg, "start")) {
        cmd->type = PS_IPC_START;
        if (strstr(msg, "bright_ext") != NULL) {
            cmd->target = PS_TARGET_BRIGHT_EXT;
        } else if (strstr(msg, "kbd_bright") != NULL) {
            cmd->target = PS_TARGET_KBD_BRIGHT;
        } else if (strstr(msg, "bright") != NULL) {
            cmd->target = PS_TARGET_BRIGHT;
        } else if (strstr(msg, "app_vol") != NULL) {
            cmd->target = PS_TARGET_APP_VOL;
            const char *colon = strstr(msg, "app_vol:");
            if (colon) {
                colon += 8;
                size_t k = 0;
                while (colon[k] && colon[k] != ' ' && colon[k] != '\t' && colon[k] != '\n' &&
                       k + 1 < sizeof(cmd->arg)) {
                    cmd->arg[k] = colon[k];
                    k++;
                }
                cmd->arg[k] = '\0';
            } else {
                snprintf(cmd->arg, sizeof(cmd->arg), "focused");
            }
        } else if (strstr(msg, "media_scrub") != NULL) {
            cmd->target = PS_TARGET_MEDIA_SCRUB;
        } else if (strstr(msg, "mic") != NULL) {
            cmd->target = PS_TARGET_MIC;
        } else if (strstr(msg, "vol") != NULL) {
            cmd->target = PS_TARGET_VOL;
        }

        if (strstr(msg, "dir=-1") != NULL || strstr(msg, "invert=1") != NULL) {
            cmd->dir_override = -1;
        } else if (strstr(msg, "dir=1") != NULL || strstr(msg, "dir=+1") != NULL) {
            cmd->dir_override = 1;
        }
        return cmd->target != PS_TARGET_NONE ? 0 : -1;
    }

    return -1;
}

int ps_ipc_parse_stream_op(const char *line, PsIpcStreamOp *op) {
    if (!line || !op) return -1;
    memset(op, 0, sizeof(*op));
    if (strstr(line, "\"hello\"") != NULL) {
        op->kind = PS_STREAM_HELLO;
        return 0;
    }
    if (strstr(line, "\"probe_targets\"") != NULL) {
        op->kind = PS_STREAM_PROBE_TARGETS;
        return 0;
    }
    if (strstr(line, "\"subscribe\"") != NULL) {
        op->kind = PS_STREAM_SUBSCRIBE;
        op->telemetry = (strstr(line, "\"telemetry\":false") == NULL) ? 1 : 0;
        op->dry_run = (strstr(line, "\"dry_run\":true") != NULL) ? 1 : 0;
        return 0;
    }
    if (strstr(line, "\"reload\"") != NULL) {
        op->kind = PS_STREAM_RELOAD;
        return 0;
    }
    return -1;
}

int ps_ipc_server_recv(int sfd, PsIpcCommand *cmd) {
    if (sfd < 0 || !cmd) return -1;
    char buf[256] = {0};
    struct sockaddr_un peer = {0};
    socklen_t peer_len = sizeof(peer);

    ssize_t n = recvfrom(sfd, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&peer, &peer_len);
    if (n <= 0) return -1;
    buf[n] = '\0';

    if (ps_ipc_parse_message(buf, cmd) != 0) return -1;
    if (peer_len > (socklen_t)sizeof(sa_family_t)) {
        cmd->peer = peer;
        cmd->peer_len = peer_len;
        cmd->has_peer = 1;
    }
    return 0;
}

int ps_ipc_server_reply(int sfd, const PsIpcCommand *cmd, const char *payload) {
    if (sfd < 0 || !cmd || !cmd->has_peer || !payload) return -1;
    ssize_t n = sendto(sfd, payload, strlen(payload), 0,
                       (const struct sockaddr *)&cmd->peer, cmd->peer_len);
    return n >= 0 ? 0 : -1;
}

void ps_ipc_derive_stream_path(const char *dgram_path, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!dgram_path || !*dgram_path) return;
    size_t len = strlen(dgram_path);
    if (len >= 5 && strcmp(dgram_path + len - 5, ".sock") == 0) {
        size_t stem = len - 5;
        if (stem + 9 < cap) {
            snprintf(out, cap, "%.*s-ctl.sock", (int)stem, dgram_path);
            return;
        }
    }
    snprintf(out, cap, "%s-ctl", dgram_path);
}

static void close_stream_client(PsIpcStreamClient *cli) {
    if (cli->fd >= 0) close(cli->fd);
    memset(cli, 0, sizeof(*cli));
    cli->fd = -1;
}

int ps_ipc_stream_open(PsIpcStreamHub *hub, const char *stream_path) {
    if (!hub || !stream_path || !*stream_path) return -1;
    memset(hub, 0, sizeof(*hub));
    hub->listen_fd = -1;
    for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
        hub->clients[i].fd = -1;
    }

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    int n = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", stream_path);
    if (n < 0 || (size_t)n >= sizeof(addr.sun_path)) return -1;

    unlink(addr.sun_path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
        close(fd);
        return -1;
    }
    chmod(addr.sun_path, 0600);
    hub->listen_fd = fd;
    snprintf(hub->path, sizeof(hub->path), "%s", stream_path);
    return 0;
}

void ps_ipc_stream_close(PsIpcStreamHub *hub) {
    if (!hub) return;
    for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
        close_stream_client(&hub->clients[i]);
    }
    if (hub->listen_fd >= 0) {
        close(hub->listen_fd);
        hub->listen_fd = -1;
    }
    if (hub->path[0]) {
        unlink(hub->path);
        hub->path[0] = '\0';
    }
}

void ps_ipc_stream_accept(PsIpcStreamHub *hub) {
    if (!hub || hub->listen_fd < 0) return;
    while (1) {
        int cfd = accept(hub->listen_fd, NULL, NULL);
        if (cfd < 0) break;
        int flags = fcntl(cfd, F_GETFL, 0);
        if (flags >= 0) (void)fcntl(cfd, F_SETFL, flags | O_NONBLOCK);
        (void)fcntl(cfd, F_SETFD, FD_CLOEXEC);

        int slot = -1;
        for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
            if (hub->clients[i].fd < 0) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            close(cfd);
            continue;
        }
        memset(&hub->clients[slot], 0, sizeof(hub->clients[slot]));
        hub->clients[slot].fd = cfd;
    }
}

int ps_ipc_stream_send_line(PsIpcStreamClient *cli, const char *line, size_t len) {
    if (!cli || cli->fd < 0 || !line || len == 0) return -1;
    ssize_t w = send(cli->fd, line, len, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (w < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 1; /* drop telemetry frame cleanly */
        close_stream_client(cli);
        return -1;
    }
    return 0;
}

void ps_ipc_stream_read_client(PsIpcStreamHub *hub, int idx, PsIpcStreamLineCb cb, void *ctx) {
    if (!hub || idx < 0 || idx >= PS_IPC_STREAM_MAX_CLIENTS) return;
    PsIpcStreamClient *cli = &hub->clients[idx];
    if (cli->fd < 0) return;

    while (1) {
        size_t avail = sizeof(cli->inbuf) - 1 - cli->inlen;
        if (avail == 0) {
            cli->inlen = 0; /* guard oversized junk line cleanly */
            avail = sizeof(cli->inbuf) - 1;
        }
        ssize_t n = recv(cli->fd, cli->inbuf + cli->inlen, avail, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            close_stream_client(cli);
            return;
        }
        if (n == 0) {
            close_stream_client(cli);
            return;
        }
        cli->inlen += (size_t)n;
        cli->inbuf[cli->inlen] = '\0';

        char *start = cli->inbuf;
        char *nl = NULL;
        while ((nl = strchr(start, '\n')) != NULL) {
            *nl = '\0';
            if (cb && *start) cb(ctx, cli, start);
            if (cli->fd < 0) return;
            start = nl + 1;
        }
        size_t rem = strlen(start);
        if (rem > 0 && start != cli->inbuf) {
            memmove(cli->inbuf, start, rem);
        }
        cli->inlen = rem;
    }
}

int ps_ipc_stream_has_telemetry_subscribers(const PsIpcStreamHub *hub, int *any_dry_run_out) {
    int count = 0;
    int dry = 0;
    if (!hub) {
        if (any_dry_run_out) *any_dry_run_out = 0;
        return 0;
    }
    for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
        if (hub->clients[i].fd >= 0 && hub->clients[i].subscribed_telemetry) {
            count++;
            if (hub->clients[i].dry_run) dry = 1;
        }
    }
    if (any_dry_run_out) *any_dry_run_out = dry;
    return count;
}

void ps_ipc_stream_broadcast_telemetry(PsIpcStreamHub *hub, const char *line, size_t len, int *any_dry_run_out) {
    int dry = 0;
    if (!hub || !line || len == 0) {
        if (any_dry_run_out) *any_dry_run_out = 0;
        return;
    }
    for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
        PsIpcStreamClient *c = &hub->clients[i];
        if (c->fd >= 0 && c->subscribed_telemetry) {
            if (c->dry_run) dry = 1;
            ps_ipc_stream_send_line(c, line, len);
        }
    }
    if (any_dry_run_out) *any_dry_run_out = dry;
}
