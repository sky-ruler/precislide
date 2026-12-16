#define _POSIX_C_SOURCE 200809L
#include "precislide/actions.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

int ps_actions_exec_async(const char *command) {
    if (!command || !*command) return -1;

    /* Double-fork so init reaps grandchildren and evdev hot loop never blocks or accumulates zombies. */
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        pid_t grand = fork();
        if (grand == 0) {
            setsid();
            execl("/bin/sh", "sh", "-c", command, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return 0;
}

int ps_actions_write_custom_stream(PsTargetKind kind, const char *path, double value_0_1) {
    if (!path || !*path) return -1;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "%.4f\n", value_0_1);
    if (n <= 0) return -1;

    if (kind == PS_TARGET_PIPE) {
        int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        ssize_t w = write(fd, msg, (size_t)n);
        close(fd);
        return w > 0 ? 0 : -1;
    }

    if (kind == PS_TARGET_UNIX) {
        int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        struct sockaddr_un addr = {0};
        addr.sun_family = AF_UNIX;
        snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
        ssize_t w = sendto(fd, msg, (size_t)n, 0, (const struct sockaddr *)&addr, sizeof(addr));
        close(fd);
        return w > 0 ? 0 : -1;
    }

    return -1;
}
