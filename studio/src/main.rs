mod config_mgr;
mod curve_math;
mod ipc_client;

use config_mgr::{load_config, restore_raw_config, save_config_atomic, GestureRuleItem, StudioConfig};
use curve_math::{build_curve_svg_path, velocity_to_xy};
use ipc_client::{send_dgram, spawn_ipc_worker, DaemonEvent, StudioCmd};
use slint::{ComponentHandle, Model, ModelRc, SharedString, Timer, TimerMode, VecModel};
use std::cell::RefCell;
use std::env;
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

fn sync_curve_to_ui(ui: &PrecislideStudio, cfg: &StudioConfig, live_vel: f64) {
    ui.set_curve_shape(cfg.curve.shape.clone().into());
    ui.set_units_mode(cfg.curve.units_mode.clone().into());
    ui.set_ref_span_mm(cfg.curve.ref_span_mm as f32);
    ui.set_v_low(cfg.curve.v_low as f32);
    ui.set_v_high(cfg.curve.v_high as f32);
    ui.set_gain_min(cfg.curve.gain_min as f32);
    ui.set_gain_max(cfg.curve.gain_max as f32);
    ui.set_exponent(cfg.curve.exponent as f32);
    ui.set_filter_mode(cfg.curve.filter.clone().into());
    ui.set_audio_scale(cfg.curve.audio_scale.clone().into());
    ui.set_bright_scale(cfg.curve.bright_scale.clone().into());
    ui.set_engine_mode(cfg.mode.clone().into());
    ui.set_rearm_after_zero(cfg.rearm_after_zero);
    ui.set_max_volume_pct(cfg.max_volume_pct);

    ui.set_curve_stroke_svg(build_curve_svg_path(&cfg.curve, 440.0, 220.0, false).into());
    ui.set_curve_fill_svg(build_curve_svg_path(&cfg.curve, 440.0, 220.0, true).into());
    let (mx, my, gain) = velocity_to_xy(&cfg.curve, live_vel, 440.0, 220.0);
    ui.set_marker_x_norm((mx / 440.0) as f32);
    ui.set_marker_y_norm((my / 220.0) as f32);
    ui.set_live_gain(gain as f32);
}

fn sync_gestures_to_ui(ui: &PrecislideStudio, cfg: &StudioConfig) {
    let rows: Vec<GestureRow> = cfg
        .gestures
        .iter()
        .map(|g| GestureRow {
            id: g.id.clone().into(),
            enabled: g.enabled,
            gtype: g.gtype.clone().into(),
            fingers: g.fingers,
            direction: g.direction.clone().into(),
            zone: g.zone.clone().into(),
            action: g.action.clone().into(),
            target: g.target.clone().into(),
            when_app: g.when_app.clone().into(),
        })
        .collect();
    ui.set_gesture_rows(ModelRc::new(VecModel::from(rows)));
}

fn has_active_snapshot() -> bool {
    let state_home = env::var("XDG_STATE_HOME").unwrap_or_else(|_| {
        let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
        format!("{}/.local/state", home)
    });
    PathBuf::from(state_home).join("precislide").join("installed.flag").exists()
}

fn find_setup_bin() -> Option<PathBuf> {
    let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    let candidates = [
        PathBuf::from(&home).join(".local/bin/precislide-setup"),
        PathBuf::from("/usr/local/bin/precislide-setup"),
        PathBuf::from("/usr/bin/precislide-setup"),
    ];
    for c in candidates {
        if c.exists() {
            return Some(c);
        }
    }
    None
}

