#include "precislide/config.h"
#include "precislide/log.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static int log_silenced = 0;
    if (!log_silenced) {
        ps_log_set_level(PS_LOG_ERROR);
        log_silenced = 1;
    }

    PrecislideConfig cfg;
    ps_config_load_string(&cfg, (const char *)data, size, (size & 1u) != 0);

    char rep[512];
    int warns = 0;
    ps_config_validate(&cfg, rep, sizeof(rep), &warns);
    ps_config_find_device_rule(&cfg, "ELAN06FA:00 Touchpad", "/dev/input/event0");
    return 0;
}
