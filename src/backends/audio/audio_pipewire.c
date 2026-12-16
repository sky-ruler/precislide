#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_PIPEWIRE
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include <pipewire/pipewire.h>
#include <pipewire/extensions/metadata.h>
#include <spa/param/props.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PW_MAX_TRACKED_NODES 64

typedef enum {
    NODE_KIND_NONE = 0,
    NODE_KIND_SINK,
    NODE_KIND_SOURCE,
    NODE_KIND_STREAM
} PwNodeKind;

typedef struct {
    uint32_t id;
    PwNodeKind kind;
    struct pw_node *proxy;
    struct spa_hook listener;
    int pid;
    uint32_t channels;
    double pct;
    int muted;
    int has_props;
    char node_name[96];
    char app_name[64];
    char binary[64];
    char media[64];
} PwTrackedNode;

typedef struct PwCtx {
    struct pw_thread_loop *loop;
    struct pw_context *context;
    struct pw_core *core;
    struct spa_hook core_listener;
    struct pw_registry *registry;
    struct spa_hook reg_listener;
    struct pw_metadata *metadata;
    struct spa_hook meta_listener;
    uint32_t metadata_id;

    pthread_mutex_t cache_mu;
    PwTrackedNode nodes[PW_MAX_TRACKED_NODES];
    int node_count;
    char default_sink_name[96];
    char default_source_name[96];

    int sync_seq;
    int sync_done;
    int connected;
    int failed;
    int max_volume_pct;
    int unmute_on;
} PwCtx;

typedef struct {
    PwCtx *pw;
    uint32_t id;
} PwNodeCbData;

static PwTrackedNode *find_node(PwCtx *pw, uint32_t id) {
    for (int i = 0; i < pw->node_count; i++) {
        if (pw->nodes[i].id == id) return &pw->nodes[i];
    }
    return NULL;
}

static void remove_node_by_idx(PwCtx *pw, int idx) {
    if (idx < 0 || idx >= pw->node_count) return;
    PwTrackedNode *n = &pw->nodes[idx];
    if (n->proxy) {
        spa_hook_remove(&n->listener);
        pw_proxy_destroy((struct pw_proxy *)n->proxy);
        n->proxy = NULL;
    }
    for (int j = idx; j < pw->node_count - 1; j++) {
        pw->nodes[j] = pw->nodes[j + 1];
    }
    pw->node_count--;
}

