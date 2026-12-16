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

int ps_ipc_parse_message(const char *msg, PsIpcCommand *cmd) {
    if (!msg || !cmd) return -1;
    memset(cmd, 0, sizeof(*cmd));

    if (strncmp(msg, "stop", 4) == 0) {
        cmd->type = PS_IPC_STOP;
        return 0;
    }
    if (strncmp(msg, "status", 6) == 0) {
        cmd->type = PS_IPC_STATUS;
        return 0;
    }
    if (strncmp(msg, "reload", 6) == 0) {
        cmd->type = PS_IPC_RELOAD;
        return 0;
    }
    if (strncmp(msg, "ping", 4) == 0) {
        cmd->type = PS_IPC_PING;
        return 0;
    }
    if (strncmp(msg, "explain", 7) == 0) {
        cmd->type = PS_IPC_EXPLAIN;
        return 0;
    }
    if (strncmp(msg, "profile", 7) == 0) {
        cmd->type = PS_IPC_PROFILE;
        const char *p = msg + 7;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) return -1;
        snprintf(cmd->arg, sizeof(cmd->arg), "%s", p);
        size_t len = strlen(cmd->arg);
        while (len > 0 && (cmd->arg[len - 1] == '\n' || cmd->arg[len - 1] == ' ')) {
            cmd->arg[--len] = '\0';
        }
        return cmd->arg[0] ? 0 : -1;
    }
    if (strncmp(msg, "start", 5) == 0) {
        cmd->type = PS_IPC_START;
        if (strstr(msg, "bright_ext") != NULL) {
            cmd->target = PS_TARGET_BRIGHT_EXT;
        } else if (strstr(msg, "kbd_bright") != NULL) {
            cmd->target = PS_TARGET_KBD_BRIGHT;
        } else if (strstr(msg, "bright") != NULL) {
            cmd->target = PS_TARGET_BRIGHT;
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
