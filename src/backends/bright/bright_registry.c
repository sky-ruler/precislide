#include "backends.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_DBUS
extern BrightBackend ps_bright_kde;
extern BrightBackend ps_bright_gnome;
extern BrightBackend ps_bright_logind;
#endif
extern BrightBackend ps_bright_sysfs;

static int null_bright_init(BrightBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static int null_bright_fetch(BrightBackend *self, double *pct_out) {
    (void)self;
    *pct_out = 50.0;
    return -1;
}
static int null_bright_apply(BrightBackend *self, int pct) {
    (void)self;
    (void)pct;
    return -1;
}
static void null_bright_destroy(BrightBackend *self) {
    (void)self;
}

static BrightBackend ps_bright_null = {
    .name = "none",
    .init = null_bright_init,
    .fetch = null_bright_fetch,
    .apply = null_bright_apply,
    .handles_native_osd = 0,
    .destroy = null_bright_destroy,
    .ctx = NULL
};

BrightBackend *bright_select_backend(const PrecislideConfig *cfg) {
    BrightBackend *candidates[] = {
#ifdef PRECISLIDE_HAVE_DBUS
        &ps_bright_kde,
        &ps_bright_gnome,
        &ps_bright_logind,
#endif
        &ps_bright_sysfs,
        &ps_bright_null
    };

    const char *pref = (cfg && cfg->bright_backend[0]) ? cfg->bright_backend : "auto";
    int auto_mode = (strcasecmp(pref, "auto") == 0);

    if (strcasecmp(pref, "none") == 0) {
        ps_bright_null.init(&ps_bright_null, cfg);
        return &ps_bright_null;
    }

    size_t count = sizeof(candidates) / sizeof(candidates[0]);
    for (size_t i = 0; i < count; i++) {
        BrightBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("Brightness backend selected: %s", b->name);
            return b;
        }
    }

    PS_WARN("No working brightness backend available; brightness slider disabled");
    return &ps_bright_null;
}
