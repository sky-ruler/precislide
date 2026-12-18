mod config_mgr;
mod curve_math;
mod ipc_client;

use config_mgr::{
    build_preset_gestures, load_config, new_rule, restore_raw_config, save_config_atomic,
    GestureRuleItem, StudioConfig,
};
use curve_math::{build_curve_svg_path, velocity_to_xy};
use ipc_client::{spawn_ipc_worker, DaemonEvent, StudioCmd};
use slint::{ComponentHandle, ModelRc, SharedString, Timer, TimerMode, VecModel};
use std::cell::RefCell;
use std::env;
#[cfg(unix)]
use std::os::unix::process::CommandExt;
use std::path::PathBuf;
use std::process::Command;
use std::rc::Rc;
use std::thread;
use std::time::Duration;

slint::include_modules!();

struct StudioState {
    cfg: StudioConfig,
    backup_raw: Option<String>,
    countdown: i32,
}

fn action_summary(g: &GestureRuleItem) -> String {
    match g.action.as_str() {
        "slider" => match g.target.as_str() {
            "vol" => "Master Volume (Continuous)".into(),
            "bright" => "Display Brightness (Continuous)".into(),
            "app_vol:focused" => "Focused App Volume".into(),
            "mic" => "Microphone Gain".into(),
            "bright_ext" => "External Monitor Brightness".into(),
            "kbd_bright" => "Keyboard Backlight".into(),
            "media_scrub" => "Scrub Media Timeline".into(),
            "zoom" => "Smooth Page & App Zoom".into(),
            other => format!("Slider: {}", other),
        },
        "key" | "key_hold" => {
            if g.keys_csv.is_empty() {
                "Shortcut (click to record)".into()
            } else {
                format!("Shortcut: {}", g.keys_csv)
            }
        }
        "mpris" => match g.target.as_str() {
            "PlayPause" => "Play / Pause Media".into(),
            "Next" => "Next Track".into(),
            "Previous" => "Previous Track".into(),
            "Stop" => "Stop Media".into(),
            other => format!("Media: {}", other),
        },
        "mouse_btn" => match g.target.as_str() {
            "BTN_MIDDLE" | "MIDDLE" => "Mouse Middle Click".into(),
            "BTN_SIDE" | "BACK" | "SIDE" => "Mouse Back Button".into(),
            "BTN_EXTRA" | "FORWARD" | "EXTRA" => "Mouse Forward Button".into(),
            "BTN_RIGHT" => "Mouse Right Click".into(),
            other => format!("Mouse: {}", other),
        },
        "rel_scroll" => {
            if g.target.contains('h') {
                "Smooth Horizontal Scroll".into()
            } else {
                "Smooth Vertical Scroll".into()
            }
        }
        "exec" => {
            if g.target.is_empty() {
                "Run Shell Command".into()
            } else {
                format!("Run: {}", g.target)
            }
        }
        _ => g.target.clone(),
    }
}

fn gesture_summary(g: &GestureRuleItem) -> String {
    let motion = match g.gtype.as_str() {
        "swipe" => match g.zone.as_str() {
            "left_edge" => "Left Edge Slide",
            "right_edge" => "Right Edge Slide",
            "top_edge" => "Top Edge Slide",
            "bottom_edge" => "Bottom Edge Slide",
            _ => match g.direction.as_str() {
                "up_down" => "Vertical Swipe",
                "left_right" => "Horizontal Swipe",
                "up" => "Swipe Up",
                "down" => "Swipe Down",
                "left" => "Swipe Left",
                "right" => "Swipe Right",
                _ => "Swipe",
            },
        },
        "tap" => match g.zone.as_str() {
            "top_left_corner" => "Top-Left Corner Tap",
            "top_right_corner" => "Top-Right Corner Tap",
            "bottom_left_corner" => "Bottom-Left Corner Tap",
            "bottom_right_corner" => "Bottom-Right Corner Tap",
            _ => "Tap",
        },
        "double_tap" => "Double Tap",
        "triple_tap" => "Triple Tap",
        "hold" => "Hold & Drag",
        "tap_hold" => "Tap & Hold",
        "pinch" => match g.direction.as_str() {
            "in" => "Pinch In",
            "out" => "Spread Out",
            _ => "Pinch",
        },
        "rotate" => match g.direction.as_str() {
            "cw" => "Rotate Clockwise",
            "ccw" => "Rotate Counter-Clockwise",
            _ => "Rotate",
        },
        "click" => "Physical Click",
        other => other,
    };
    format!("{}-Finger {}", g.fingers, motion)
}