static void extract_json_name(const char *json, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!json) return;
    const char *p = strstr(json, "\"name\"");
    if (!p) {
        snprintf(out, cap, "%s", json);
        return;
    }
    p = strchr(p + 6, ':');
    if (!p) return;
    while (*p && (*p == ':' || *p == ' ' || *p == '"')) p++;
    size_t i = 0;
    while (p[i] && p[i] != '"' && i + 1 < cap) {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

static void on_node_param(void *data, int seq, uint32_t id, uint32_t index,
                          uint32_t next, const struct spa_pod *param) {
    (void)seq;
    (void)index;
    (void)next;
    PwTrackedNode *n = (PwTrackedNode *)data;
    if (!n || !param || id != SPA_PARAM_Props) return;
    if (!spa_pod_is_object(param)) return;

    const struct spa_pod_prop *prop = NULL;
    float vols[16] = {0};
    uint32_t n_vols = 0;
    bool muted = false;
    int got_vol = 0, got_mute = 0;

    SPA_POD_OBJECT_FOREACH((const struct spa_pod_object *)param, prop) {
        if (prop->key == SPA_PROP_channelVolumes) {
            uint32_t cnt = spa_pod_copy_array(&prop->value, SPA_TYPE_Float, vols, 16);
            if (cnt > 0) {
                n_vols = cnt > 16 ? 16 : cnt;
                got_vol = 1;
            }
        } else if (prop->key == SPA_PROP_mute) {
            if (spa_pod_get_bool(&prop->value, &muted) == 0) {
                got_mute = 1;
            }
        }
    }

    if (got_vol && n_vols > 0) {
        double sum = 0.0;
        for (uint32_t i = 0; i < n_vols; i++) sum += (double)vols[i];
        double avg_lin = sum / (double)n_vols;
        if (avg_lin < 0.0) avg_lin = 0.0;
        double pct = 100.0 * cbrt(avg_lin);
        if (pct > 150.0) pct = 150.0;
        n->channels = n_vols;
        n->pct = pct;
        n->has_props = 1;
    }
    if (got_mute) {
        n->muted = muted ? 1 : 0;
        n->has_props = 1;
    }
}

static const struct pw_node_events node_events = {
    PW_VERSION_NODE_EVENTS,
    .param = on_node_param,
};

static int on_metadata_property(void *data, uint32_t subject, const char *key,
                                const char *type, const char *value) {
    (void)subject;
    (void)type;
    PwCtx *pw = (PwCtx *)data;
    if (!key || !value) return 0;
    pthread_mutex_lock(&pw->cache_mu);
    if (strcmp(key, "default.audio.sink") == 0) {
        extract_json_name(value, pw->default_sink_name, sizeof(pw->default_sink_name));
    } else if (strcmp(key, "default.audio.source") == 0) {
        extract_json_name(value, pw->default_source_name, sizeof(pw->default_source_name));
    }
    pthread_mutex_unlock(&pw->cache_mu);
    return 0;
}

static const struct pw_metadata_events metadata_events = {
    PW_VERSION_METADATA_EVENTS,
    .property = on_metadata_property,
};

static void on_registry_global(void *data, uint32_t id, uint32_t permissions,
                               const char *type, uint32_t version,
                               const struct spa_dict *props) {
    (void)permissions;
    (void)version;
    PwCtx *pw = (PwCtx *)data;
    if (!type || !props) return;

    if (strcmp(type, PW_TYPE_INTERFACE_Metadata) == 0) {
        const char *mname = spa_dict_lookup(props, PW_KEY_METADATA_NAME);
        if (mname && strcmp(mname, "default") == 0 && !pw->metadata) {
            pw->metadata = pw_registry_bind(pw->registry, id, type, PW_VERSION_METADATA, 0);
            if (pw->metadata) {
                pw->metadata_id = id;
                pw_metadata_add_listener(pw->metadata, &pw->meta_listener, &metadata_events, pw);
            }
        }
        return;
    }

    if (strcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;

    const char *mclass = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
    if (!mclass) return;

    PwNodeKind kind = NODE_KIND_NONE;
    if (strcmp(mclass, "Audio/Sink") == 0) kind = NODE_KIND_SINK;
    else if (strcmp(mclass, "Audio/Source") == 0) kind = NODE_KIND_SOURCE;
    else if (strcmp(mclass, "Stream/Output/Audio") == 0) kind = NODE_KIND_STREAM;
    if (kind == NODE_KIND_NONE) return;

    pthread_mutex_lock(&pw->cache_mu);
    if (find_node(pw, id) || pw->node_count >= PW_MAX_TRACKED_NODES) {
        pthread_mutex_unlock(&pw->cache_mu);
        return;
    }

    PwTrackedNode *n = &pw->nodes[pw->node_count];
    memset(n, 0, sizeof(*n));
    n->id = id;
    n->kind = kind;
    n->channels = 2;

    const char *nname = spa_dict_lookup(props, PW_KEY_NODE_NAME);
    const char *aname = spa_dict_lookup(props, PW_KEY_APP_NAME);
    const char *bin = spa_dict_lookup(props, PW_KEY_APP_PROCESS_BINARY);
    const char *media = spa_dict_lookup(props, PW_KEY_MEDIA_NAME);
    const char *pid_s = spa_dict_lookup(props, PW_KEY_APP_PROCESS_ID);

    if (nname) snprintf(n->node_name, sizeof(n->node_name), "%s", nname);
    if (aname) snprintf(n->app_name, sizeof(n->app_name), "%s", aname);
    else if (nname) snprintf(n->app_name, sizeof(n->app_name), "%s", nname);
    if (bin) snprintf(n->binary, sizeof(n->binary), "%s", bin);
    if (media) snprintf(n->media, sizeof(n->media), "%s", media);
    if (pid_s) n->pid = atoi(pid_s);

    n->proxy = pw_registry_bind(pw->registry, id, type, PW_VERSION_NODE, 0);
    if (n->proxy) {
        pw->node_count++;
        pw_node_add_listener(n->proxy, &n->listener, &node_events, n);
        uint32_t p_id = SPA_PARAM_Props;
        pw_node_subscribe_params(n->proxy, &p_id, 1);
    }
    pthread_mutex_unlock(&pw->cache_mu);
}

static void on_registry_global_remove(void *data, uint32_t id) {
    PwCtx *pw = (PwCtx *)data;
    pthread_mutex_lock(&pw->cache_mu);
    for (int i = 0; i < pw->node_count; i++) {
        if (pw->nodes[i].id == id) {
            remove_node_by_idx(pw, i);
            break;
        }
    }
    if (pw->metadata && pw->metadata_id == id) {
        spa_hook_remove(&pw->meta_listener);
        pw_proxy_destroy((struct pw_proxy *)pw->metadata);
        pw->metadata = NULL;
    }
    pthread_mutex_unlock(&pw->cache_mu);
}

static const struct pw_registry_events registry_events = {
    PW_VERSION_REGISTRY_EVENTS,
    .global = on_registry_global,
    .global_remove = on_registry_global_remove,
};

static void on_core_done(void *data, uint32_t id, int seq) {
    PwCtx *pw = (PwCtx *)data;
    if (id == PW_ID_CORE && seq == pw->sync_seq) {
        pw->sync_done = 1;
        pw_thread_loop_signal(pw->loop, false);
    }
}

static void on_core_error(void *data, uint32_t id, int seq, int res, const char *message) {
    (void)seq;
    (void)res;
    (void)message;
    PwCtx *pw = (PwCtx *)data;
    if (id == PW_ID_CORE) {
        pw->failed = 1;
        pw_thread_loop_signal(pw->loop, false);
    }
}

static const struct pw_core_events core_events = {
    PW_VERSION_CORE_EVENTS,
    .done = on_core_done,
    .error = on_core_error,
};

static int set_node_volume(PwCtx *pw, PwTrackedNode *n, double raw_pct, int delta_sign) {
    if (!pw || !n || !n->proxy) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > (double)pw->max_volume_pct) raw_pct = (double)pw->max_volume_pct;

    double lin = pow(raw_pct / 100.0, 3.0);
    float vols[16];
    uint32_t ch = (n->channels > 0 && n->channels <= 16) ? n->channels : 2;
    for (uint32_t i = 0; i < ch; i++) vols[i] = (float)lin;

    uint8_t buf[512];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    struct spa_pod_frame f;
    spa_pod_builder_push_object(&b, &f, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
    spa_pod_builder_prop(&b, SPA_PROP_channelVolumes, 0);
    spa_pod_builder_array(&b, sizeof(float), SPA_TYPE_Float, ch, vols);

    int should_unmute = n->muted && raw_pct > 0.0 &&
                        (pw->unmute_on == 1 || (pw->unmute_on == 0 && delta_sign > 0));
    if (should_unmute) {
        spa_pod_builder_prop(&b, SPA_PROP_mute, 0);
        spa_pod_builder_bool(&b, false);
        n->muted = 0;
    }

    const struct spa_pod *pod = (const struct spa_pod *)spa_pod_builder_pop(&b, &f);
    if (!pod) return -1;
    pw_node_set_param(n->proxy, SPA_PARAM_Props, 0, pod);
    n->pct = raw_pct;
    return 0;
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

static PwTrackedNode *pick_default_node_locked(PwCtx *pw, PwNodeKind kind) {
    const char *def_name = (kind == NODE_KIND_SINK) ? pw->default_sink_name : pw->default_source_name;
    if (def_name[0]) {
        for (int i = 0; i < pw->node_count; i++) {
            if (pw->nodes[i].kind == kind && strcmp(pw->nodes[i].node_name, def_name) == 0) {
                return &pw->nodes[i];
            }
        }
    }
    for (int i = 0; i < pw->node_count; i++) {
        if (pw->nodes[i].kind == kind && pw->nodes[i].has_props) return &pw->nodes[i];
    }
    for (int i = 0; i < pw->node_count; i++) {
        if (pw->nodes[i].kind == kind) return &pw->nodes[i];
    }
    return NULL;
}

static int node_matches_app(const PwTrackedNode *n, const char *filter, int focus_pid, const char *focus_app) {
    PsAudioEntry e = {
        .id = n->id,
        .pid = n->pid,
        .pct = n->pct,
        .muted = n->muted,
        .is_stream = (n->kind == NODE_KIND_STREAM)
    };
    snprintf(e.app_name, sizeof(e.app_name), "%s", n->app_name);
    snprintf(e.binary, sizeof(e.binary), "%s", n->binary);
    snprintf(e.media, sizeof(e.media), "%s", n->media);
    return ps_audio_match_entry(&e, filter, focus_pid, focus_app);
}

static void pw_audio_destroy(PsAudioBackend *self) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw) return;

    if (pw->loop) {
        pw_thread_loop_lock(pw->loop);
        pthread_mutex_lock(&pw->cache_mu);
        while (pw->node_count > 0) remove_node_by_idx(pw, pw->node_count - 1);
        if (pw->metadata) {
            spa_hook_remove(&pw->meta_listener);
            pw_proxy_destroy((struct pw_proxy *)pw->metadata);
            pw->metadata = NULL;
        }
        pthread_mutex_unlock(&pw->cache_mu);

        if (pw->registry) {
            spa_hook_remove(&pw->reg_listener);
            pw_proxy_destroy((struct pw_proxy *)pw->registry);
        }
        if (pw->core) {
            spa_hook_remove(&pw->core_listener);
            pw_core_disconnect(pw->core);
        }
        if (pw->context) pw_context_destroy(pw->context);
        pw_thread_loop_unlock(pw->loop);
        pw_thread_loop_stop(pw->loop);
        pw_thread_loop_destroy(pw->loop);
    }

    pthread_mutex_destroy(&pw->cache_mu);
    free(pw);
    self->ctx = NULL;
}

static int pw_audio_init(PsAudioBackend *self, const PrecislideConfig *cfg) {
    pw_init(NULL, NULL);

    PwCtx *pw = calloc(1, sizeof(*pw));
    if (!pw) return -1;
    pthread_mutex_init(&pw->cache_mu, NULL);
    pw->max_volume_pct = cfg ? cfg->max_volume_pct : 100;
    pw->unmute_on = cfg ? cfg->unmute_on : 0;

    pw->loop = pw_thread_loop_new("precislide-pw", NULL);
    if (!pw->loop) {
        pthread_mutex_destroy(&pw->cache_mu);
        free(pw);
        return -1;
    }

    pw_thread_loop_lock(pw->loop);
    if (pw_thread_loop_start(pw->loop) < 0) {
        pw_thread_loop_unlock(pw->loop);
        pw_thread_loop_destroy(pw->loop);
        pthread_mutex_destroy(&pw->cache_mu);
        free(pw);
        return -1;
    }

    pw->context = pw_context_new(pw_thread_loop_get_loop(pw->loop), NULL, 0);
    if (!pw->context) goto fail_locked;

    pw->core = pw_context_connect(pw->context, NULL, 0);
    if (!pw->core) goto fail_locked;

    pw_core_add_listener(pw->core, &pw->core_listener, &core_events, pw);
    pw->registry = pw_core_get_registry(pw->core, PW_VERSION_REGISTRY, 0);
    if (!pw->registry) goto fail_locked;
    pw_registry_add_listener(pw->registry, &pw->reg_listener, &registry_events, pw);

    /* Initial roundtrip sync (bounded ~400ms wait) to populate default sink & live stream cache */
    pw->sync_done = 0;
    pw->sync_seq = pw_core_sync(pw->core, PW_ID_CORE, 0);
    struct timespec abstime;
    pw_thread_loop_get_time(pw->loop, &abstime, 400 * 1000000LL);
    while (!pw->sync_done && !pw->failed) {
        if (pw_thread_loop_timed_wait_full(pw->loop, &abstime) != 0) break;
    }
    /* Second brief sync for bound node Props params */
    if (pw->sync_done && !pw->failed) {
        pw->sync_done = 0;
        pw->sync_seq = pw_core_sync(pw->core, PW_ID_CORE, 0);
        pw_thread_loop_get_time(pw->loop, &abstime, 250 * 1000000LL);
        while (!pw->sync_done && !pw->failed) {
            if (pw_thread_loop_timed_wait_full(pw->loop, &abstime) != 0) break;
        }
    }

    pthread_mutex_lock(&pw->cache_mu);
    int has_sink = (pick_default_node_locked(pw, NODE_KIND_SINK) != NULL);
    pthread_mutex_unlock(&pw->cache_mu);
    if (pw->failed || !has_sink) goto fail_locked;

    pw->connected = 1;
    pw_thread_loop_unlock(pw->loop);

    self->native_max = 65536;
    self->ctx = pw;
    return 0;

fail_locked:
    pw_thread_loop_unlock(pw->loop);
    self->ctx = pw;
    pw_audio_destroy(self);
    return -1;
}

static int pw_audio_fetch(PsAudioBackend *self, double *pct_out) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pthread_mutex_lock(&pw->cache_mu);
    PwTrackedNode *sink = pick_default_node_locked(pw, NODE_KIND_SINK);
    if (sink && pct_out) {
        *pct_out = sink->pct;
        pthread_mutex_unlock(&pw->cache_mu);
        return 0;
    }
    pthread_mutex_unlock(&pw->cache_mu);
    return -1;
}

