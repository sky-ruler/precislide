#include "backends.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_DBUS
extern OsdBackend ps_osd_kde;
extern OsdBackend ps_osd_gnome;
extern OsdBackend ps_osd_notify;
#endif

static int null_osd_init(OsdBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static void null_osd_vol(OsdBackend *self, int pct) {
    (void)self;
    (void)pct;
}
static void null_osd_bright(OsdBackend *self, int pct) {
    (void)self;
    (void)pct;
}
static void null_osd_destroy(OsdBackend *self) {
    (void)self;
}

static OsdBackend ps_osd_null = {
    .name = "none",
    .init = null_osd_init,
    .show_volume = null_osd_vol,
    .show_brightness = null_osd_bright,
    .destroy = null_osd_destroy,
    .ctx = NULL
};

OsdBackend *osd_select_backend(const PrecislideConfig *cfg) {
    OsdBackend *candidates[] = {
#ifdef PRECISLIDE_HAVE_DBUS
        &ps_osd_kde,
        &ps_osd_gnome,
        &ps_osd_notify,
#endif
        &ps_osd_null
    };

    const char *pref = (cfg && cfg->osd_backend[0]) ? cfg->osd_backend : "auto";
    int auto_mode = (strcasecmp(pref, "auto") == 0);

    if (strcasecmp(pref, "none") == 0) {
        ps_osd_null.init(&ps_osd_null, cfg);
        return &ps_osd_null;
    }

    size_t count = sizeof(candidates) / sizeof(candidates[0]);
    for (size_t i = 0; i < count; i++) {
        OsdBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("OSD backend selected: %s", b->name);
            return b;
        }
    }

    PS_WARN("No OSD backend active; visual popups disabled");
    return &ps_osd_null;
}