fn normalize_recorded_key(raw: &str) -> String {
    let mut parts: Vec<String> = Vec::new();
    let tokens: Vec<&str> = raw.split('+').collect();
    for (idx, tok) in tokens.iter().enumerate() {
        let is_last = idx + 1 == tokens.len();
        if !is_last {
            parts.push(tok.to_uppercase());
            continue;
        }
        let mapped = match tok.chars().next() {
            Some('\u{f700}') => "UP".into(),
            Some('\u{f701}') => "DOWN".into(),
            Some('\u{f702}') => "LEFT".into(),
            Some('\u{f703}') => "RIGHT".into(),
            Some('\u{f704}') => "F1".into(),
            Some('\u{f705}') => "F2".into(),
            Some('\u{f706}') => "F3".into(),
            Some('\u{f707}') => "F4".into(),
            Some('\u{f708}') => "F5".into(),
            Some('\u{f709}') => "F6".into(),
            Some('\u{f70a}') => "F7".into(),
            Some('\u{f70b}') => "F8".into(),
            Some('\u{f70c}') => "F9".into(),
            Some('\u{f70d}') => "F10".into(),
            Some('\u{f70e}') => "F11".into(),
            Some('\u{f70f}') => "F12".into(),
            Some('\u{0009}') => "TAB".into(),
            Some('\u{0020}') => "SPACE".into(),
            Some('\u{0008}') => "BACKSPACE".into(),
            Some('\u{000d}') | Some('\n') => "ENTER".into(),
            Some('\u{001b}') => "ESC".into(),
            Some('\u{007f}') => "DELETE".into(),
            Some('-') => "MINUS".into(),
            Some('=') | Some('+') => "EQUAL".into(),
            Some(',') => "COMMA".into(),
            Some('.') => "DOT".into(),
            Some('/') => "SLASH".into(),
            Some(';') => "SEMICOLON".into(),
            Some('[') => "LEFTBRACE".into(),
            Some(']') => "RIGHTBRACE".into(),
            Some('\\') => "BACKSLASH".into(),
            Some('`') | Some('~') => "GRAVE".into(),
            Some(c) if c.is_ascii_alphanumeric() => c.to_ascii_uppercase().to_string(),
            _ => String::new(),
        };
        if !mapped.is_empty() {
            parts.push(mapped);
        }
    }
    if parts.is_empty() {
        "SUPER".into()
    } else {
        parts.join("+")
    }
}

fn sync_globals_to_ui(ui: &PrecislideStudio, cfg: &StudioConfig, live_vel: f64) {
    ui.set_natural_scroll(cfg.natural_scroll);
    ui.set_allow_two_finger(cfg.allow_two_finger);
    ui.set_allow_edge_gestures(cfg.allow_edge_gestures);
    ui.set_rearm_after_zero(cfg.rearm_after_zero);
    ui.set_ignore_when_locked(cfg.ignore_when_locked);
    ui.set_engine_mode(cfg.mode.clone().into());
    ui.set_osd_backend_pref(cfg.osd_backend_pref.clone().into());
    ui.set_gnome_overlap_warning(config_mgr::has_gnome_3f_overlap(cfg));

    ui.set_curve_shape(cfg.curve.shape.clone().into());
    ui.set_v_low(cfg.curve.v_low as f32);
    ui.set_v_high(cfg.curve.v_high as f32);
    ui.set_gain_min(cfg.curve.gain_min as f32);
    ui.set_gain_max(cfg.curve.gain_max as f32);
    ui.set_exponent(cfg.curve.exponent as f32);
    ui.set_filter_mode(cfg.curve.filter.clone().into());
    ui.set_audio_scale(cfg.curve.audio_scale.clone().into());
    ui.set_bright_scale(cfg.curve.bright_scale.clone().into());

    ui.set_curve_stroke_svg(build_curve_svg_path(&cfg.curve, 440.0, 220.0, false).into());
    ui.set_curve_fill_svg(build_curve_svg_path(&cfg.curve, 440.0, 220.0, true).into());
    let (mx, my, gain) = velocity_to_xy(&cfg.curve, live_vel, 440.0, 220.0);
    ui.set_marker_x_norm((mx / 440.0) as f32);
    ui.set_marker_y_norm((my / 220.0) as f32);
    ui.set_live_gain(gain as f32);
}

fn sync_selected_rule_fields(ui: &PrecislideStudio, cfg: &StudioConfig, orig_idx: usize) {
    if let Some(r) = cfg.gestures.get(orig_idx) {
        ui.set_selected_rule(orig_idx as i32);
        ui.set_sel_fingers(r.fingers);
        ui.set_sel_gtype(r.gtype.clone().into());
        ui.set_sel_direction(r.direction.clone().into());
        ui.set_sel_zone(r.zone.clone().into());
        ui.set_sel_action(r.action.clone().into());
        ui.set_sel_target(r.target.clone().into());
        ui.set_sel_keys_csv(r.keys_csv.clone().into());
        ui.set_sel_when_app(r.when_app.clone().into());
        ui.set_sel_invert(r.invert);
        ui.set_sel_osd_silent(r.osd_silent);
    }
}

