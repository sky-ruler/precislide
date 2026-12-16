#include "backends.h"

#ifdef PRECISLIDE_HAVE_ALSA
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdlib.h>

typedef struct {
    snd_mixer_t *handle;
    snd_mixer_elem_t *elem;
    long min_v;
    long max_v;
} AlsaCtx;

static int alsa_open_elem(AlsaCtx *ac) {
    if (snd_mixer_open(&ac->handle, 0) < 0) return -1;
    if (snd_mixer_attach(ac->handle, "default") < 0 ||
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

    const char *names[] = {"Master", "PCM", "Speaker", "Headphone"};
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

static int alsa_init(AudioBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    AlsaCtx *ac = calloc(1, sizeof(*ac));
    if (!ac) return -1;
    if (alsa_open_elem(ac) != 0) {
        free(ac);
        return -1;
    }
    self->ctx = ac;
    return 0;
}

static int alsa_fetch(AudioBackend *self, double *pct_out) {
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

static int alsa_apply(AudioBackend *self, int pct) {
    AlsaCtx *ac = (AlsaCtx *)self->ctx;
    if (!ac || !ac->handle || !ac->elem) return -1;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    if (pct > 0 && snd_mixer_selem_has_playback_switch(ac->elem)) {
        snd_mixer_selem_set_playback_switch_all(ac->elem, 1);
    }
    long raw = ac->min_v + llround(((double)pct / 100.0) * (double)(ac->max_v - ac->min_v));
    return snd_mixer_selem_set_playback_volume_all(ac->elem, raw) < 0 ? -1 : 0;
}

static void alsa_destroy(AudioBackend *self) {
    AlsaCtx *ac = (AlsaCtx *)self->ctx;
    if (!ac) return;
    if (ac->handle) snd_mixer_close(ac->handle);
    free(ac);
    self->ctx = NULL;
}

AudioBackend ps_audio_alsa = {
    .name = "alsa",
    .init = alsa_init,
    .fetch = alsa_fetch,
    .apply = alsa_apply,
    .destroy = alsa_destroy,
    .ctx = NULL
};
#endif
