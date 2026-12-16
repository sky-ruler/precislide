#define _POSIX_C_SOURCE 200809L
#include "precislide/types.h"

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static void print_usage(const char *argv0) {
    printf("Usage: %s [-s <socket>] <command> [args...]\n"
           "Commands:\n"
           "  start <target> [dir=-1|1]        Begin slider (vol, bright, mic, app_vol[:name],\n"
           "                                   bright_ext, kbd_bright, media_scrub)\n"
           "  stop                             Stop active slider tracking\n"
           "  status                           Query daemon status JSON\n"
           "  targets                          Probe live targets (audio/monitors/players)\n"
           "  explain                          Show why the last gesture rule matched\n"
           "  profile <name>                   Switch active profile overlay\n"
           "  reload                           Reload configuration transactionally\n"
           "  ping                             Check daemon liveness\n"
           "Options:\n"
           "  -s, --socket <path>              Control socket path\n"
           "  -v, --version                    Print version\n"
           "  -h, --help                       Show this help\n",
           argv0);
}

int main(int argc, char **argv) {
    const char *sock_override = NULL;
    int arg_start = 1;

    while (arg_start < argc) {
        if ((strcmp(argv[arg_start], "-s") == 0 || strcmp(argv[arg_start], "--socket") == 0) &&
            arg_start + 1 < argc) {
            sock_override = argv[arg_start + 1];
            arg_start += 2;
        } else if (strcmp(argv[arg_start], "-v") == 0 || strcmp(argv[arg_start], "--version") == 0) {
            printf("precislide-ctl %s\n", PRECISLIDE_VERSION);
            return 0;
        } else if (strcmp(argv[arg_start], "-h") == 0 || strcmp(argv[arg_start], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            break;
        }
    }

    if (arg_start >= argc) {
        print_usage(argv[0]);
        return 1;
    }

    const char *runtime = getenv("XDG_RUNTIME_DIR");
    long uid = (long)getuid();

    struct sockaddr_un srv = {0};
    srv.sun_family = AF_UNIX;
    int n = sock_override
            ? snprintf(srv.sun_path, sizeof(srv.sun_path), "%s", sock_override)
            : (runtime && *runtime)
              ? snprintf(srv.sun_path, sizeof(srv.sun_path), "%s/precislide.sock", runtime)
              : snprintf(srv.sun_path, sizeof(srv.sun_path), "/tmp/precislide-%ld.sock", uid);
    if (n < 0 || (size_t)n >= sizeof(srv.sun_path)) {
        fprintf(stderr, "Socket path too long\n");
        return 1;
    }

    char msg[192] = {0};
    size_t pos = 0;
    for (int i = arg_start; i < argc && pos + 2 < sizeof(msg); i++) {
        if (i > arg_start) msg[pos++] = ' ';
        int w = snprintf(msg + pos, sizeof(msg) - pos, "%s", argv[i]);
        if (w < 0) break;
        pos += (size_t)w;
        if (pos >= sizeof(msg)) {
            pos = sizeof(msg) - 1;
            break;
        }
    }

    const char *verb = argv[arg_start];
    int expect_reply = (strcmp(verb, "status") == 0 ||
                        strcmp(verb, "targets") == 0 ||
                        strcmp(verb, "ping") == 0 ||
                        strcmp(verb, "reload") == 0 ||
                        strcmp(verb, "explain") == 0 ||
                        strcmp(verb, "profile") == 0);

    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) return 1;

    char reply_path[108] = {0};
    if (expect_reply) {
        struct sockaddr_un cli = {0};
        cli.sun_family = AF_UNIX;
        int cn = (runtime && *runtime)
                 ? snprintf(cli.sun_path, sizeof(cli.sun_path), "%s/precislide-ctl-%ld.sock", runtime, (long)getpid())
                 : snprintf(cli.sun_path, sizeof(cli.sun_path), "/tmp/precislide-ctl-%ld-%ld.sock", uid, (long)getpid());
        if (cn > 0 && (size_t)cn < sizeof(cli.sun_path)) {
            snprintf(reply_path, sizeof(reply_path), "%s", cli.sun_path);
            unlink(reply_path);
            if (bind(fd, (struct sockaddr *)&cli, sizeof(cli)) < 0) reply_path[0] = '\0';
        }
    }

    ssize_t sent = sendto(fd, msg, strlen(msg), 0, (const struct sockaddr *)&srv, sizeof(srv));
    int rc = (sent >= 0) ? 0 : 1;

    if (rc == 0 && expect_reply && reply_path[0]) {
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        if (poll(&pfd, 1, 500) > 0 && (pfd.revents & POLLIN)) {
            char reply[1024] = {0};
            ssize_t r = recv(fd, reply, sizeof(reply) - 1, 0);
            if (r > 0) {
                reply[r] = '\0';
                printf("%s%s", reply, (reply[r - 1] == '\n') ? "" : "\n");
            } else {
                rc = 1;
            }
        } else {
            fprintf(stderr, "Timed out waiting for daemon reply on %s\n", srv.sun_path);
            rc = 1;
        }
    }

    close(fd);
    if (reply_path[0]) unlink(reply_path);
    return rc;
}