fn sync_gestures_to_ui(ui: &PrecislideStudio, cfg: &StudioConfig) {
    let filter_f = ui.get_finger_filter();
    let mut rows = Vec::new();
    let mut first_orig: Option<usize> = None;

    for (orig_idx, g) in cfg.gestures.iter().enumerate() {
        if filter_f > 0 && g.fingers != filter_f {
            continue;
        }
        if first_orig.is_none() {
            first_orig = Some(orig_idx);
        }
        rows.push(GestureRow {
            orig_idx: orig_idx as i32,
            id: g.id.clone().into(),
            enabled: g.enabled,
            gtype: g.gtype.clone().into(),
            fingers: g.fingers,
            direction: g.direction.clone().into(),
            zone: g.zone.clone().into(),
            action: g.action.clone().into(),
            target: g.target.clone().into(),
            keys_csv: g.keys_csv.clone().into(),
            gesture_title: gesture_summary(g).into(),
            action_summary: action_summary(g).into(),
            when_app: g.when_app.clone().into(),
            invert: g.invert,
            osd_silent: g.osd_silent,
        });
    }

    let cur_sel = ui.get_selected_rule() as usize;
    let sel_still_visible = rows.iter().any(|r| r.orig_idx as usize == cur_sel);
    ui.set_gesture_rows(ModelRc::new(VecModel::from(rows)));

    if sel_still_visible {
        sync_selected_rule_fields(ui, cfg, cur_sel);
    } else if let Some(first) = first_orig {
        sync_selected_rule_fields(ui, cfg, first);
    }
    ui.set_gnome_overlap_warning(config_mgr::has_gnome_3f_overlap(cfg));
}

fn has_active_snapshot() -> bool {
    let state_home = env::var("XDG_STATE_HOME").unwrap_or_else(|_| {
        let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
        format!("{}/.local/state", home)
    });
    PathBuf::from(state_home)
        .join("precislide")
        .join("installed.flag")
        .exists()
}

fn find_setup_bin() -> Option<PathBuf> {
    if let Ok(exe) = env::current_exe() {
        if let Some(dir) = exe.parent() {
            let sibling = dir.join("precislide-setup");
            if sibling.exists() {
                return Some(sibling);
            }
        }
    }
    let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    [
        PathBuf::from(&home).join(".local/bin/precislide-setup"),
        PathBuf::from("/usr/local/bin/precislide-setup"),
        PathBuf::from("/usr/bin/precislide-setup"),
    ]
    .into_iter()
    .find(|c| c.exists())
}

fn spawn_update_check(ui_weak: slint::Weak<PrecislideStudio>) {
    thread::spawn(move || {
        let Some(setup) = find_setup_bin() else {
            return;
        };
        let Ok(out) = Command::new(setup).args(["update", "--check"]).output() else {
            return;
        };
        let text = String::from_utf8_lossy(&out.stdout);
        let mut latest = String::new();
        let mut avail = false;
        for tok in text.split_whitespace() {
            if let Some(v) = tok.strip_prefix("latest=") {
                latest = v.to_string();
            } else if let Some(a) = tok.strip_prefix("update_available=") {
                avail = a == "true";
            }
        }
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(u) = ui_weak.upgrade() {
                u.set_latest_version(latest.into());
                u.set_update_available(avail);
            }
        });
    });
}

fn has_graphical_display() -> bool {
    env::var_os("WAYLAND_DISPLAY").is_some_and(|v| !v.is_empty())
        || env::var_os("WAYLAND_SOCKET").is_some_and(|v| !v.is_empty())
        || env::var_os("DISPLAY").is_some_and(|v| !v.is_empty())
}

fn can_fallback_to_software() -> bool {
    has_graphical_display()
        && env::var_os("SLINT_BACKEND").is_none()
        && env::var_os("PRECISLIDE_SW_FALLBACK_DONE").is_none()
}

fn try_reexec_software(err: &slint::PlatformError) -> ! {
    eprintln!(
        "precislide-studio: hardware OpenGL initialization failed ({}); restarting with software renderer...",
        err
    );
    #[cfg(unix)]
    if let Ok(exe) = env::current_exe() {
        let exec_err = Command::new(exe)
            .args(env::args_os().skip(1))
            .env("SLINT_BACKEND", "winit-software")
            .env("PRECISLIDE_SW_FALLBACK_DONE", "1")
            .exec();
        eprintln!(
            "precislide-studio: software fallback exec failed: {}",
            exec_err
        );
    }
    std::process::exit(1);
}

