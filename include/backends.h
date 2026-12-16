#ifndef PRECISLIDE_BACKENDS_H
#define PRECISLIDE_BACKENDS_H

#include "config.h"

typedef struct AudioBackend {
    const char *name;
    int (*init)(struct AudioBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct AudioBackend *self, double *pct_out);
    int (*apply)(struct AudioBackend *self, int pct);
    void (*destroy)(struct AudioBackend *self);
    void *ctx;
} AudioBackend;

typedef struct BrightBackend {
    const char *name;
    int (*init)(struct BrightBackend *self, const PrecislideConfig *cfg);
    int (*fetch)(struct BrightBackend *self, double *pct_out);
    int (*apply)(struct BrightBackend *self, int pct);
    int handles_native_osd; /* 1 if brightness apply already shows DE OSD */
    void (*destroy)(struct BrightBackend *self);
    void *ctx;
} BrightBackend;

typedef struct OsdBackend {
    const char *name;
    int (*init)(struct OsdBackend *self, const PrecislideConfig *cfg);
    void (*show_volume)(struct OsdBackend *self, int pct);
    void (*show_brightness)(struct OsdBackend *self, int pct);
    void (*destroy)(struct OsdBackend *self);
    void *ctx;
} OsdBackend;

AudioBackend *audio_select_backend(const PrecislideConfig *cfg);
BrightBackend *bright_select_backend(const PrecislideConfig *cfg);
OsdBackend *osd_select_backend(const PrecislideConfig *cfg);

#ifdef PRECISLIDE_HAVE_DBUS
#include <dbus/dbus.h>
DBusConnection *ps_dbus_get_bus(DBusBusType type);
int ps_dbus_name_has_owner(DBusConnection *conn, const char *service);
#endif

#endif
