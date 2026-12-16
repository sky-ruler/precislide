#ifndef PRECISLIDE_BACKENDS_H
#define PRECISLIDE_BACKENDS_H

#include "precislide/config.h"

typedef struct PsAudioBackend {
    const char *name;
    int native_max; /* >100 enables sub-percent raw dispatch */
    int (*init)(struct PsAudioBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct PsAudioBackend *self, double *pct_out);
    int (*apply)(struct PsAudioBackend *self, double raw_pct, int delta_sign);
    void (*destroy)(struct PsAudioBackend *self);
    void *ctx;
} PsAudioBackend;

typedef struct PsBrightBackend {
    const char *name;
    int native_max;        /* >100 enables sub-percent raw dispatch when !handles_native_osd */
    int handles_native_osd; /* 1 if backend already triggers DE OSD (KDE/GNOME) */
    int (*init)(struct PsBrightBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct PsBrightBackend *self, double *pct_out);
    int (*apply)(struct PsBrightBackend *self, double raw_pct);
    void (*destroy)(struct PsBrightBackend *self);
    void *ctx;
} PsBrightBackend;

typedef struct PsOsdBackend {
    const char *name;
    int (*init)(struct PsOsdBackend *self, const PrecislideConfig *cfg);
    void (*show_volume)(struct PsOsdBackend *self, int pct, const char *icon, const char *label);
    void (*show_brightness)(struct PsOsdBackend *self, int pct, const char *icon, const char *label);
    void (*destroy)(struct PsOsdBackend *self);
    void *ctx;
} PsOsdBackend;

PsAudioBackend *ps_audio_select(const PrecislideConfig *cfg);
PsBrightBackend *ps_bright_select(const PrecislideConfig *cfg);
PsOsdBackend *ps_osd_select(const PrecislideConfig *cfg);

/* Session/Context helpers (locked session detection + peer daemon conflict check). */
int ps_ctx_is_session_locked(void);
void ps_ctx_refresh_active_window(char *app_buf, size_t app_cap, char *title_buf, size_t title_cap);
int ps_ctx_detect_competing_daemons(char *out_buf, size_t out_cap);

#ifdef PRECISLIDE_HAVE_DBUS
#include <dbus/dbus.h>
DBusConnection *ps_dbus_get_bus(DBusBusType type);
int ps_dbus_name_has_owner(DBusConnection *conn, const char *service);
int ps_dbus_is_available(DBusConnection *conn, const char *service);
#endif

#endif
