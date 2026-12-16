#include "precislide/backends.h"
#include "precislide/log.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

static int contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t hlen = strlen(hay);
    size_t nlen = strlen(needle);
    if (nlen > hlen) return 0;
    for (size_t i = 0; i <= hlen - nlen; i++) {
        size_t j = 0;
        while (j < nlen && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) {
            j++;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

int ps_audio_match_entry(const PsAudioEntry *e, const char *filter, int focus_pid, const char *focus_app) {
    if (!e || !e->is_stream) return 0;
    if (!filter || !*filter || strcasecmp(filter, "focused") == 0) {
        if (focus_pid > 0 && e->pid == focus_pid) return 1;
        if (focus_app && *focus_app) {
            if (contains_ci(e->app_name, focus_app) ||
                contains_ci(e->binary, focus_app) ||
                contains_ci(e->media, focus_app)) {
                return 1;
            }
        }
        return 0;
    }
    return contains_ci(e->app_name, filter) ||
           contains_ci(e->binary, filter) ||
           contains_ci(e->media, filter);
}

#ifdef PRECISLIDE_HAVE_PIPEWIRE
extern PsAudioBackend ps_audio_pipewire;
#endif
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
#ifdef PRECISLIDE_HAVE_PIPEWIRE
        &ps_audio_pipewire,
#endif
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
