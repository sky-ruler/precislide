#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    char sock_path[512];
} WobCtx;

static int resolve_wob_path(char *out, size_t cap) {
    const char *ws = getenv("WOBSOCK");
    if (ws && *ws) {
        snprintf(out, cap, "%s", ws);
        return 0;
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) {
        snprintf(out, cap, "%s/wob.sock", rt);
        return 0;
    }
    return -1;
}

static int wob_fifo_write(const char *path, int pct, int probe_only) {
    struct stat sb;
    if (stat(path, &sb) != 0 || !S_ISFIFO(sb.st_mode)) return -1;

    int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;

    if (!probe_only) {
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        char buf[16];
        int len = snprintf(buf, sizeof(buf), "%d\n", pct);
        if (len > 0) {
            ssize_t wr = write(fd, buf, (size_t)len);
            (void)wr;
        }
    }
    close(fd);
    return 0;
}

static int wob_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    char path[512];
    if (resolve_wob_path(path, sizeof(path)) != 0) return -1;
    if (wob_fifo_write(path, 0, 1) != 0) return -1;

    WobCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;
    snprintf(ctx->sock_path, sizeof(ctx->sock_path), "%s", path);
    self->ctx = ctx;
    return 0;
}

static void wob_osd_show(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)icon;
    (void)label;
    WobCtx *ctx = (WobCtx *)self->ctx;
    if (!ctx || !ctx->sock_path[0]) return;
    wob_fifo_write(ctx->sock_path, pct, 0);
}

static void wob_osd_destroy(PsOsdBackend *self) {
    if (self && self->ctx) {
        free(self->ctx);
        self->ctx = NULL;
    }
}

PsOsdBackend ps_osd_wob = {
    .name = "wob",
    .init = wob_osd_init,
    .show_volume = wob_osd_show,
    .show_brightness = wob_osd_show,
    .destroy = wob_osd_destroy,
    .ctx = NULL
};
