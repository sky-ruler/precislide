#include "precislide/backends.h"
#include "precislide/log.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_DBUS
extern PsBrightBackend ps_bright_kde;
extern PsBrightBackend ps_bright_gnome;
extern PsBrightBackend ps_bright_logind;
#endif
#ifdef PRECISLIDE_HAVE_DDCUTIL
extern PsBrightBackend ps_bright_ddc;
#endif
extern PsBrightBackend ps_bright_kbd;
extern PsBrightBackend ps_bright_sysfs;

static int null_bright_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static int null_bright_fetch(PsBrightBackend *self, double *pct_out) {
    (void)self;
    *pct_out = 50.0;
    return -1;
}
static int null_bright_apply(PsBrightBackend *self, double raw_pct) {
    (void)self;
    (void)raw_pct;
    return -1;
}
static void null_bright_destroy(PsBrightBackend *self) {
    (void)self;
}

static PsBrightBackend ps_bright_null = {
    .name = "none",
    .native_max = 100,
    .handles_native_osd = 0,
    .init = null_bright_init,
    .fetch = null_bright_fetch,
    .apply = null_bright_apply,
    .destroy = null_bright_destroy,
    .ctx = NULL
};

PsBrightBackend *ps_bright_select(const PrecislideConfig *cfg) {
    PsBrightBackend *candidates[] = {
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
        PsBrightBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("Brightness backend selected: %s (native_max=%d, native_osd=%d)",
                    b->name, b->native_max, b->handles_native_osd);
            return b;
        }
    }

    PS_WARN("No working brightness backend available yet; will retry lazily");
    return &ps_bright_null;
}

PsBrightBackend *ps_bright_select_ext(const PrecislideConfig *cfg) {
#ifdef PRECISLIDE_HAVE_DDCUTIL
    if (ps_bright_ddc.init(&ps_bright_ddc, cfg) == 0) {
        PS_INFO("External monitor backend selected: %s (native_max=%d)",
                ps_bright_ddc.name, ps_bright_ddc.native_max);
        return &ps_bright_ddc;
    }
#else
    (void)cfg;
#endif
    return &ps_bright_null;
}

PsBrightBackend *ps_bright_select_kbd(const PrecislideConfig *cfg) {
    if (ps_bright_kbd.init(&ps_bright_kbd, cfg) == 0) {
        PS_INFO("Keyboard backlight backend selected: %s (native_max=%d)",
                ps_bright_kbd.name, ps_bright_kbd.native_max);
        return &ps_bright_kbd;
    }
    return &ps_bright_null;
}
