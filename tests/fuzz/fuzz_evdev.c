#include "precislide/curve.h"
#include "precislide/gesture.h"
#include "precislide/input.h"
#include "precislide/log.h"

#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static int log_silenced = 0;
    if (!log_silenced) {
        ps_log_set_level(PS_LOG_ERROR);
        log_silenced = 1;
    }

    if (size < 4) return 0;

    PrecislideConfig cfg;
    ps_config_defaults(&cfg);
    cfg.allow_two_finger = (data[0] & 1u) ? 1 : 0;
    cfg.allow_edge_gestures = (data[0] & 2u) ? 1 : 0;
    cfg.allow_cursor_passthrough = (data[0] & 4u) ? 1 : 0;
    cfg.natural_scroll = (data[0] & 8u) ? 1 : 0;
    cfg.curve.shape = (PsCurveShape)(data[1] % 4u);
    cfg.filter_mode = (data[0] & 16u) ? PS_FILTER_ONE_EURO : PS_FILTER_NONE;

    /* Populate a broad standalone gesture table so classifier branches get stressed */
    ps_config_load_string(&cfg,
        "mode = \"standalone\"\n"
        "allow_two_finger = true\n"
        "[[gesture]]\nid=\"vol\"\ntype=\"swipe\"\nfingers=4\ndirection=\"up_down\"\naction=\"slider\"\ntarget=\"vol\"\n"
        "[[gesture]]\nid=\"br\"\ntype=\"swipe\"\nfingers=4\ndirection=\"left_right\"\naction=\"slider\"\ntarget=\"bright\"\n"
        "[[gesture]]\nid=\"sw3\"\ntype=\"swipe\"\nfingers=3\ndirection=\"left_right\"\naction=\"key\"\nkeys=[\"ALT\",\"TAB\"]\n"
        "[[gesture]]\nid=\"tap4\"\ntype=\"double_tap\"\nfingers=4\naction=\"mpris\"\ntarget=\"PlayPause\"\n"
        "[[gesture]]\nid=\"tap2\"\ntype=\"tap\"\nfingers=2\naction=\"mouse_btn\"\ntarget=\"BTN_RIGHT\"\n"
        "[[gesture]]\nid=\"pinch2\"\ntype=\"pinch\"\nfingers=2\ndirection=\"in_out\"\naction=\"slider\"\ntarget=\"zoom\"\n"
        "[[gesture]]\nid=\"rot2\"\ntype=\"rotate\"\nfingers=2\ndirection=\"cw_ccw\"\naction=\"key_hold\"\nhold=[\"LEFTCTRL\"]\n",
        strlen(
            "mode = \"standalone\"\n"
            "allow_two_finger = true\n"
            "[[gesture]]\nid=\"vol\"\ntype=\"swipe\"\nfingers=4\ndirection=\"up_down\"\naction=\"slider\"\ntarget=\"vol\"\n"
            "[[gesture]]\nid=\"br\"\ntype=\"swipe\"\nfingers=4\ndirection=\"left_right\"\naction=\"slider\"\ntarget=\"bright\"\n"
            "[[gesture]]\nid=\"sw3\"\ntype=\"swipe\"\nfingers=3\ndirection=\"left_right\"\naction=\"key\"\nkeys=[\"ALT\",\"TAB\"]\n"
            "[[gesture]]\nid=\"tap4\"\ntype=\"double_tap\"\nfingers=4\naction=\"mpris\"\ntarget=\"PlayPause\"\n"
            "[[gesture]]\nid=\"tap2\"\ntype=\"tap\"\nfingers=2\naction=\"mouse_btn\"\ntarget=\"BTN_RIGHT\"\n"
            "[[gesture]]\nid=\"pinch2\"\ntype=\"pinch\"\nfingers=2\ndirection=\"in_out\"\naction=\"slider\"\ntarget=\"zoom\"\n"
            "[[gesture]]\nid=\"rot2\"\ntype=\"rotate\"\nfingers=2\ndirection=\"cw_ccw\"\naction=\"key_hold\"\nhold=[\"LEFTCTRL\"]\n"),
        0);

    PsTouchpadDevice tp;
    memset(&tp, 0, sizeof(tp));
    tp.fd = -1;
    tp.min_x = 0; tp.max_x = 3679; tp.res_x = 31;
    tp.min_y = 0; tp.max_y = 2261; tp.res_y = 31;
    tp.is_semi_mt = (data[2] & 1u) ? 1 : 0;
    tp.is_type_a = (data[2] & 2u) ? 1 : 0;
    tp.is_buttonpad = (data[2] & 4u) ? 1 : 0;
    tp.is_bluetooth = (data[2] & 8u) ? 1 : 0;
    ps_input_apply_device_config(&tp, &cfg);

    PsGestureEngine ge;
    ps_gesture_init(&ge, &cfg);
    PsRuntimeContext ctx = {.active_app = "org.kde.konsole", .active_title = "shell", .power_mode = 1};

    long long t_ms = 1000;
    size_t pos = 4;
    while (pos + 8 <= size) {
        uint16_t raw_type = (uint16_t)(data[pos] | (data[pos + 1] << 8));
        uint16_t raw_code = (uint16_t)(data[pos + 2] | (data[pos + 3] << 8));
        int32_t raw_val = (int32_t)((uint32_t)data[pos + 4] |
                                    ((uint32_t)data[pos + 5] << 8) |
                                    ((uint32_t)data[pos + 6] << 16) |
                                    ((uint32_t)data[pos + 7] << 24));
        pos += 8;

        struct input_event ev;
        memset(&ev, 0, sizeof(ev));
        /* Fold arbitrary bytes heavily onto real evdev event domains plus occasional raw values */
        static const uint16_t types[] = {EV_SYN, EV_KEY, EV_ABS};
        static const uint16_t keys[] = {
            BTN_TOUCH, BTN_LEFT, BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP,
            BTN_TOOL_TRIPLETAP, BTN_TOOL_QUADTAP, BTN_TOOL_QUINTTAP
        };
        static const uint16_t abses[] = {
            ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y,
            ABS_X, ABS_Y
        };
        ev.type = (raw_type & 0x8000u) ? raw_type : types[raw_type % 3u];
        if (ev.type == EV_KEY) {
            ev.code = (raw_code & 0x80u) ? raw_code : keys[raw_code % 7u];
            ev.value = raw_val & 1;
        } else if (ev.type == EV_ABS) {
            ev.code = (raw_code & 0x80u) ? raw_code : abses[raw_code % 6u];
            ev.value = (ev.code == ABS_MT_SLOT) ? (raw_val & 15) : raw_val;
        } else {
            ev.code = (raw_code & 0x10u) ? SYN_DROPPED : SYN_REPORT;
            ev.value = 0;
        }

        t_ms += (long long)((uint8_t)data[pos - 1] % 60u);
        PsInputFrame frames[8];
        int nf = ps_input_process_event(&tp, 0, &ev, t_ms, frames, 8);
        for (int i = 0; i < nf; i++) {
            PsGestureOutput outs[8];
            int no = ps_gesture_feed_frame(&ge, &cfg, &tp, &frames[i], &ctx, outs, 8);
            for (int k = 0; k < no; k++) {
                if (outs[k].kind == PS_GEV_SLIDER_DELTA) {
                    assert(isfinite(outs[k].norm_d));
                    assert(isfinite(outs[k].dt_sec));
                    double vel = 0.0;
                    double dpct = ps_curve_apply(&cfg.curve, outs[k].norm_d, outs[k].dt_sec, &vel);
                    assert(isfinite(dpct));
                    assert(isfinite(vel));
                }
            }
        }
        if ((pos & 31u) == 0u) {
            PsGestureOutput tout[4];
            ps_gesture_tick(&ge, &cfg, &tp, &ctx, t_ms + 30, tout, 4);
        }
    }

    return 0;
}
