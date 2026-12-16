#define _POSIX_C_SOURCE 200809L
#include "backends.h"
#include "bright_sysfs_common.h"

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    SysfsBacklight bl;
    int write_fd;
} SysfsCtx;

static int sysfs_bright_init(BrightBackend *self, const PrecislideConfig *cfg) {
    SysfsCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;
    ctx->write_fd = -1;

    const char *pref = cfg ? cfg->backlight_device : "auto";
    if (sysfs_backlight_find(pref, &ctx->bl) != 0) {
        free(ctx);
        return -1;
    }

    int fd = open(ctx->bl.brightness_path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        free(ctx);
        return -1;
    }
    ctx->write_fd = fd;
    self->ctx = ctx;
    return 0;
}

static int sysfs_bright_fetch(BrightBackend *self, double *pct_out) {
    SysfsCtx *ctx = (SysfsCtx *)self->ctx;
    if (!ctx || ctx->bl.max_val == 0) return -1;
    uint32_t cur = 0;
    if (sysfs_backlight_read_raw(&ctx->bl, &cur) != 0) return -1;
    *pct_out = 100.0 * (double)cur / (double)ctx->bl.max_val;
    return 0;
}

static int sysfs_bright_apply(BrightBackend *self, int pct) {
    SysfsCtx *ctx = (SysfsCtx *)self->ctx;
    if (!ctx || ctx->write_fd < 0 || ctx->bl.max_val == 0) return -1;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    unsigned long raw = (unsigned long)llround(((double)pct / 100.0) * (double)ctx->bl.max_val);
    char buf[32];
    int n = snprintf(buf, sizeof(buf), "%lu\n", raw);
    if (n <= 0) return -1;

    if (lseek(ctx->write_fd, 0, SEEK_SET) < 0) return -1;
    return write(ctx->write_fd, buf, (size_t)n) == (ssize_t)n ? 0 : -1;
}

static void sysfs_bright_destroy(BrightBackend *self) {
    SysfsCtx *ctx = (SysfsCtx *)self->ctx;
    if (!ctx) return;
    if (ctx->write_fd >= 0) close(ctx->write_fd);
    free(ctx);
    self->ctx = NULL;
}

BrightBackend ps_bright_sysfs = {
    .name = "sysfs",
    .init = sysfs_bright_init,
    .fetch = sysfs_bright_fetch,
    .apply = sysfs_bright_apply,
    .handles_native_osd = 0,
    .destroy = sysfs_bright_destroy,
    .ctx = NULL
};
