#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_DDCUTIL
#include <ddcutil_c_api.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DDC_MAX_MONITORS 8

typedef struct {
    int dispno;
    DDCA_Display_Handle dh;
    uint16_t max_val;
    uint16_t cur_val;
    double cur_pct;
    char model[64];
} DdcMonitor;

typedef struct {
    pthread_mutex_t mu;
    DdcMonitor mons[DDC_MAX_MONITORS];
    int count;
} DdcCtx;

static int ddc_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    DDCA_Display_Info_List *dlist = NULL;
    if (ddca_get_display_info_list2(false, &dlist) != 0 || !dlist) return -1;
    if (dlist->ct <= 0) {
        ddca_free_display_info_list(dlist);
        return -1;
    }

    DdcCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        ddca_free_display_info_list(dlist);
        return -1;
    }
    pthread_mutex_init(&ctx->mu, NULL);

    for (int i = 0; i < dlist->ct && ctx->count < DDC_MAX_MONITORS; i++) {
        DDCA_Display_Info *di = &dlist->info[i];
        DDCA_Display_Handle dh = NULL;
        if (ddca_open_display2(di->dref, false, &dh) != 0 || !dh) continue;

        DDCA_Non_Table_Vcp_Value val = {0};
        if (ddca_get_non_table_vcp_value(dh, 0x10, &val) != 0) {
            ddca_close_display(dh);
            continue;
        }
        uint16_t max_v = (uint16_t)(((uint16_t)val.mh << 8) | val.ml);
        uint16_t cur_v = (uint16_t)(((uint16_t)val.sh << 8) | val.sl);
        if (max_v == 0) max_v = 100;

        DdcMonitor *m = &ctx->mons[ctx->count++];
        m->dispno = di->dispno;
        m->dh = dh;
        m->max_val = max_v;
        m->cur_val = cur_v;
        m->cur_pct = 100.0 * (double)cur_v / (double)max_v;
        snprintf(m->model, sizeof(m->model), "%s",
                 di->model_name[0] ? di->model_name : "ExternalMonitor");
    }

    ddca_free_display_info_list(dlist);
    if (ctx->count == 0) {
        pthread_mutex_destroy(&ctx->mu);
        free(ctx);
        return -1;
    }

    self->native_max = (int)ctx->mons[0].max_val;
    self->handles_native_osd = 0;
    self->ctx = ctx;
    return 0;
}

static int ddc_fetch(PsBrightBackend *self, double *pct_out) {
    DdcCtx *ctx = (DdcCtx *)self->ctx;
    if (!ctx) return -1;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->count <= 0) {
        pthread_mutex_unlock(&ctx->mu);
        return -1;
    }
    if (pct_out) *pct_out = ctx->mons[0].cur_pct;
    pthread_mutex_unlock(&ctx->mu);
    return 0;
}

static int ddc_apply(PsBrightBackend *self, double raw_pct) {
    DdcCtx *ctx = (DdcCtx *)self->ctx;
    if (!ctx) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    pthread_mutex_lock(&ctx->mu);
    int applied = 0;
    for (int i = 0; i < ctx->count; i++) {
        DdcMonitor *m = &ctx->mons[i];
        uint16_t target = (uint16_t)llround((raw_pct / 100.0) * (double)m->max_val);
        if (ddca_set_non_table_vcp_value(m->dh, 0x10,
                                         (uint8_t)(target >> 8),
                                         (uint8_t)(target & 0xFF)) == 0) {
            m->cur_val = target;
            m->cur_pct = raw_pct;
            applied++;
        }
    }
    pthread_mutex_unlock(&ctx->mu);
    return applied > 0 ? 0 : -1;
}

static int ddc_list_monitors(PsBrightBackend *self, PsMonitorEntry *out, int cap) {
    DdcCtx *ctx = (DdcCtx *)self->ctx;
    if (!ctx || !out || cap <= 0) return 0;
    pthread_mutex_lock(&ctx->mu);
    int n = ctx->count < cap ? ctx->count : cap;
    for (int i = 0; i < n; i++) {
        snprintf(out[i].id, sizeof(out[i].id), "ddc:%d", ctx->mons[i].dispno);
        snprintf(out[i].label, sizeof(out[i].label), "%s", ctx->mons[i].model);
        out[i].pct = ctx->mons[i].cur_pct;
        out[i].is_external = 1;
    }
    pthread_mutex_unlock(&ctx->mu);
    return n;
}

static void ddc_destroy(PsBrightBackend *self) {
    DdcCtx *ctx = (DdcCtx *)self->ctx;
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mu);
    for (int i = 0; i < ctx->count; i++) {
        if (ctx->mons[i].dh) ddca_close_display(ctx->mons[i].dh);
        ctx->mons[i].dh = NULL;
    }
    ctx->count = 0;
    pthread_mutex_unlock(&ctx->mu);
    pthread_mutex_destroy(&ctx->mu);
    free(ctx);
    self->ctx = NULL;
}

PsBrightBackend ps_bright_ddc = {
    .name = "ddcutil",
    .native_max = 100,
    .handles_native_osd = 0,
    .init = ddc_init,
    .fetch = ddc_fetch,
    .apply = ddc_apply,
    .list_monitors = ddc_list_monitors,
    .destroy = ddc_destroy,
    .ctx = NULL
};
#endif
