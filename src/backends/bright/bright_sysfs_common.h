#ifndef PRECISLIDE_BRIGHT_SYSFS_COMMON_H
#define PRECISLIDE_BRIGHT_SYSFS_COMMON_H

#include <stdint.h>

typedef struct {
    char name[64];
    char brightness_path[384];
    char max_path[384];
    uint32_t max_val;
} SysfsBacklight;

int sysfs_backlight_find(const char *preferred, SysfsBacklight *out);
int sysfs_backlight_read_raw(const SysfsBacklight *bl, uint32_t *val_out);

#endif
