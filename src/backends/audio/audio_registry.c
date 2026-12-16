#include "precislide/backends.h"
#include "precislide/log.h"

#include <string.h>
#include <strings.h>

#ifdef PRECISLIDE_HAVE_PULSE
extern PsAudioBackend ps_audio_pulse;
#endif
#ifdef PRECISLIDE_HAVE_ALSA
extern PsAudioBackend ps_audio_alsa;
#endif

static int null_audio_init(PsAudioBackend *self, const PrecislideConfig *cfg) {
    (void)self;
    (void)cfg;
    return 0;
}
static int null_audio_fetch(PsAudioBackend *self, double *pct_out) {
    (void)self;
    *pct_out = 50.0;
    return -1;
}
static int null_audio_apply(PsAudioBackend *self, double raw_pct, int delta_sign) {
    (void)self;
    (void)raw_pct;
    (void)delta_sign;
    return -1;
}
static void null_audio_destroy(PsAudioBackend *self) {
    (void)self;
}

static PsAudioBackend ps_audio_null = {
    .name = "none",
    .native_max = 100,
    .init = null_audio_init,
    .fetch = null_audio_fetch,
    .apply = null_audio_apply,
    .destroy = null_audio_destroy,
    .ctx = NULL
};

PsAudioBackend *ps_audio_select(const PrecislideConfig *cfg) {
    PsAudioBackend *candidates[] = {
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
        PsAudioBackend *b = candidates[i];
        if (!auto_mode && strcasecmp(b->name, pref) != 0) continue;
        if (strcmp(b->name, "none") == 0 && auto_mode) continue;
        if (b->init(b, cfg) == 0) {
            PS_INFO("Audio backend selected: %s (native_max=%d)", b->name, b->native_max);
            return b;
        }
    }

    PS_WARN("No working audio backend available yet; will retry lazily");
    return &ps_audio_null;
}