static int pw_audio_apply(PsAudioBackend *self, double raw_pct, int delta_sign) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pw_thread_loop_lock(pw->loop);
    pthread_mutex_lock(&pw->cache_mu);
    PwTrackedNode *sink = pick_default_node_locked(pw, NODE_KIND_SINK);
    int rc = sink ? set_node_volume(pw, sink, raw_pct, delta_sign) : -1;
    pthread_mutex_unlock(&pw->cache_mu);
    pw_thread_loop_unlock(pw->loop);
    return rc;
}

static int pw_audio_fetch_mic(PsAudioBackend *self, double *pct_out) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pthread_mutex_lock(&pw->cache_mu);
    PwTrackedNode *src = pick_default_node_locked(pw, NODE_KIND_SOURCE);
    if (src && pct_out) {
        *pct_out = src->pct;
        pthread_mutex_unlock(&pw->cache_mu);
        return 0;
    }
    pthread_mutex_unlock(&pw->cache_mu);
    return -1;
}

static int pw_audio_apply_mic(PsAudioBackend *self, double raw_pct, int delta_sign) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pw_thread_loop_lock(pw->loop);
    pthread_mutex_lock(&pw->cache_mu);
    PwTrackedNode *src = pick_default_node_locked(pw, NODE_KIND_SOURCE);
    int rc = src ? set_node_volume(pw, src, raw_pct, delta_sign) : -1;
    pthread_mutex_unlock(&pw->cache_mu);
    pw_thread_loop_unlock(pw->loop);
    return rc;
}

