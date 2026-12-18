#ifndef PRECISLIDE_BACKENDS_H
#define PRECISLIDE_BACKENDS_H

#include "precislide/config.h"
#include <stdint.h>

#define PS_AUDIO_MAX_ENTRIES 32

typedef struct {
    uint32_t id;
    int pid;
    double pct;
    int muted;
    int is_mic;
    int is_stream;
    char app_name[64];
    char binary[64];
    char media[64];
} PsAudioEntry;

typedef struct PsAudioBackend {
    const char *name;
    int native_max; /* >100 enables sub-percent raw dispatch */
    int (*init)(struct PsAudioBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct PsAudioBackend *self, double *pct_out);
    int (*apply)(struct PsAudioBackend *self, double raw_pct, int delta_sign);
    /* Extended v0.4 targets (NULL on minimal backends): */
    int (*fetch_mic)(struct PsAudioBackend *self, double *pct_out);
    int (*apply_mic)(struct PsAudioBackend *self, double raw_pct, int delta_sign);
    int (*fetch_app)(struct PsAudioBackend *self, const char *filter, int focus_pid, const char *focus_app, double *pct_out);
    int (*apply_app)(struct PsAudioBackend *self, const char *filter, int focus_pid, const char *focus_app, double raw_pct, int delta_sign);
    int (*list_entries)(struct PsAudioBackend *self, PsAudioEntry *out, int cap);
    void (*destroy)(struct PsAudioBackend *self);
    void *ctx;
} PsAudioBackend;

typedef struct {
    char id[64];
    char label[64];
    double pct;
    int is_external;
} PsMonitorEntry;

typedef struct PsBrightBackend {
    const char *name;
    int native_max;        /* >100 enables sub-percent raw dispatch when !handles_native_osd */
    int handles_native_osd; /* 1 if backend already triggers DE OSD (KDE/GNOME) */
    int (*init)(struct PsBrightBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct PsBrightBackend *self, double *pct_out);
    int (*apply)(struct PsBrightBackend *self, double raw_pct);
    int (*list_monitors)(struct PsBrightBackend *self, PsMonitorEntry *out, int cap);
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
PsBrightBackend *ps_bright_select_ext(const PrecislideConfig *cfg);
PsBrightBackend *ps_bright_select_kbd(const PrecislideConfig *cfg);
PsOsdBackend *ps_osd_select(const PrecislideConfig *cfg);
int ps_audio_match_entry(const PsAudioEntry *e, const char *filter, int focus_pid, const char *focus_app);

/* Session/Context helpers (locked session detection + cached active window focus + peers). */
typedef struct {
    char app[96];
    char title[192];
    int pid;
    int locked;
} PsFocusSnapshot;

void ps_ctx_init(void);
void ps_ctx_destroy(void);
void ps_ctx_get_snapshot(PsFocusSnapshot *out);
int ps_ctx_is_session_locked(void);
void ps_ctx_refresh_active_window(char *app_buf, size_t app_cap, char *title_buf, size_t title_cap);
void ps_ctx_refresh_power_lid(int *power_mode, int *lid_closed);
int ps_ctx_detect_competing_daemons(char *out_buf, size_t out_cap);

#ifdef PRECISLIDE_HAVE_DBUS
#include <dbus/dbus.h>
DBusConnection *ps_dbus_get_bus(DBusBusType type);
void ps_dbus_shutdown(void);
int ps_dbus_name_has_owner(DBusConnection *conn, const char *service);
int ps_dbus_is_available(DBusConnection *conn, const char *service);
DBusMessage *ps_osd_swayosd_build_msg(const char *icon, const char *label, int pct);

typedef struct {
    dbus_uint32_t serial;
    char connector[64];
    dbus_int32_t min_val;
    dbus_int32_t max_val;
    dbus_int32_t value;
} PsMutterBacklightState;

int ps_gnome_parse_mutter_backlight(DBusMessage *reply, PsMutterBacklightState *out);
DBusMessage *ps_gnome_mutter_set_msg(dbus_uint32_t serial, const char *connector, dbus_int32_t val);
#endif

#endif
