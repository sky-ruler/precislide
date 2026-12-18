#include "precislide/config.h"
#include "precislide/actions.h"
#include "precislide/log.h"

#include <assert.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    const char *tmp = "/tmp/precislide-test-v03.toml";
    FILE *fp = fopen(tmp, "w");
    assert(fp != NULL);
    fprintf(fp,
            "# v0.3 Test configuration\n"
            "[general]\n"
            "mode = \"standalone\"\n"
            "settle_window_ms = 25\n"
            "allow_two_finger = false\n"
            "allow_cursor_passthrough = false\n"
            "idle_timeout_ms = 5\n"
            "max_volume_pct = 999\n"
            "log_level = \"debug\"\n"
            "\n"
            "[smoothness]\n"
            "filter = \"one_euro\"\n"
            "min_cutoff_hz = 4.0\n"
            "beta = 0.10\n"
            "audio_scale = \"perceptual\"\n"
            "unmute_on = \"up_only\"\n"
            "min_brightness_pct = 2\n"
            "\n"
            "[curve]\n"
            "curve_type = \"piecewise\"\n"
            "curve_points = [[0.2, 0.5], [1.0, 1.5], [2.0, 3.2]]\n"
            "\n"
            "[device.\"Magic Trackpad\"]\n"
            "angle_offset_deg = -7.5\n"
            "invert_x = true\n"
            "\n"
            "[[gesture]]\n"
            "id = \"browser_zoom\"\n"
            "priority = 10\n"
            "type = \"swipe\"\n"
            "fingers = 3\n"
            "direction = \"up_down\"\n"
            "zone = \"right_edge\"\n"
            "when = { app = \"firefox|chromium\", modifiers = [\"LEFTCTRL\"], power = \"battery\", lid_closed = true }\n"
            "action = \"slider\"\n"
            "target = \"pipe:/tmp/ps-test.fifo\"\n"
            "step_pct = 5\n"
            "osd_silent = true\n"
            "\n"
            "[[gesture]]\n"
            "id = \"two_finger_warn\"\n"
            "type = \"rotate\"\n"
            "fingers = 2\n"
            "direction = \"cw_ccw\"\n"
            "action = \"rel_scroll\"\n"
            "target = \"wheel_hi_res\"\n");
    fclose(fp);

    PrecislideConfig cfg;
    int rc = ps_config_load(&cfg, tmp, 0);
    unlink(tmp);
    assert(rc == 0);

    assert(cfg.mode == PS_MODE_STANDALONE);
    assert(cfg.settle_window_ms == 25);
    assert(cfg.idle_timeout_ms == 50);
    assert(cfg.max_volume_pct == 150);
    assert(cfg.min_brightness_pct == 2);
    assert(cfg.curve.shape == CURVE_TYPE_PIECEWISE && cfg.curve.point_count == 3);
    assert(cfg.device_rule_count == 1);
    assert(fabs(cfg.device_rules[0].angle_offset_deg - (-7.5)) < 1e-6);

    assert(cfg.gesture_count == 2);
    const PsGestureRule *g0 = &cfg.gestures[0];
    assert(strcmp(g0->id, "browser_zoom") == 0);
    assert(g0->priority == 10 && g0->fingers == 3 && g0->zone == PS_ZONE_RIGHT_EDGE);
    assert(strcmp(g0->app_pattern, "firefox|chromium") == 0);
    assert(g0->modifier_count == 1 && g0->modifiers[0] == KEY_LEFTCTRL);
    assert(g0->power_mode == 2 && g0->lid_mode == 2);
    assert(g0->target_kind == PS_TARGET_PIPE && strcmp(g0->target_str, "/tmp/ps-test.fifo") == 0);
    assert(g0->osd_silent == 1);

    char rep[512] = "";
    int warns = 0;
    assert(ps_config_validate(&cfg, rep, sizeof(rep), &warns) == 0);
    assert(warns >= 1); /* 2-finger rule without allow_two_finger produces clear warning */

    /* Fuzz/malformed TOML resilience check */
    const char *bad = "/tmp/precislide-malformed.toml";
    fp = fopen(bad, "w");
    assert(fp != NULL);
    fprintf(fp, "[[[[unterminated\nkey_without_eq\nwhen = {{{broken\ncurve_points = [[nan,]]\n");
    fclose(fp);
    assert(ps_config_load(&cfg, bad, 1) == 0);
    unlink(bad);

    /* v0.6.0 config additions: edge gestures toggle, tap_lift_grace_ms, natural_scroll, tap_hold, mouse_btn, zoom */
    const char *v06 = "/tmp/precislide-test-v06.toml";
    fp = fopen(v06, "w");
    assert(fp != NULL);
    fprintf(fp,
            "allow_cursor_passthrough = false\n"
            "allow_two_finger = false\n"
            "allow_edge_gestures = true\n"
            "tap_lift_grace_ms = 70\n"
            "natural_scroll = true\n"
            "[[gesture]]\n"
            "id = \"edge_vol\"\n"
            "type = \"swipe\"\n"
            "fingers = 1\n"
            "zone = \"right_edge\"\n"
            "direction = \"up_down\"\n"
            "action = \"slider\"\n"
            "target = \"vol\"\n"
            "[[gesture]]\n"
            "id = \"pinch_zoom\"\n"
            "type = \"pinch\"\n"
            "fingers = 2\n"
            "zone = \"left_edge\"\n"
            "direction = \"in_out\"\n"
            "action = \"slider\"\n"
            "target = \"zoom\"\n"
            "[[gesture]]\n"
            "id = \"th_3f\"\n"
            "type = \"tap_hold\"\n"
            "fingers = 3\n"
            "action = \"mouse_btn\"\n"
            "target = \"BTN_SIDE\"\n");
    fclose(fp);
    assert(ps_config_load(&cfg, v06, 0) == 0);
    unlink(v06);
    assert(cfg.allow_edge_gestures == 1 && cfg.tap_lift_grace_ms == 70 && cfg.natural_scroll == 1);
    assert(cfg.gesture_count == 3);
    assert(cfg.gestures[1].target_kind == PS_TARGET_ZOOM);
    assert(cfg.gestures[2].type == PS_GESTURE_TAP_HOLD && cfg.gestures[2].action == PS_ACTION_MOUSE_BTN);
    assert(ps_actions_parse_key("BTN_SIDE") == BTN_SIDE);
    assert(ps_actions_parse_key("BTN_EXTRA") == BTN_EXTRA);
    warns = 0;
    assert(ps_config_validate(&cfg, rep, sizeof(rep), &warns) == 0);
    assert(warns == 0);

    /* ipc_only mode must never auto-populate standalone default gestures */
    const char *ipc_cfg = "/tmp/precislide-test-ipconly.toml";
    fp = fopen(ipc_cfg, "w");
    assert(fp != NULL);
    fprintf(fp, "mode = \"ipc_only\"\n[smoothness]\nfilter = \"none\"\n");
    fclose(fp);
    ps_log_set_level(PS_LOG_WARN);
    for (int iter = 0; iter < 500; iter++) {
        PrecislideConfig ic;
        assert(ps_config_load(&ic, ipc_cfg, 1) == 0);
        assert(ic.mode == PS_MODE_IPC_ONLY && ic.gesture_count == 0);
        assert(ps_config_validate(&ic, rep, sizeof(rep), &warns) == 0);
    }
    ps_log_set_level(PS_LOG_INFO);
    unlink(ipc_cfg);

    /* Zero-I/O ps_config_load_string + SwayOSD backend + NaN/overflow clamping */
    const char *mem_toml =
        "mode = \"standalone\"\n"
        "fingers = 999999999999\n"
        "[backends]\nosd = \"swayosd\"\n"
        "[curve]\nv_low = nan\nref_span_mm = -50.0\n"
        "[[gesture]]\nid = \"bad_f\"\nfingers = 99999999999\ntype = \"tap\"\naction = \"mpris\"\ntarget = \"PlayPause\"\n";
    PrecislideConfig mc;
    assert(ps_config_load_string(&mc, mem_toml, strlen(mem_toml), 0) == 0);
    assert(strcmp(mc.osd_backend, "swayosd") == 0);
    assert(mc.curve.v_low >= 0.0 && mc.curve.ref_span_mm >= 15.0);
    assert(ps_config_validate(&mc, rep, sizeof(rep), &warns) == -1);

    printf("test_config: all assertions passed\n");
    return 0;
}
