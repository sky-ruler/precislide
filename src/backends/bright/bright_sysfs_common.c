#define _POSIX_C_SOURCE 200809L
#include "bright_sysfs_common.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_uint_file(const char *path, uint32_t *out) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    unsigned long v = 0;
    int rc = (fscanf(fp, "%lu", &v) == 1) ? 0 : -1;
    fclose(fp);
    if (rc == 0) *out = (uint32_t)v;
    return rc;
}

static int read_str_file(const char *path, char *buf, size_t cap) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    if (!fgets(buf, (int)cap, fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
        buf[--len] = '\0';
    }
    return 0;
}

static int type_rank(const char *type_str) {
    if (strcmp(type_str, "firmware") == 0) return 3;
    if (strcmp(type_str, "platform") == 0) return 2;
    if (strcmp(type_str, "raw") == 0) return 1;
    return 0;
}

int sysfs_backlight_find(const char *preferred, SysfsBacklight *out) {
    if (!out) return -1;
    DIR *d = opendir("/sys/class/backlight");
    if (!d) return -1;

    int best_rank = -1;
    uint32_t best_max = 0;
    SysfsBacklight best = {0};
    int found = 0;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (preferred && *preferred && strcmp(preferred, "auto") != 0 &&
            strcmp(ent->d_name, preferred) != 0) {
            continue;
        }

        SysfsBacklight cand = {0};
        if (strlen(ent->d_name) >= sizeof(cand.name)) continue;
        memcpy(cand.name, ent->d_name, strlen(ent->d_name) + 1);
        snprintf(cand.brightness_path, sizeof(cand.brightness_path),
                 "/sys/class/backlight/%s/brightness", ent->d_name);
        snprintf(cand.max_path, sizeof(cand.max_path),
                 "/sys/class/backlight/%s/max_brightness", ent->d_name);

        if (read_uint_file(cand.max_path, &cand.max_val) != 0 || cand.max_val == 0) {
            continue;
        }

        char type_path[384], type_buf[32] = "";
        snprintf(type_path, sizeof(type_path), "/sys/class/backlight/%s/type", ent->d_name);
        int rank = (read_str_file(type_path, type_buf, sizeof(type_buf)) == 0)
                   ? type_rank(type_buf)
                   : 0;

        if (!found || rank > best_rank || (rank == best_rank && cand.max_val > best_max)) {
            best = cand;
            best_rank = rank;
            best_max = cand.max_val;
            found = 1;
        }
    }
    closedir(d);

    if (found) {
        *out = best;
        return 0;
    }
    return -1;
}

int sysfs_backlight_read_raw(const SysfsBacklight *bl, uint32_t *val_out) {
    if (!bl || !val_out) return -1;
    return read_uint_file(bl->brightness_path, val_out);
}
