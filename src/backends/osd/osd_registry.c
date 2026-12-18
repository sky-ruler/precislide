#include "precislide/backends.h"
#include "precislide/log.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_DBUS
extern PsOsdBackend ps_osd_kde;
extern PsOsdBackend ps_osd_gnome;
extern PsOsdBackend ps_osd_swayosd;
extern PsOsdBackend ps_osd_notify;
#endif
extern PsOsdBackend ps_osd_wob;

static int null_osd_init(PsOsdBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static void null_osd_vol(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    (void)pct;
    (void)icon;
    (void)label;
}
static void null_osd_bright(PsOsdBackend *self, int pct, const char *icon, const char *label) {
    (void)self;
    (void)pct;
    (void)icon;
    (void)label;
}
static void null_osd_destroy(PsOsdBackend *self) {
    (void)self;
}

static PsOsdBackend ps_osd_null = {
    .name = "none",
    .init = null_osd_init,
    .show_volume = null_osd_vol,
    .show_brightness = null_osd_bright,
    .destroy = null_osd_destroy,
    .ctx = NULL
};

PsOsdBackend *ps_osd_select(const PrecislideConfig *cfg) {
    PsOsdBackend *candidates[] = {
#ifdef PRECISLIDE_HAVE_DBUS
        &ps_osd_kde,
        &ps_osd_gnome,
        &ps_osd_swayosd,
#endif
        &ps_osd_wob,
#ifdef PRECISLIDE_HAVE_DBUS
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
        PsOsdBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("OSD backend selected: %s", b->name);
            return b;
        }
    }

    PS_WARN("No OSD backend active yet; will retry lazily");
    return &ps_osd_null;
}
