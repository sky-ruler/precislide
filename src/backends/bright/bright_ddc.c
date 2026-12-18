#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"
#include "precislide/log.h"

#ifdef PRECISLIDE_HAVE_DDCUTIL
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DDC_MAX_MONITORS 8

/* Self-contained C11 ABI mirror of libddcutil display & VCP structs (1.x/2.x) */
typedef void *PsDdcaDisplayRef;
typedef void *PsDdcaDisplayHandle;
typedef int PsDdcaStatus;

typedef struct {
    int io_mode;
    union {
        int i2c_busno;
        int hiddev_devno;
    } path;
} PsDdcaIoPath;

typedef struct {
    uint8_t major;
    uint8_t minor;
} PsDdcaVspec;

typedef struct {
    char marker[4]; /* always "DDIN" */
    int dispno;
    PsDdcaIoPath path;
    int usb_bus;
    int usb_device;
    char mfg_id[4];
    char model_name[14];
    char sn[14];
    uint16_t product_code;
    uint8_t edid_bytes[128];
    PsDdcaVspec vcp_version;
    PsDdcaDisplayRef dref;
} PsDdcaDisplayInfo;

typedef struct {
    int ct;
    PsDdcaDisplayInfo info[];
} PsDdcaDisplayInfoList;

typedef struct {
    uint8_t mh;
    uint8_t ml;
    uint8_t sh;
    uint8_t sl;
} PsDdcaNonTableVcpValue;

typedef PsDdcaStatus (*FnGetDisplayList)(bool include_invalid, PsDdcaDisplayInfoList **list_loc);
typedef void (*FnFreeDisplayList)(PsDdcaDisplayInfoList *list);
typedef PsDdcaStatus (*FnOpenDisplay2)(PsDdcaDisplayRef dref, bool wait, PsDdcaDisplayHandle *dh_loc);
typedef PsDdcaStatus (*FnCloseDisplay)(PsDdcaDisplayHandle dh);
typedef PsDdcaStatus (*FnGetNonTableVcp)(PsDdcaDisplayHandle dh, uint8_t code, PsDdcaNonTableVcpValue *valrec);
typedef PsDdcaStatus (*FnSetNonTableVcp)(PsDdcaDisplayHandle dh, uint8_t code, uint8_t hi, uint8_t lo);
typedef const char *(*FnDdcVersionStr)(void);

typedef struct {
    void *lib;
    int loaded;
    int attempted;
    FnGetDisplayList get_list;
    FnFreeDisplayList free_list;
    FnOpenDisplay2 open_disp;
    FnCloseDisplay close_disp;
    FnGetNonTableVcp get_vcp;
    FnSetNonTableVcp set_vcp;
} DdcApi;

static pthread_mutex_t g_api_mu = PTHREAD_MUTEX_INITIALIZER;
static DdcApi g_api = {0};

static int load_sym(void *lib, const char *name, void *dst_fn_ptr) {
    void *sym = dlsym(lib, name);
    if (!sym) return -1;
    memcpy(dst_fn_ptr, &sym, sizeof(sym));
    return 0;
}

