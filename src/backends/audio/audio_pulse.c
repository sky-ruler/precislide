#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_PULSE
#include <math.h>
#include <pulse/pulseaudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    pa_threaded_mainloop *ml;
    pa_context *ctx;
    int ready;
    int channels;
    double cur_pct;
    int muted;
    int src_channels;
    double src_pct;
    int src_muted;
    int fetch_done;
    int max_volume_pct;
    int unmute_on;
    PsAudioEntry streams[PS_AUDIO_MAX_ENTRIES];
    int stream_count;
} PulseCtx;

static void pa_ctx_state_cb(pa_context *c, void *userdata) {
    PulseCtx *pc = (PulseCtx *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        pc->ready = 1;
        pa_threaded_mainloop_signal(pc->ml, 0);
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        pc->ready = 0;
        pa_threaded_mainloop_signal(pc->ml, 0);
    }
}

static int pulse_ensure(PulseCtx *pc) {
    if (pc->ctx && pc->ready) return 0;
    if (!pc->ml) {
        pc->ml = pa_threaded_mainloop_new();
        if (!pc->ml) return -1;
        pa_threaded_mainloop_start(pc->ml);
    }

    pa_threaded_mainloop_lock(pc->ml);
    if (pc->ctx) {
        pa_context_disconnect(pc->ctx);
        pa_context_unref(pc->ctx);
        pc->ctx = NULL;
        pc->ready = 0;
    }

    pc->ctx = pa_context_new(pa_threaded_mainloop_get_api(pc->ml), "precislide");
    if (!pc->ctx) {
        pa_threaded_mainloop_unlock(pc->ml);
        return -1;
    }
    pa_context_set_state_callback(pc->ctx, pa_ctx_state_cb, pc);
    if (pa_context_connect(pc->ctx, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0) {
        pa_threaded_mainloop_unlock(pc->ml);
        return -1;
    }

    while (!pc->ready) {
        pa_context_state_t st = pa_context_get_state(pc->ctx);
        if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) break;
        pa_threaded_mainloop_wait(pc->ml);
    }
    int ok = pc->ready ? 0 : -1;
    pa_threaded_mainloop_unlock(pc->ml);
    return ok;
}

static void pa_sink_info_cb(pa_context *c, const pa_sink_info *i, int eol, void *userdata) {
    (void)c;
    PulseCtx *pc = (PulseCtx *)userdata;
    if (eol || !i) {
        pc->fetch_done = 1;
        pa_threaded_mainloop_signal(pc->ml, 0);
        return;
    }
    pc->channels = i->volume.channels > 0 ? i->volume.channels : 2;
    pa_volume_t avg = pa_cvolume_avg(&i->volume);
    pc->cur_pct = 100.0 * (double)avg / (double)PA_VOLUME_NORM;
    if (pc->cur_pct > (double)pc->max_volume_pct) pc->cur_pct = (double)pc->max_volume_pct;
    pc->muted = i->mute ? 1 : 0;
    pc->fetch_done = 1;
    pa_threaded_mainloop_signal(pc->ml, 0);
}

static int pulse_init(PsAudioBackend *self, const PrecislideConfig *cfg) {
    PulseCtx *pc = calloc(1, sizeof(*pc));
    if (!pc) return -1;
    pc->max_volume_pct = cfg ? cfg->max_volume_pct : 100;
    pc->unmute_on = cfg ? cfg->unmute_on : 0;
    pc->channels = 2;
    if (pulse_ensure(pc) != 0) {
        if (pc->ctx) pa_context_unref(pc->ctx);
        if (pc->ml) {
            pa_threaded_mainloop_stop(pc->ml);
            pa_threaded_mainloop_free(pc->ml);
        }
        free(pc);
        return -1;
    }
    self->native_max = (int)PA_VOLUME_NORM;
    self->ctx = pc;
    return 0;
}

static int pulse_fetch(PsAudioBackend *self, double *pct_out) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc || pulse_ensure(pc) != 0) return -1;
    pa_threaded_mainloop_lock(pc->ml);
    pc->fetch_done = 0;
    pa_operation *op = pa_context_get_sink_info_by_name(pc->ctx, "@DEFAULT_SINK@", pa_sink_info_cb, pc);
    if (op) {
        while (!pc->fetch_done && pc->ready) pa_threaded_mainloop_wait(pc->ml);
        pa_operation_unref(op);
    }
    *pct_out = pc->cur_pct;
    pa_threaded_mainloop_unlock(pc->ml);
    return 0;
}