static int pw_audio_fetch_app(PsAudioBackend *self, const char *filter, int focus_pid,
                              const char *focus_app, double *pct_out) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pthread_mutex_lock(&pw->cache_mu);
    for (int i = 0; i < pw->node_count; i++) {
        if (node_matches_app(&pw->nodes[i], filter, focus_pid, focus_app)) {
            if (pct_out) *pct_out = pw->nodes[i].pct;
            pthread_mutex_unlock(&pw->cache_mu);
            return 0;
        }
    }
    pthread_mutex_unlock(&pw->cache_mu);
    return -1;
}

static int pw_audio_apply_app(PsAudioBackend *self, const char *filter, int focus_pid,
                              const char *focus_app, double raw_pct, int delta_sign) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected) return -1;
    pw_thread_loop_lock(pw->loop);
    pthread_mutex_lock(&pw->cache_mu);
    int matched = 0;
    for (int i = 0; i < pw->node_count; i++) {
        if (node_matches_app(&pw->nodes[i], filter, focus_pid, focus_app)) {
            if (set_node_volume(pw, &pw->nodes[i], raw_pct, delta_sign) == 0) matched++;
        }
    }
    pthread_mutex_unlock(&pw->cache_mu);
    pw_thread_loop_unlock(pw->loop);
    return matched > 0 ? 0 : -1;
}