static const DdcApi *ddc_load_api(void) {
    pthread_mutex_lock(&g_api_mu);
    if (g_api.loaded) {
        pthread_mutex_unlock(&g_api_mu);
        return &g_api;
    }
    if (g_api.attempted) {
        pthread_mutex_unlock(&g_api_mu);
        return NULL;
    }
    g_api.attempted = 1;

    static const char *const sonames[] = {
        "libddcutil.so.5",
        "libddcutil.so.4",
        "libddcutil.so.3"
    };
    for (size_t i = 0; i < sizeof(sonames) / sizeof(sonames[0]); i++) {
        void *h = dlopen(sonames[i], RTLD_LAZY | RTLD_LOCAL);
        if (!h) continue;

        FnGetDisplayList gl = NULL;
        FnFreeDisplayList fl = NULL;
        FnOpenDisplay2 od = NULL;
        FnCloseDisplay cd = NULL;
        FnGetNonTableVcp gv = NULL;
        FnSetNonTableVcp sv = NULL;

        if (load_sym(h, "ddca_get_display_info_list2", &gl) == 0 &&
            load_sym(h, "ddca_free_display_info_list", &fl) == 0 &&
            load_sym(h, "ddca_open_display2", &od) == 0 &&
            load_sym(h, "ddca_close_display", &cd) == 0 &&
            load_sym(h, "ddca_get_non_table_vcp_value", &gv) == 0 &&
            load_sym(h, "ddca_set_non_table_vcp_value", &sv) == 0) {
            FnDdcVersionStr vs = NULL;
            (void)load_sym(h, "ddca_ddcutil_version_string", &vs);
            /* Keep library loaded for daemon lifetime because libddcutil manages internal worker state */
            g_api.lib = h;
            g_api.get_list = gl;
            g_api.free_list = fl;
            g_api.open_disp = od;
            g_api.close_disp = cd;
            g_api.get_vcp = gv;
            g_api.set_vcp = sv;
            g_api.loaded = 1;
            PS_INFO("Loaded %s dynamically (%s)", sonames[i], vs ? vs() : "runtime");
            break;
        }
        dlclose(h);
    }

    if (!g_api.loaded) {
        PS_DBG("Optional libddcutil not present; external monitor DDC/CI disabled");
    }
    const DdcApi *res = g_api.loaded ? &g_api : NULL;
    pthread_mutex_unlock(&g_api_mu);
    return res;
}

typedef struct {
    int dispno;
    PsDdcaDisplayHandle dh;
    uint16_t max_val;
    uint16_t cur_val;
    double cur_pct;
    char model[64];
} DdcMonitor;

typedef struct {
    const DdcApi *api;
    pthread_mutex_t mu;
    DdcMonitor mons[DDC_MAX_MONITORS];
    int count;
} DdcCtx;

static int ddc_init(PsBrightBackend *self, const PrecislideConfig *cfg) {
    (void)cfg;
    const DdcApi *api = ddc_load_api();
    if (!api) return -1;

    PsDdcaDisplayInfoList *dlist = NULL;
    if (api->get_list(false, &dlist) != 0 || !dlist) return -1;
    if (dlist->ct <= 0) {
        api->free_list(dlist);
        return -1;
    }

    DdcCtx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        api->free_list(dlist);
        return -1;
    }
    ctx->api = api;
    pthread_mutex_init(&ctx->mu, NULL);

    for (int i = 0; i < dlist->ct && ctx->count < DDC_MAX_MONITORS; i++) {
        PsDdcaDisplayInfo *di = &dlist->info[i];
        if (memcmp(di->marker, "DDIN", 4) != 0) {
            PS_WARN("libddcutil DDCA_Display_Info marker mismatch; skipping DDC probing");
            break;
        }
        PsDdcaDisplayHandle dh = NULL;
        if (!di->dref || api->open_disp(di->dref, false, &dh) != 0 || !dh) continue;

        PsDdcaNonTableVcpValue val = {0};
        if (api->get_vcp(dh, 0x10, &val) != 0) {
            api->close_disp(dh);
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

    api->free_list(dlist);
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
    if (!ctx || !ctx->api) return -1;
    if (raw_pct < 0.0) raw_pct = 0.0;
    if (raw_pct > 100.0) raw_pct = 100.0;

    pthread_mutex_lock(&ctx->mu);
    int applied = 0;
    for (int i = 0; i < ctx->count; i++) {
        DdcMonitor *m = &ctx->mons[i];
        uint16_t target = (uint16_t)llround((raw_pct / 100.0) * (double)m->max_val);
        if (ctx->api->set_vcp(m->dh, 0x10,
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
        if (ctx->mons[i].dh && ctx->api) ctx->api->close_disp(ctx->mons[i].dh);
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