static void pa_source_info_cb(pa_context *c, const pa_source_info *i, int eol, void *userdata) {
    (void)c;
    PulseCtx *pc = (PulseCtx *)userdata;
    if (eol || !i) {
        pc->fetch_done = 1;
        pa_threaded_mainloop_signal(pc->ml, 0);
        return;
    }
    pc->src_channels = i->volume.channels > 0 ? i->volume.channels : 1;
    pa_volume_t avg = pa_cvolume_avg(&i->volume);
    pc->src_pct = 100.0 * (double)avg / (double)PA_VOLUME_NORM;
    if (pc->src_pct > 100.0) pc->src_pct = 100.0;
    pc->src_muted = i->mute ? 1 : 0;
    pc->fetch_done = 1;
    pa_threaded_mainloop_signal(pc->ml, 0);
}

static void pa_sink_input_cb(pa_context *c, const pa_sink_input_info *i, int eol, void *userdata) {
    (void)c;
    PulseCtx *pc = (PulseCtx *)userdata;
    if (eol || !i) {
        pc->fetch_done = 1;
        pa_threaded_mainloop_signal(pc->ml, 0);
        return;
    }
    if (pc->stream_count < PS_AUDIO_MAX_ENTRIES) {
        PsAudioEntry *e = &pc->streams[pc->stream_count++];
        memset(e, 0, sizeof(*e));
        e->id = i->index;
        e->is_stream = 1;
        pa_volume_t avg = pa_cvolume_avg(&i->volume);
        e->pct = 100.0 * (double)avg / (double)PA_VOLUME_NORM;
        if (e->pct > (double)pc->max_volume_pct) e->pct = (double)pc->max_volume_pct;
        e->muted = i->mute ? 1 : 0;
        const char *aname = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_APPLICATION_NAME) : NULL;
        const char *bin = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_APPLICATION_PROCESS_BINARY) : NULL;
        const char *pid_s = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_APPLICATION_PROCESS_ID) : NULL;
        const char *media = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_MEDIA_NAME) : NULL;
        if (aname) snprintf(e->app_name, sizeof(e->app_name), "%s", aname);
        if (bin) snprintf(e->binary, sizeof(e->binary), "%s", bin);
        if (media) snprintf(e->media, sizeof(e->media), "%s", media);
        if (pid_s) e->pid = atoi(pid_s);
    }
}

static int pulse_fetch_mic(PsAudioBackend *self, double *pct_out) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc || pulse_ensure(pc) != 0) return -1;
    pa_threaded_mainloop_lock(pc->ml);
    pc->fetch_done = 0;
    pa_operation *op = pa_context_get_source_info_by_name(pc->ctx, "@DEFAULT_SOURCE@", pa_source_info_cb, pc);
    if (op) {
        while (!pc->fetch_done && pc->ready) pa_threaded_mainloop_wait(pc->ml);
        pa_operation_unref(op);
    }
    if (pct_out) *pct_out = pc->src_pct;
    pa_threaded_mainloop_unlock(pc->ml);
    return 0;
}

static int pulse_apply_mic(PsAudioBackend *self, double raw_pct, int delta_sign) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc || pulse_ensure(pc) != 0) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;
    pa_threaded_mainloop_lock(pc->ml);
    int should_unmute = pc->src_muted && raw_pct > 0.0 &&
                        (pc->unmute_on == 1 || (pc->unmute_on == 0 && delta_sign > 0));
    if (should_unmute) {
        pa_operation *mop = pa_context_set_source_mute_by_name(pc->ctx, "@DEFAULT_SOURCE@", 0, NULL, NULL);
        if (mop) pa_operation_unref(mop);
        pc->src_muted = 0;
    }
    pa_cvolume cv;
    pa_volume_t vol = (pa_volume_t)llround((raw_pct / 100.0) * (double)PA_VOLUME_NORM);
    pa_cvolume_set(&cv, (unsigned)(pc->src_channels > 0 ? pc->src_channels : 1), vol);
    pa_operation *op = pa_context_set_source_volume_by_name(pc->ctx, "@DEFAULT_SOURCE@", &cv, NULL, NULL);
    if (op) pa_operation_unref(op);
    pc->src_pct = raw_pct;
    pa_threaded_mainloop_unlock(pc->ml);
    return 0;
}

static int pulse_refresh_streams(PulseCtx *pc) {
    if (!pc || pulse_ensure(pc) != 0) return -1;
    pa_threaded_mainloop_lock(pc->ml);
    pc->stream_count = 0;
    pc->fetch_done = 0;
    pa_operation *op = pa_context_get_sink_input_info_list(pc->ctx, pa_sink_input_cb, pc);
    if (op) {
        while (!pc->fetch_done && pc->ready) pa_threaded_mainloop_wait(pc->ml);
        pa_operation_unref(op);
    }
    pa_threaded_mainloop_unlock(pc->ml);
    return 0;
}