static int pw_audio_list_entries(PsAudioBackend *self, PsAudioEntry *out, int cap) {
    PwCtx *pw = (PwCtx *)self->ctx;
    if (!pw || !pw->connected || !out || cap <= 0) return 0;
    int n = 0;
    pthread_mutex_lock(&pw->cache_mu);
    for (int i = 0; i < pw->node_count && n < cap; i++) {
        const PwTrackedNode *node = &pw->nodes[i];
        out[n] = (PsAudioEntry){
            .id = node->id,
            .pid = node->pid,
            .pct = node->pct,
            .muted = node->muted,
            .is_mic = (node->kind == NODE_KIND_SOURCE),
            .is_stream = (node->kind == NODE_KIND_STREAM)
        };
        snprintf(out[n].app_name, sizeof(out[n].app_name), "%s", node->app_name);
        snprintf(out[n].binary, sizeof(out[n].binary), "%s", node->binary);
        snprintf(out[n].media, sizeof(out[n].media), "%s", node->media);
        n++;
    }
    pthread_mutex_unlock(&pw->cache_mu);
    return n;
}

PsAudioBackend ps_audio_pipewire = {
    .name = "pipewire",
    .native_max = 65536,
    .init = pw_audio_init,
    .fetch = pw_audio_fetch,
    .apply = pw_audio_apply,
    .fetch_mic = pw_audio_fetch_mic,
    .apply_mic = pw_audio_apply_mic,
    .fetch_app = pw_audio_fetch_app,
    .apply_app = pw_audio_apply_app,
    .list_entries = pw_audio_list_entries,
    .destroy = pw_audio_destroy,
    .ctx = NULL
};
#endif
