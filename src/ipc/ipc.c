#define _POSIX_C_SOURCE 200809L
#include "ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int ipc_server_open(const char *socket_path) {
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

void ipc_server_close(int sfd, const char *socket_path) {
    if (sfd >= 0) close(sfd);
    if (socket_path && *socket_path) unlink(socket_path);
}

int ipc_parse_message(const char *msg, IpcCommand *cmd) {
    if (!msg || !cmd) return -1;
    memset(cmd, 0, sizeof(*cmd));

    if (strncmp(msg, "stop", 4) == 0) {
        cmd->type = IPC_CMD_STOP;
        return 0;
    }
    if (strncmp(msg, "status", 6) == 0) {
        cmd->type = IPC_CMD_STATUS;
        return 0;
    }
    if (strncmp(msg, "reload", 6) == 0) {
        cmd->type = IPC_CMD_RELOAD;
        return 0;
    }
    if (strncmp(msg, "ping", 4) == 0) {
        cmd->type = IPC_CMD_PING;
        return 0;
    }
    if (strncmp(msg, "start", 5) == 0) {
        cmd->type = IPC_CMD_START;
        if (strstr(msg, "vol") != NULL) {
            cmd->target = PRECISLIDE_TARGET_VOL;
        } else if (strstr(msg, "bright") != NULL) {
            cmd->target = PRECISLIDE_TARGET_BRIGHT;
        }
        if (strstr(msg, "dir=-1") != NULL || strstr(msg, "invert=1") != NULL) {
            cmd->dir_override = -1;
        } else if (strstr(msg, "dir=1") != NULL || strstr(msg, "dir=+1") != NULL) {
            cmd->dir_override = 1;
        }
        return cmd->target != PRECISLIDE_TARGET_NONE ? 0 : -1;
    }

    return -1;
}

int ipc_server_recv(int sfd, IpcCommand *cmd) {
    if (sfd < 0 || !cmd) return -1;
    char buf[256] = {0};
    struct sockaddr_un peer = {0};
    socklen_t peer_len = sizeof(peer);

    ssize_t n = recvfrom(sfd, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&peer, &peer_len);
    if (n <= 0) return -1;
    buf[n] = '\0';

    if (ipc_parse_message(buf, cmd) != 0) return -1;
    if (peer_len > (socklen_t)sizeof(sa_family_t)) {
        cmd->peer = peer;
        cmd->peer_len = peer_len;
        cmd->has_peer = 1;
    }
    return 0;
}

int ipc_server_reply(int sfd, const IpcCommand *cmd, const char *payload) {
    if (sfd < 0 || !cmd || !cmd->has_peer || !payload) return -1;
    ssize_t n = sendto(sfd, payload, strlen(payload), 0,
                       (const struct sockaddr *)&cmd->peer, cmd->peer_len);
    return n >= 0 ? 0 : -1;
}