static int pulse_fetch_app(PsAudioBackend *self, const char *filter, int focus_pid,
                           const char *focus_app, double *pct_out) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (pulse_refresh_streams(pc) != 0) return -1;
    for (int i = 0; i < pc->stream_count; i++) {
        if (ps_audio_match_entry(&pc->streams[i], filter, focus_pid, focus_app)) {
            if (pct_out) *pct_out = pc->streams[i].pct;
            return 0;
        }
    }
    return -1;
}

static int pulse_apply_app(PsAudioBackend *self, const char *filter, int focus_pid,
                           const char *focus_app, double raw_pct, int delta_sign) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc || pulse_ensure(pc) != 0) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > (double)pc->max_volume_pct) raw_pct = (double)pc->max_volume_pct;

    pa_threaded_mainloop_lock(pc->ml);
    int matched = 0;
    for (int i = 0; i < pc->stream_count; i++) {
        PsAudioEntry *e = &pc->streams[i];
        if (!ps_audio_match_entry(e, filter, focus_pid, focus_app)) continue;
        if (e->muted && raw_pct > 0.0 &&
            (pc->unmute_on == 1 || (pc->unmute_on == 0 && delta_sign > 0))) {
            pa_operation *mop = pa_context_set_sink_input_mute(pc->ctx, e->id, 0, NULL, NULL);
            if (mop) pa_operation_unref(mop);
            e->muted = 0;
        }
        pa_cvolume cv;
        pa_volume_t vol = (pa_volume_t)llround((raw_pct / 100.0) * (double)PA_VOLUME_NORM);
        pa_cvolume_set(&cv, 2, vol);
        pa_operation *op = pa_context_set_sink_input_volume(pc->ctx, e->id, &cv, NULL, NULL);
        if (op) pa_operation_unref(op);
        e->pct = raw_pct;
        matched++;
    }
    pa_threaded_mainloop_unlock(pc->ml);
    return matched > 0 ? 0 : -1;
}

static int pulse_list_entries(PsAudioBackend *self, PsAudioEntry *out, int cap) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (pulse_refresh_streams(pc) != 0 || !out || cap <= 0) return 0;
    int n = pc->stream_count < cap ? pc->stream_count : cap;
    memcpy(out, pc->streams, (size_t)n * sizeof(PsAudioEntry));
    return n;
}

static int pulse_apply(PsAudioBackend *self, double raw_pct, int delta_sign) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc || pulse_ensure(pc) != 0) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > (double)pc->max_volume_pct) raw_pct = (double)pc->max_volume_pct;

    pa_threaded_mainloop_lock(pc->ml);
    int should_unmute = pc->muted && raw_pct > 0.0 &&
                        (pc->unmute_on == 1 || (pc->unmute_on == 0 && delta_sign > 0));
    if (should_unmute) {
        pa_operation *mop = pa_context_set_sink_mute_by_name(pc->ctx, "@DEFAULT_SINK@", 0, NULL, NULL);
        if (mop) pa_operation_unref(mop);
        pc->muted = 0;
    }

    pa_cvolume cv;
    pa_volume_t vol = (pa_volume_t)llround((raw_pct / 100.0) * (double)PA_VOLUME_NORM);
    pa_cvolume_set(&cv, (unsigned)(pc->channels > 0 ? pc->channels : 2), vol);
    pa_operation *op = pa_context_set_sink_volume_by_name(pc->ctx, "@DEFAULT_SINK@", &cv, NULL, NULL);
    if (op) pa_operation_unref(op);
    pa_threaded_mainloop_unlock(pc->ml);
    return 0;
}

static void pulse_destroy(PsAudioBackend *self) {
    PulseCtx *pc = (PulseCtx *)self->ctx;
    if (!pc) return;
    if (pc->ml) pa_threaded_mainloop_lock(pc->ml);
    if (pc->ctx) {
        pa_context_disconnect(pc->ctx);
        pa_context_unref(pc->ctx);
    }
    if (pc->ml) {
        pa_threaded_mainloop_unlock(pc->ml);
        pa_threaded_mainloop_stop(pc->ml);
        pa_threaded_mainloop_free(pc->ml);
    }
    free(pc);
    self->ctx = NULL;
}

PsAudioBackend ps_audio_pulse = {
    .name = "pulse",
    .native_max = 65536,
    .init = pulse_init,
    .fetch = pulse_fetch,
    .apply = pulse_apply,
    .fetch_mic = pulse_fetch_mic,
    .apply_mic = pulse_apply_mic,
    .fetch_app = pulse_fetch_app,
    .apply_app = pulse_apply_app,
    .list_entries = pulse_list_entries,
    .destroy = pulse_destroy,
    .ctx = NULL
};
#endif
