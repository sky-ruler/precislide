#include "precislide/backends.h"

#ifdef PRECISLIDE_HAVE_ALSA
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    snd_mixer_t *handle;
    snd_mixer_elem_t *elem;
    long min_v;
    long max_v;
    int unmute_on;
} AlsaCtx;

static int try_open_card(AlsaCtx *ac, const char *card_name) {
    if (snd_mixer_open(&ac->handle, 0) < 0) return -1;
    if (snd_mixer_attach(ac->handle, card_name) < 0 ||
        snd_mixer_selem_register(ac->handle, NULL, NULL) < 0 ||
        snd_mixer_load(ac->handle) < 0) {
        snd_mixer_close(ac->handle);
        ac->handle = NULL;
        return -1;
    }

    snd_mixer_selem_id_t *sid = NULL;
    if (snd_mixer_selem_id_malloc(&sid) < 0 || !sid) {
        snd_mixer_close(ac->handle);
        ac->handle = NULL;
        return -1;
    }

    const char *names[] = {"Master", "Speaker", "Headphone", "PCM"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        snd_mixer_selem_id_set_index(sid, 0);
        snd_mixer_selem_id_set_name(sid, names[i]);
        snd_mixer_elem_t *elem = snd_mixer_find_selem(ac->handle, sid);
        if (elem && snd_mixer_selem_has_playback_volume(elem)) {
            ac->elem = elem;
            snd_mixer_selem_get_playback_volume_range(elem, &ac->min_v, &ac->max_v);
            if (ac->max_v > ac->min_v) {
                snd_mixer_selem_id_free(sid);
                return 0;
            }
        }
    }

    snd_mixer_selem_id_free(sid);
    snd_mixer_close(ac->handle);
    ac->handle = NULL;
    ac->elem = NULL;
    return -1;
}

static int alsa_init(PsAudioBackend *self, const PrecislideConfig *cfg) {
    AlsaCtx *ac = calloc(1, sizeof(*ac));
    if (!ac) return -1;
    ac->unmute_on = cfg ? cfg->unmute_on : 0;

    const char *pref = (cfg && cfg->alsa_card[0]) ? cfg->alsa_card : "auto";
    if (strcmp(pref, "auto") != 0) {
        if (try_open_card(ac, pref) == 0) {
            self->native_max = (int)(ac->max_v - ac->min_v);
            self->ctx = ac;
            return 0;
        }
        free(ac);
        return -1;
    }

    if (try_open_card(ac, "default") == 0) {
        self->native_max = (int)(ac->max_v - ac->min_v);
        self->ctx = ac;
        return 0;
    }

    int card = -1;
    while (snd_card_next(&card) >= 0 && card >= 0) {
        char cname[32];
        snprintf(cname, sizeof(cname), "hw:%d", card);
        if (try_open_card(ac, cname) == 0) {
            self->native_max = (int)(ac->max_v - ac->min_v);
            self->ctx = ac;
            return 0;
        }
    }

    free(ac);
    return -1;
}

static int alsa_fetch(PsAudioBackend *self, double *pct_out) {
    AlsaCtx *ac = (AlsaCtx *)self->ctx;
    if (!ac || !ac->handle || !ac->elem) return -1;
    snd_mixer_handle_events(ac->handle);
    long val = ac->min_v;
    if (snd_mixer_selem_get_playback_volume(ac->elem, SND_MIXER_SCHN_FRONT_LEFT, &val) < 0) {
        return -1;
    }
    *pct_out = 100.0 * (double)(val - ac->min_v) / (double)(ac->max_v - ac->min_v);
    if (*pct_out < 0.0) *pct_out = 0.0;
    if (*pct_out > 100.0) *pct_out = 100.0;
    return 0;
}

static int alsa_apply(PsAudioBackend *self, double raw_pct, int delta_sign) {
    AlsaCtx *ac = (AlsaCtx *)self->ctx;
    if (!ac || !ac->handle || !ac->elem) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    if (raw_pct > 0.0 && snd_mixer_selem_has_playback_switch(ac->elem)) {
        int sw = 1;
        snd_mixer_selem_get_playback_switch(ac->elem, SND_MIXER_SCHN_FRONT_LEFT, &sw);
        if (!sw && (ac->unmute_on == 1 || (ac->unmute_on == 0 && delta_sign > 0))) {
            snd_mixer_selem_set_playback_switch_all(ac->elem, 1);
        }
    }

    long raw = ac->min_v + llround((raw_pct / 100.0) * (double)(ac->max_v - ac->min_v));
    return snd_mixer_selem_set_playback_volume_all(ac->elem, raw) < 0 ? -1 : 0;
}

static void alsa_destroy(PsAudioBackend *self) {
    AlsaCtx *ac = (AlsaCtx *)self->ctx;
    if (!ac) return;
    if (ac->handle) snd_mixer_close(ac->handle);
    free(ac);
    self->ctx = NULL;
}

PsAudioBackend ps_audio_alsa = {
    .name = "alsa",
    .native_max = 100,
    .init = alsa_init,
    .fetch = alsa_fetch,
    .apply = alsa_apply,
    .destroy = alsa_destroy,
    .ctx = NULL
};
#endif