fn main() -> Result<(), slint::PlatformError> {
    let ui = PrecislideStudio::new()?;
    let (initial_cfg, initial_raw) = load_config();
    let state = Rc::new(RefCell::new(StudioState {
        cfg: initial_cfg,
        backup_raw: initial_raw,
        countdown: 0,
    }));

    {
        let st = state.borrow();
        sync_curve_to_ui(&ui, &st.cfg, 0.0);
        sync_gestures_to_ui(&ui, &st.cfg);
        ui.set_snapshot_active(has_active_snapshot());
    }

    let (cmd_tx, ev_rx) = spawn_ipc_worker();

    // Toggle dry-run sandbox
    {
        let tx = cmd_tx.clone();
        let ui_weak = ui.as_weak();
        ui.on_toggle_dry_run(move |enabled| {
            let _ = tx.send(StudioCmd::SetDryRun(enabled));
            if let Some(u) = ui_weak.upgrade() {
                u.set_status_banner(if enabled {
                    "Dry-Run Sandbox Active (live changes paused)".into()
                } else {
                    "Live Telemetry Mode".into()
                });
            }
        });
    }

    // Curve parameter change -> live preview SVG re-tessellation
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
            s.cfg.curve.audio_scale = u.get_audio_scale().to_string();
            s.cfg.curve.bright_scale = u.get_bright_scale().to_string();
            s.cfg.mode = u.get_engine_mode().to_string();
            s.cfg.rearm_after_zero = u.get_rearm_after_zero();
            let lv = u.get_live_vel() as f64;
            sync_curve_to_ui(&u, &s.cfg, lv);
            u.set_status_banner("Modified (unapplied — click Apply 15s Guard)".into());
        });
    }

    // 1-Click Feel Presets
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_apply_feel_preset(move |name| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            match name.as_str() {
                "og" => {
                    s.cfg.curve.filter = "none".into();
                    s.cfg.curve.shape = "smoothstep".into();
                    s.cfg.curve.v_low = 0.20;
                    s.cfg.curve.v_high = 2.20;
                    s.cfg.curve.gain_min = 0.65;
                    s.cfg.curve.gain_max = 3.20;
                    s.cfg.curve.audio_scale = "linear".into();
                    s.cfg.curve.bright_scale = "linear".into();
                }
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
                    s.cfg.curve.audio_scale = "perceptual".into();
                }
                _ => {}
            }
            let lv = u.get_live_vel() as f64;
            sync_curve_to_ui(&u, &s.cfg, lv);
            u.set_status_banner(SharedString::from(format!("Preset '{}' loaded (unapplied)", name)));
        });
    }

    // Rule Matrix Mutations
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_add_gesture_rule(move || {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            let idx = s.cfg.gestures.len() + 1;
            s.cfg.gestures.push(GestureRuleItem {
                id: format!("custom_rule_{}", idx),
                enabled: true,
                gtype: "swipe".into(),
                fingers: 3,
                direction: "up_down".into(),
                zone: "full".into(),
                action: "slider".into(),
                target: "app_vol:focused".into(),
                when_app: "".into(),
                invert: false,
                osd_silent: false,
            });
            sync_gestures_to_ui(&u, &s.cfg);
            u.set_selected_rule((s.cfg.gestures.len() as i32) - 1);
            u.set_status_banner("Added new rule (unapplied)".into());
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
                sync_gestures_to_ui(&u, &s.cfg);
                if idx > 0 && idx >= s.cfg.gestures.len() {
                    u.set_selected_rule((s.cfg.gestures.len() as i32) - 1);
                }
                u.set_status_banner("Rule removed (unapplied)".into());
            }
        });
    }
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_toggle_rule_enabled(move |idx, val| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            if let Some(r) = s.cfg.gestures.get_mut(idx as usize) {
                r.enabled = val;
                sync_gestures_to_ui(&u, &s.cfg);
            }
        });
    }
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        ui.on_update_rule_field(move |idx, field, val| {
            let Some(u) = ui_weak.upgrade() else { return };
            let mut s = st.borrow_mut();
            if let Some(r) = s.cfg.gestures.get_mut(idx as usize) {
                let v = val.to_string();
                match field.as_str() {
                    "fingers" => r.fingers = v.parse().unwrap_or(4),
                    "type" => r.gtype = v,
                    "direction" => r.direction = v,
                    "target" => {
                        r.action = if v == "PlayPause" { "mpris".into() } else { "slider".into() };
                        r.target = v;
                    }
                    _ => {}
                }
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Rule updated (click Apply 15s Guard to activate)".into());
            }
        });
    }

    // Safety-Guarded Config Apply / Confirm / Auto-Revert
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
                    u.set_status_banner("Config applied — click Confirm Keep within 15s".into());
                    let _ = tx.send(StudioCmd::Reload);
                }
                Err(e) => {
                    u.set_status_banner(SharedString::from(format!("Write failed: {}", e)));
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
                u.set_status_banner("Configuration locked & active".into());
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
                sync_curve_to_ui(&u, &s.cfg, 0.0);
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Reverted cleanly to previous configuration".into());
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
                sync_curve_to_ui(&u, &s.cfg, 0.0);
                sync_gestures_to_ui(&u, &s.cfg);
                u.set_status_banner("Reloaded config from ~/.config/precislide/config.toml".into());
            }
        });
    }
    {
        let tx = cmd_tx.clone();
        ui.on_refresh_targets(move || {
            let _ = tx.send(StudioCmd::ProbeTargets);
        });
    }
    {
        ui.on_quick_test_target(move |cmd| {
            send_dgram(&cmd);
        });
    }
    {
        let ui_weak = ui.as_weak();
        ui.on_service_action(move |action| {
            let act = action.to_string();
            let ui_w = ui_weak.clone();
            if let Some(u) = ui_weak.upgrade() {
                u.set_status_banner(SharedString::from(format!("Running '{}'...", act)));
            }
            thread::spawn(move || {
                let res_msg = match act.as_str() {
                    "revert" => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(setup).arg("revert").output() {
                                Ok(o) if o.status.success() => "Reverted to original setup cleanly".to_string(),
                                Ok(o) => format!("Revert failed: {}", String::from_utf8_lossy(&o.stderr).trim()),
                                Err(e) => format!("Revert error: {}", e),
                            }
                        } else {
                            let _ = Command::new("systemctl").args(["--user", "stop", "precislided.service"]).status();
                            "Stopped precislided.service".to_string()
                        }
                    }
                    _ => {
                        if let Some(setup) = find_setup_bin() {
                            match Command::new(&setup).arg("install").output() {
                                Ok(o) if o.status.success() => "precislided engine activated!".to_string(),
                                _ => {
                                    let _ = Command::new("systemctl").args(["--user", "restart", "precislided.service"]).status();
                                    "Started precislided systemd user service".to_string()
                                }
                            }
                        } else {
                            let _ = Command::new("systemctl").args(["--user", "enable", "--now", "precislided.service"]).status();
                            "Started precislided systemd user service".to_string()
                        }
                    }
                };
                let snap = has_active_snapshot();
                let _ = slint::invoke_from_event_loop(move || {
                    if let Some(u) = ui_w.upgrade() {
                        u.set_snapshot_active(snap);
                        u.set_status_banner(res_msg.into());
                    }
                });
            });
        });
    }

    // 16ms UI Telemetry Poll Timer (~60Hz visual frame drain)
    let poll_timer = Timer::default();
    {
        let ui_weak = ui.as_weak();
        let st = state.clone();
        poll_timer.start(TimerMode::Repeated, Duration::from_millis(16), move || {
            let Some(u) = ui_weak.upgrade() else { return };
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
                        let mut chips = Vec::new();
                        for m in t.monitors {
                            chips.push(TargetChip {
                                kind: if m.ext { "DDC/CI" } else { "PANEL" }.into(),
                                label: m.label.into(),
                                sub: m.id.into(),
                                pct: m.pct,
                            });
                        }
                        for s_ent in t.streams {
                            chips.push(TargetChip {
                                kind: "APP STREAM".into(),
                                label: s_ent.app.into(),
                                sub: format!("pid={} · node={}", s_ent.pid, s_ent.id).into(),
                                pct: s_ent.pct,
                            });
                        }
                        if t.kbd_backlight != "none" && !t.kbd_backlight.is_empty() {
                            chips.push(TargetChip {
                                kind: "KEYBOARD".into(),
                                label: t.kbd_backlight.into(),
                                sub: "target = \"kbd_bright\"".into(),
                                pct: -1,
                            });
                        }
                        for tp in t.touchpads {
                            chips.push(TargetChip {
                                kind: if tp.bt != 0 { "BT PAD" } else { "TOUCHPAD" }.into(),
                                label: tp.name.into(),
                                sub: format!("{} · {:.0}×{:.0} mm", tp.path, tp.w_mm, tp.h_mm).into(),
                                pct: -1,
                            });
                        }
                        u.set_discovered_targets(ModelRc::new(VecModel::from(chips)));
                    }
                    DaemonEvent::Frame(fr) => {
                        last_frame = Some(fr);
                    }
                    DaemonEvent::Reloaded => {
                        u.set_status_banner("Daemon acknowledged live reload".into());
                    }
                }
            }

            if let Some(fr) = last_frame {
                let w = fr.w.max(1.0);
                let h = fr.h.max(1.0);
                u.set_pad_w_mm(fr.w);
                u.set_pad_h_mm(fr.h);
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

    // 1-second timer for 15s Auto-Revert Safety Countdown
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
                        sync_curve_to_ui(&u, &s.cfg, 0.0);
                        sync_gestures_to_ui(&u, &s.cfg);
                        u.set_status_banner("15s safety window expired — auto-reverted cleanly!".into());
                    }
                }
            }
        });
    }

    // Periodically refresh target patchbay (active focus + PipeWire streams) while tab is visible
    let target_timer = Timer::default();
    {
        let ui_weak = ui.as_weak();
        let tx = cmd_tx.clone();
        target_timer.start(TimerMode::Repeated, Duration::from_millis(1500), move || {
            if let Some(u) = ui_weak.upgrade() {
                if u.get_active_tab() == 3 || u.get_active_tab() == 4 {
                    let _ = tx.send(StudioCmd::ProbeTargets);
                }
            }
        });
    }

    // Ensure VecModel import stays live if used dynamically
    let _ = Model::row_count(&VecModel::<GestureRow>::default());

    ui.run()
}
