#include "backends.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_PULSE
extern AudioBackend ps_audio_pulse;
#endif
#ifdef PRECISLIDE_HAVE_ALSA
extern AudioBackend ps_audio_alsa;
#endif

static int null_audio_init(AudioBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static int null_audio_fetch(AudioBackend *self, double *pct_out) {
    (void)self;
    *pct_out = 50.0;
    return -1;
}
static int null_audio_apply(AudioBackend *self, int pct) {
    (void)self;
    (void)pct;
    return -1;
}
static void null_audio_destroy(AudioBackend *self) {
    (void)self;
}

static AudioBackend ps_audio_null = {
    .name = "none",
    .init = null_audio_init,
    .fetch = null_audio_fetch,
    .apply = null_audio_apply,
    .destroy = null_audio_destroy,
    .ctx = NULL
};

AudioBackend *audio_select_backend(const PrecislideConfig *cfg) {
    AudioBackend *candidates[] = {
#ifdef PRECISLIDE_HAVE_PULSE
        &ps_audio_pulse,
#endif
#ifdef PRECISLIDE_HAVE_ALSA
        &ps_audio_alsa,
#endif
        &ps_audio_null
    };

    const char *pref = (cfg && cfg->audio_backend[0]) ? cfg->audio_backend : "auto";
    int auto_mode = (strcasecmp(pref, "auto") == 0);

    if (strcasecmp(pref, "none") == 0) {
        ps_audio_null.init(&ps_audio_null, cfg);
        return &ps_audio_null;
    }

    size_t count = sizeof(candidates) / sizeof(candidates[0]);
    for (size_t i = 0; i < count; i++) {
        AudioBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("Audio backend selected: %s", b->name);
            return b;
        }
    }

    PS_WARN("No working audio backend available; volume slider disabled");
    return &ps_audio_null;
}