fn main() -> Result<(), slint::PlatformError> {
    let ui = match PrecislideStudio::new() {
        Ok(ui) => ui,
        Err(err) if can_fallback_to_software() => try_reexec_software(&err),
        Err(err) => return Err(err),
    };
    let _ = slint::set_xdg_app_id("precislide-studio");
    let (initial_cfg, initial_raw) = load_config();
    let state = Rc::new(RefCell::new(StudioState {
        cfg: initial_cfg,
        backup_raw: initial_raw,
        countdown: 0,
    }));

    {
        let st = state.borrow();
        ui.set_app_version(env!("CARGO_PKG_VERSION").into());
        sync_globals_to_ui(&ui, &st.cfg, 0.0);
        sync_gestures_to_ui(&ui, &st.cfg);
        ui.set_snapshot_active(has_active_snapshot());
    }

    let (cmd_tx, ev_rx) = spawn_ipc_worker();

    // Non-blocking startup update availability probe
    spawn_update_check(ui.as_weak());

    // Everyday starter preset switcher
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_apply_starter_preset(move |preset| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            s.cfg.gestures = build_preset_gestures(preset.as_str());
            u.set_finger_filter(0);
            sync_gestures_to_ui(&u, &s.cfg);
            u.set_status_banner(SharedString::from(format!(
                "Loaded '{}' starter gestures (click Apply Changes)",
                preset
            )));
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_set_finger_filter(move |_| {
            let Some(u) = ui_weak.upgrade() else { return };
            let s = st.borrow();
            sync_gestures_to_ui(&u, &s.cfg);
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_select_rule(move |orig_idx| {
            let Some(u) = ui_weak.upgrade() else { return };
            u.set_recording_shortcut(false);
            let s = st.borrow();
            sync_selected_rule_fields(&u, &s.cfg, orig_idx as usize);
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_add_gesture_rule(move |fingers, when_app| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            let idx = s.cfg.gestures.len() + 1;
            let new_idx = s.cfg.gestures.len();
            let f = if (1..=5).contains(&fingers) {
                fingers
            } else {
                3
            };
            let app_s = when_app.to_string();
            let mut nr = new_rule(
                &format!("gesture_{}", idx),
                f,
                "swipe",
                "up_down",
                "slider",
                if app_s.is_empty() {
                    "vol"
                } else {
                    "app_vol:focused"
                },
            )
            .with_zone(if f == 1 { "right_edge" } else { "full" });
            nr.when_app = app_s;
            s.cfg.gestures.push(nr);
            u.set_selected_rule(new_idx as i32);
            sync_gestures_to_ui(&u, &s.cfg);
            u.set_status_banner("Added new gesture rule (click Apply Changes)".into());
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_delete_selected_rule(move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            let idx = u.get_selected_rule() as usize;
            if idx < s.cfg.gestures.len() {
                s.cfg.gestures.remove(idx);
                if !s.cfg.gestures.is_empty() {
                    let next = idx.min(s.cfg.gestures.len() - 1);
                    u.set_selected_rule(next as i32);
                }
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Deleted gesture rule (click Apply Changes)".into());
            }
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_toggle_rule_enabled(move |orig_idx, val| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            if let Some(r) = s.cfg.gestures.get_mut(orig_idx as usize) {
                r.enabled = val;
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Modified (click Apply Changes)".into());
            }
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_update_rule_field(move |orig_idx, field, val| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            if let Some(r) = s.cfg.gestures.get_mut(orig_idx as usize) {
                let v = val.to_string();
                match field.as_str() {
                    "fingers" => {
                        let f: i32 = v.parse().unwrap_or(4);
                        r.fingers = f.clamp(1, 5);
                        if r.fingers == 1 && (r.zone == "full" || r.zone == "center") {
                            r.zone = "right_edge".into();
                        }
                    }
                    "type" => {
                        r.gtype = v;
                        if r.gtype == "tap"
                            || r.gtype == "double_tap"
                            || r.gtype == "triple_tap"
                            || r.gtype == "click"
                            || r.gtype == "hold"
                        {
                            r.direction = "any".into();
                        } else if r.gtype == "pinch"
                            && !matches!(r.direction.as_str(), "in_out" | "in" | "out")
                        {
                            r.direction = "in_out".into();
                        } else if r.gtype == "rotate"
                            && !matches!(r.direction.as_str(), "cw_ccw" | "cw" | "ccw")
                        {
                            r.direction = "cw_ccw".into();
                        } else if r.gtype == "swipe"
                            && matches!(
                                r.direction.as_str(),
                                "in_out" | "in" | "out" | "cw_ccw" | "cw" | "ccw"
                            )
                        {
                            r.direction = "up_down".into();
                        }
                    }
                    "direction" => r.direction = v,
                    "zone" => r.zone = v,
                    "action" => {
                        r.action = v.clone();
                        if v == "mpris"
                            && r.target != "Next"
                            && r.target != "Previous"
                            && r.target != "Stop"
                        {
                            r.target = "PlayPause".into();
                        } else if v == "mouse_btn" && !r.target.starts_with("BTN_") {
                            r.target = "BTN_MIDDLE".into();
                        } else if v == "key" && r.keys_csv.is_empty() {
                            r.keys_csv = "SUPER".into();
                        } else if v == "slider"
                            && (r.target.is_empty()
                                || r.target == "PlayPause"
                                || r.target.starts_with("BTN_"))
                        {
                            r.target = "vol".into();
                        }
                    }
                    "target" => r.target = v,
                    "keys_csv" => r.keys_csv = v.to_uppercase(),
                    "record_key" => r.keys_csv = normalize_recorded_key(&v),
                    "invert" => r.invert = v == "true",
                    "osd_silent" => r.osd_silent = v == "true",
                    "when_app" => r.when_app = v,
                    _ => {}
                }
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Modified (click Apply Changes)".into());
            }
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_global_setting_changed(move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            s.cfg.mode = u.get_engine_mode().to_string();
            s.cfg.osd_backend_pref = u.get_osd_backend_pref().to_string();
            s.cfg.natural_scroll = u.get_natural_scroll();
            s.cfg.allow_two_finger = u.get_allow_two_finger();
            s.cfg.allow_edge_gestures = u.get_allow_edge_gestures();
            s.cfg.rearm_after_zero = u.get_rearm_after_zero();
            s.cfg.ignore_when_locked = u.get_ignore_when_locked();
            u.set_status_banner("Settings modified (click Apply Changes)".into());
        });
    }

    {
        let tx = cmd_tx.clone();
        let ui_weak = ui.as_weak();
        ui.on_toggle_dry_run(move |enabled| {
            let want_telem = ui_weak
                .upgrade()
                .map(|u| {
                    u.get_active_tab() == 2
                        || (u.get_active_tab() == 3 && u.get_calibration_expanded())
                })
                .unwrap_or(true);
            let _ = tx.send(StudioCmd::SetSubscribe {
                telemetry: want_telem,
                dry_run: enabled,
            });
            if let Some(u) = ui_weak.upgrade() {
                u.set_status_banner(if enabled {
                    "Dry-Run Sandbox Active (live changes paused)".into()
                } else {
                    "Live Mode".into()
                });
            }
        });
    }

    // Last-resort curve tuning handlers
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_curve_param_changed(move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            s.cfg.curve.shape = u.get_curve_shape().to_string();
            s.cfg.curve.filter = u.get_filter_mode().to_string();
            s.cfg.curve.v_low = u.get_v_low() as f64;
            s.cfg.curve.v_high = (u.get_v_high() as f64).max(s.cfg.curve.v_low + 0.15);
            s.cfg.curve.gain_min = u.get_gain_min() as f64;
            s.cfg.curve.gain_max = (u.get_gain_max() as f64).max(s.cfg.curve.gain_min);
            s.cfg.curve.exponent = u.get_exponent() as f64;
            let lv = u.get_live_vel() as f64;
            sync_globals_to_ui(&u, &s.cfg, lv);
            u.set_status_banner("Calibration tuned (click Apply Changes)".into());
        });
    }

    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_apply_feel_preset(move |name| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            match name.as_str() {
                "macos" => {
                    s.cfg.curve.filter = "one_euro".into();
                    s.cfg.curve.shape = "smoothstep".into();
                    s.cfg.curve.v_low = 0.25;
                    s.cfg.curve.v_high = 2.50;
                    s.cfg.curve.gain_min = 0.55;
                    s.cfg.curve.gain_max = 2.65;
                }
                "win11" => {
                    s.cfg.curve.filter = "none".into();
                    s.cfg.curve.shape = "linear".into();
                    s.cfg.curve.v_low = 0.15;
                    s.cfg.curve.v_high = 2.00;
                    s.cfg.curve.gain_min = 0.80;
                    s.cfg.curve.gain_max = 2.85;
                }
                "studio" => {
                    s.cfg.curve.filter = "none".into();
                    s.cfg.curve.shape = "exponential".into();
                    s.cfg.curve.exponent = 2.40;
                    s.cfg.curve.v_low = 0.20;
                    s.cfg.curve.v_high = 2.40;
                    s.cfg.curve.gain_min = 0.35;
                    s.cfg.curve.gain_max = 3.60;
                }
                _ => {
                    s.cfg.curve.filter = "none".into();
                    s.cfg.curve.shape = "smoothstep".into();
                    s.cfg.curve.v_low = 0.20;
                    s.cfg.curve.v_high = 2.20;
                    s.cfg.curve.gain_min = 0.65;
                    s.cfg.curve.gain_max = 3.20;
                }
            }
            let lv = u.get_live_vel() as f64;
            sync_globals_to_ui(&u, &s.cfg, lv);
            u.set_status_banner("Calibration profile loaded (click Apply Changes)".into());
        });
    }

    // Apply / Confirm / Revert / Reload
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        let tx = cmd_tx.clone();
        ui.on_apply_with_guard(move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let (_, prev_raw) = load_config();
            let mut s = st.borrow_mut();
            s.backup_raw = prev_raw;
            match save_config_atomic(&s.cfg) {
                Ok(()) => {
                    s.countdown = 15;
                    u.set_revert_countdown_sec(15);
                    u.set_status_banner(
                        "Applied! Click Keep within 15s (auto-reverts otherwise)".into(),
                    );
                    let _ = tx.send(StudioCmd::Reload);
                }
                Err(e) => {
                    u.set_status_banner(SharedString::from(format!("Save failed: {}", e)));
                }
            }
        });
    }
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_confirm_keep_config(move || {
            let mut s = st.borrow_mut();
            s.countdown = 0;
            let (_, latest) = load_config();
            s.backup_raw = latest;
            if let Some(u) = ui_weak.upgrade() {
                u.set_revert_countdown_sec(0);
                u.set_status_banner("Changes saved & active".into());
            }
        });
    }
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        let tx = cmd_tx.clone();
        ui.on_revert_now(move || {
            let mut s = st.borrow_mut();
            s.countdown = 0;
            let _ = restore_raw_config(s.backup_raw.as_deref());
            let (restored, raw) = load_config();
            s.cfg = restored;
            s.backup_raw = raw;
            let _ = tx.send(StudioCmd::Reload);
            if let Some(u) = ui_weak.upgrade() {
                u.set_revert_countdown_sec(0);
                sync_globals_to_ui(&u, &s.cfg, 0.0);
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Reverted to previous configuration".into());
            }
        });
    }
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        let tx = cmd_tx.clone();
        ui.on_reload_from_disk(move || {
            let (fresh, raw) = load_config();
            let mut s = st.borrow_mut();
            s.cfg = fresh;
            s.backup_raw = raw;
            s.countdown = 0;
            let _ = tx.send(StudioCmd::Reload);
            if let Some(u) = ui_weak.upgrade() {
                u.set_revert_countdown_sec(0);
                sync_globals_to_ui(&u, &s.cfg, 0.0);
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Reloaded config.toml".into());
            }
        });
    }

    {
        let tx = cmd_tx.clone();
        ui.on_refresh_targets(move || {
            let _ = tx.send(StudioCmd::ProbeTargets);
        });
    }

    // Lifecycle & update actions
    {
        let ui_weak = ui.as_weak();
        ui.on_service_action(move |action| {
            let act = action.to_string();
            let ui_w = ui_weak.clone();
            if let Some(u) = ui_weak.upgrade() {
                u.set_status_banner(SharedString::from(format!("Running '{}'...", act)));
            }
            thread::spawn(move || {
                let mut latest_found = String::new();
                let mut upd_avail = false;
                let res_msg = match act.as_str() {
                    "check_update" => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(setup).args(["update", "--check"]).output() {
                                Ok(o) => {
                                    let text = String::from_utf8_lossy(&o.stdout);
                                    for tok in text.split_whitespace() {
                                        if let Some(v) = tok.strip_prefix("latest=") {
                                            latest_found = v.to_string();
                                        } else if let Some(a) =
                                            tok.strip_prefix("update_available=")
                                        {
                                            upd_avail = a == "true";
                                        }
                                    }
                                    if upd_avail {
                                        format!(
                                            "Update {} available — click Install Update",
                                            latest_found
                                        )
                                    } else {
                                        format!(
                                            "Up to date (latest: {})",
                                            if latest_found.is_empty() {
                                                "offline"
                                            } else {
                                                &latest_found
                                            }
                                        )
                                    }
                                }
                                Err(e) => format!("Update check error: {}", e),
                            }
                        } else {
                            "Install precislide first ('precislide install') to check updates"
                                .into()
                        }
                    }
                    "update" => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(setup).arg("update").output() {
                                Ok(o) if o.status.success() => {
                                    "Updated cleanly! Reopen Studio to refresh binary.".into()
                                }
                                Ok(o) => {
                                    let err = String::from_utf8_lossy(&o.stderr).trim().to_string();
                                    let out = String::from_utf8_lossy(&o.stdout).trim().to_string();
                                    let msg = if !err.is_empty() { err } else { out };
                                    if msg.is_empty() {
                                        "Update unavailable or failed".into()
                                    } else {
                                        msg
                                    }
                                }
                                Err(e) => format!("Update error: {}", e),
                            }
                        } else {
                            "precislide-setup not found".into()
                        }
                    }
                    "revert" => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(setup).arg("revert").output() {
                                Ok(o) if o.status.success() => {
                                    "Reverted to original setup cleanly".into()
                                }
                                Ok(o) => format!(
                                    "Revert failed: {}",
                                    String::from_utf8_lossy(&o.stderr).trim()
                                ),
                                Err(e) => format!("Revert error: {}", e),
                            }
                        } else {
                            let _ = Command::new("systemctl")
                                .args(["--user", "stop", "precislided.service"])
                                .status();
                            "Stopped precislided.service".into()
                        }
                    }
                    "uninstall" | "uninstall_purge" => {
                        if let Some(setup) = find_setup_bin() {
                            let mut cmd = Command::new(setup);
                            cmd.arg("uninstall");
                            if act == "uninstall_purge" {
                                cmd.arg("--purge");
                            }
                            match cmd.output() {
                                Ok(o) if o.status.success() => {
                                    "Uninstalled precislide cleanly".into()
                                }
                                Ok(o) => format!(
                                    "Uninstall error: {}",
                                    String::from_utf8_lossy(&o.stderr).trim()
                                ),
                                Err(e) => format!("Uninstall error: {}", e),
                            }
                        } else {
                            let _ = Command::new("systemctl")
                                .args(["--user", "disable", "--now", "precislided.service"])
                                .status();
                            "Disabled precislided.service".into()
                        }
                    }
                    _ => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(&setup).arg("install").output() {
                                Ok(o) if o.status.success() => {
                                    "precislided engine activated!".into()
                                }
                                Ok(o) => {
                                    let st = Command::new("systemctl")
                                        .args(["--user", "enable", "--now", "precislided.service"])
                                        .status();
                                    if st.map(|s| s.success()).unwrap_or(false) {
                                        "Started precislided systemd user service".into()
                                    } else {
                                        let err = String::from_utf8_lossy(&o.stderr).trim().to_string();
                                        if err.is_empty() {
                                            "Could not start precislided automatically; check 'precislide doctor'".into()
                                        } else {
                                            format!("Engine start note: {}", err)
                                        }
                                    }
                                }
                                Err(e) => format!("Engine start error: {}", e),
                            }
                        } else {
                            let st = Command::new("systemctl")
                                .args(["--user", "enable", "--now", "precislided.service"])
                                .status();
                            if st.map(|s| s.success()).unwrap_or(false) {
                                "Started precislided systemd user service".into()
                            } else {
                                "Enable precislided.service manually cleanly (see 'precislide --help')".into()
                            }
                        }
                    }
                };
                let snap = has_active_snapshot();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(u) = ui_w.upgrade() {
                        u.set_snapshot_active(snap);
                        if !latest_found.is_empty() {
                            u.set_latest_version(latest_found.into());
                            u.set_update_available(upd_avail);
                        }
                        u.set_status_banner(res_msg.into());
                    }
                });
            });
        });
    }

    // 16ms Telemetry Drain + on-demand telemetry toggle
    let poll_timer = Timer::default();
    let prev_telem = Rc::new(RefCell::new(false));
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        let tx = cmd_tx.clone();
        let prev_t = prev_telem.clone();
        poll_timer.start(TimerMode::Repeated, Duration::from_millis(16), move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let want_telem = u.get_active_tab() == 2
                || (u.get_active_tab() == 3 && u.get_calibration_expanded());
            if want_telem != *prev_t.borrow() {
                *prev_t.borrow_mut() = want_telem;
                let _ = tx.send(StudioCmd::SetSubscribe {
                    telemetry: want_telem,
                    dry_run: u.get_dry_run(),
                });
            }
            let mut last_frame = None;

            while let Ok(ev) = ev_rx.try_recv() {
                match ev {
                    DaemonEvent::Connected(c) => {
                        u.set_daemon_connected(c);
                        if !c {
                            u.set_daemon_version("offline".into());
                        }
                    }
                    DaemonEvent::Hello(h) => {
                        u.set_daemon_version(h.version.into());
                        u.set_daemon_mode(h.mode.into());
                        u.set_audio_backend(h.audio.into());
                        u.set_bright_backend(h.bright.into());
                        u.set_bright_ext_backend(h.bright_ext.into());
                        u.set_kbd_backend(h.kbd_bright.into());
                        u.set_osd_backend(h.osd.into());
                        u.set_touchpad_count(h.touchpads);
                        u.set_uinput_ready(h.uinput);
                        u.set_peer_count(h.peers);
                    }
                    DaemonEvent::Targets(t) => {
                        u.set_focus_app(t.focus.app.into());
                        u.set_mpris_players(t.mpris.into());
                        if let Some(first_pad) = t.touchpads.first() {
                            u.set_touchpad_name(first_pad.name.clone().into());
                            if first_pad.h_mm > 1.0 && first_pad.w_mm > 1.0 {
                                u.set_pad_aspect((first_pad.w_mm / first_pad.h_mm).clamp(1.1, 2.2));
                            }
                        }
                        let mut chips = Vec::new();
                        for m in t.monitors {
                            chips.push(TargetChip {
                                kind: if m.ext { "DDC/CI" } else { "Display" }.into(),
                                label: m.label.into(),
                                sub: m.id.into(),
                                pct: m.pct,
                            });
                        }
                        for s_ent in t.streams {
                            chips.push(TargetChip {
                                kind: "Audio".into(),
                                label: s_ent.app.into(),
                                sub: format!("pid={} · node={}", s_ent.pid, s_ent.id).into(),
                                pct: s_ent.pct,
                            });
                        }
                        if t.kbd_backlight != "none" && !t.kbd_backlight.is_empty() {
                            chips.push(TargetChip {
                                kind: "Keyboard".into(),
                                label: t.kbd_backlight.into(),
                                sub: "Keyboard Backlight".into(),
                                pct: -1,
                            });
                        }
                        for tp in t.touchpads {
                            chips.push(TargetChip {
                                kind: if tp.bt != 0 { "BT Pad" } else { "Touchpad" }.into(),
                                label: tp.name.into(),
                                sub: format!("{} · {:.0}x{:.0} mm", tp.path, tp.w_mm, tp.h_mm)
                                    .into(),
                                pct: -1,
                            });
                        }
                        u.set_discovered_targets(ModelRc::new(VecModel::from(chips)));
                    }
                    DaemonEvent::Frame(fr) => {
                        last_frame = Some(fr);
                    }
                    DaemonEvent::Reloaded => {
                        u.set_status_banner("Daemon reloaded config".into());
                    }
                }
            }

            if let Some(fr) = last_frame {
                let w = fr.w.max(1.0);
                let h = fr.h.max(1.0);
                u.set_pad_aspect(w / h);
                u.set_live_fingers(fr.fingers);
                u.set_centroid_x((fr.cx / w).clamp(0.0, 1.0));
                u.set_centroid_y((fr.cy / h).clamp(0.0, 1.0));
                u.set_live_vel(fr.vel);
                u.set_live_pct(fr.pct);
                u.set_live_target(fr.target.into());
                u.set_live_rule(fr.rule.into());
                u.set_live_active(fr.active != 0);

                let pts: Vec<TouchPoint> = fr
                    .pts
                    .into_iter()
                    .map(|p| TouchPoint {
                        x_norm: (p[0] / w).clamp(0.0, 1.0),
                        y_norm: (p[1] / h).clamp(0.0, 1.0),
                    })
                    .collect();
                u.set_live_points(ModelRc::new(VecModel::from(pts)));

                let s = st.borrow();
                let (mx, my, gain) = velocity_to_xy(&s.cfg.curve, fr.vel as f64, 440.0, 220.0);
                u.set_marker_x_norm((mx / 440.0) as f32);
                u.set_marker_y_norm((my / 220.0) as f32);
                u.set_live_gain(gain as f32);
            }
        });
    }

    // 15s auto-revert safety guard countdown
    let guard_timer = Timer::default();
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        let tx = cmd_tx.clone();
        guard_timer.start(TimerMode::Repeated, Duration::from_secs(1), move || {
            let mut s = st.borrow_mut();
            if s.countdown > 0 {
                s.countdown -= 1;
                let left = s.countdown;
                if let Some(u) = ui_weak.upgrade() {
                    u.set_revert_countdown_sec(left);
                    if left == 0 {
                        let _ = restore_raw_config(s.backup_raw.as_deref());
                        let (restored, raw) = load_config();
                        s.cfg = restored;
                        s.backup_raw = raw;
                        let _ = tx.send(StudioCmd::Reload);
                        sync_globals_to_ui(&u, &s.cfg, 0.0);
                        sync_gestures_to_ui(&u, &s.cfg);
                        u.set_status_banner("15s guard expired — auto-reverted safely".into());
                    }
                }
            }
        });
    }

    // Periodically refresh focus & targets on Per-App / System tabs
    let target_timer = Timer::default();
    {
        let ui_weak = ui.as_weak();
        let tx = cmd_tx.clone();
        target_timer.start(
            TimerMode::Repeated,
            Duration::from_millis(1500),
            move || {
                if let Some(u) = ui_weak.upgrade() {
                    let tab = u.get_active_tab();
                    if tab == 1 || tab == 3 {
                        let _ = tx.send(StudioCmd::ProbeTargets);
                    }
                    if tab == 3 {
                        u.set_snapshot_active(has_active_snapshot());
                    }
                }
            },
        );
    }

    if let Err(err) = ui.run() {
        if can_fallback_to_software() {
            try_reexec_software(&err);
        }
        return Err(err);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn summaries_and_key_recorder_human_readable() {
        let mut r = new_rule("t1", 4, "swipe", "up_down", "slider", "vol");
        assert_eq!(gesture_summary(&r), "4-Finger Vertical Swipe");
        assert_eq!(action_summary(&r), "Master Volume (Continuous)");

        r.fingers = 1;
        r.zone = "right_edge".into();
        assert_eq!(gesture_summary(&r), "1-Finger Right Edge Slide");

        r.fingers = 3;
        r.gtype = "double_tap".into();
        r.zone = "full".into();
        assert_eq!(gesture_summary(&r), "3-Finger Double Tap");

        assert_eq!(normalize_recorded_key("CTRL+ALT+\u{f702}"), "CTRL+ALT+LEFT");
        assert_eq!(normalize_recorded_key("CTRL+."), "CTRL+DOT");
        assert_eq!(normalize_recorded_key("ALT+\u{0009}"), "ALT+TAB");
    }
}
