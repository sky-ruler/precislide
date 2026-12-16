#include "config.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    const char *tmp = "/tmp/precislide-test-config.toml";
    FILE *fp = fopen(tmp, "w");
    assert(fp != NULL);
    fprintf(fp,
            "# Test configuration\n"
            "[general]\n"
            "device = \"ELAN06FA\"\n"
            "idle_timeout_ms = 5\n"      /* should clamp to 50 */
            "max_volume_pct = 999\n"     /* should clamp to 150 */
            "invert_vol = true # comment\n"
            "log_level = \"debug\"\n"
            "\n"
            "[curve]\n"
            "mode = \"mm\"\n"
            "ref_span_mm = 80.0\n"
            "v_low = 0.25\n"
            "v_high = 2.50\n"
            "gain_min = 0.55\n"
            "gain_max = 3.60\n"
            "\n"
            "[backends]\n"
            "audio = \"alsa\"\n"
            "brightness = \"logind\"\n"
            "osd = \"notify\"\n"
            "backlight_device = \"intel_backlight\"\n");
    fclose(fp);

    PrecislideConfig cfg;
    int rc = config_load(&cfg, tmp);
    unlink(tmp);
    assert(rc == 0);

    assert(strcmp(cfg.device, "ELAN06FA") == 0);
    assert(cfg.idle_timeout_ms == 50);
    assert(cfg.max_volume_pct == 150);
    assert(cfg.invert_vol == 1);
    assert(cfg.log_level == PRECISLIDE_LOG_DEBUG);
    assert(cfg.curve.units_mode == CURVE_UNITS_MM);
    assert(fabs(cfg.curve.ref_span_mm - 80.0) < 1e-6);
    assert(fabs(cfg.curve.gain_min - 0.55) < 1e-6);
    assert(fabs(cfg.curve.gain_max - 3.60) < 1e-6);
    assert(strcmp(cfg.audio_backend, "alsa") == 0);
    assert(strcmp(cfg.bright_backend, "logind") == 0);
    assert(strcmp(cfg.osd_backend, "notify") == 0);
    assert(strcmp(cfg.backlight_device, "intel_backlight") == 0);

    printf("test_config: all assertions passed\n");
    return 0;
}
