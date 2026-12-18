use crate::curve_math::CurveParams;
use std::env;
use std::fs;
use std::path::PathBuf;
use toml::map::Map;
use toml::Value;

#[derive(Clone, Debug)]
pub struct GestureRuleItem {
    pub id: String,
    pub enabled: bool,
    pub gtype: String, // swipe | tap | double_tap | triple_tap | hold | tap_hold | click | pinch | rotate
    pub fingers: i32,  // 1..5
    pub direction: String, // any | up_down | left_right | up | down | left | right | in_out | in | out | cw_ccw | cw | ccw
    pub zone: String, // full | center | left_edge | right_edge | top_edge | bottom_edge | *_corner
    pub action: String, // slider | key | mpris | mouse_btn | rel_scroll | key_hold | exec
    pub target: String, // slider target / mpris method / BTN_MIDDLE / scroll_v / zoom / command
    pub keys_csv: String, // e.g. "SUPER+LEFT" for key action
    pub when_app: String,
    pub invert: bool,
    pub osd_silent: bool,
    raw_table: Option<Map<String, Value>>,
}

#[derive(Clone, Debug)]
pub struct StudioConfig {
    pub mode: String, // auto | standalone | hybrid | ipc_only
    pub rearm_after_zero: bool,
    pub natural_scroll: bool,
    pub allow_two_finger: bool,
    pub allow_edge_gestures: bool,
    pub allow_cursor_passthrough: bool,
    pub edge_guard_mm: f64,
    pub typing_guard_ms: i32,
    pub ignore_when_locked: bool,
    pub max_volume_pct: i32,
    pub min_brightness_pct: i32,
    pub bright_dbus_max_hz: i32,
    pub osd_backend_pref: String,
    pub curve: CurveParams,
    pub gestures: Vec<GestureRuleItem>,
    raw_doc: Value,
}

impl Default for StudioConfig {
    fn default() -> Self {
        Self {
            mode: "auto".into(),
            rearm_after_zero: true,
            natural_scroll: false,
            allow_two_finger: true,
            allow_edge_gestures: true,
            allow_cursor_passthrough: false,
            edge_guard_mm: 5.0,
            typing_guard_ms: 250,
            ignore_when_locked: true,
            max_volume_pct: 100,
            min_brightness_pct: 0,
            bright_dbus_max_hz: 0,
            osd_backend_pref: "auto".into(),
            curve: CurveParams::default(),
            gestures: build_preset_gestures("essentials"),
            raw_doc: Value::Table(Map::new()),
        }
    }
}

impl GestureRuleItem {
    pub fn new(
        id: &str,
        fingers: i32,
        gtype: &str,
        direction: &str,
        action: &str,
        target: &str,
    ) -> Self {
        Self {
            id: id.into(),
            enabled: true,
            gtype: gtype.into(),
            fingers,
            direction: direction.into(),
            zone: "full".into(),
            action: action.into(),
            target: target.into(),
            keys_csv: String::new(),
            when_app: String::new(),
            invert: false,
            osd_silent: false,
            raw_table: None,
        }
    }

    pub fn with_zone(mut self, zone: &str) -> Self {
        self.zone = zone.into();
        self
    }

    pub fn with_keys(mut self, keys_csv: &str) -> Self {
        self.keys_csv = keys_csv.into();
        self
    }
}

pub fn new_rule(
    id: &str,
    fingers: i32,
    gtype: &str,
    direction: &str,
    action: &str,
    target: &str,
) -> GestureRuleItem {
    GestureRuleItem::new(id, fingers, gtype, direction, action, target)
}

pub fn build_preset_gestures(preset: &str) -> Vec<GestureRuleItem> {
    match preset {
        "macos" => vec![
            new_rule("ws_prev_3f", 3, "swipe", "right", "key", "").with_keys("CTRL+ALT+LEFT"),
            new_rule("ws_next_3f", 3, "swipe", "left", "key", "").with_keys("CTRL+ALT+RIGHT"),
            new_rule("overview_3f", 3, "swipe", "up", "key", "").with_keys("SUPER"),
            new_rule("vol_4f", 4, "swipe", "up_down", "slider", "vol"),
            new_rule("bright_4f", 4, "swipe", "left_right", "slider", "bright"),
            new_rule("media_4f_tap", 4, "tap", "any", "mpris", "PlayPause"),
            new_rule("pinch_zoom_2f", 2, "pinch", "in_out", "slider", "zoom"),
            new_rule("mid_click_3f", 3, "tap", "any", "mouse_btn", "BTN_MIDDLE"),
        ],
        "media_dev" => vec![
            new_rule(
                "app_vol_4f",
                4,
                "swipe",
                "up_down",
                "slider",
                "app_vol:focused",
            ),
            new_rule(
                "scrub_4f",
                4,
                "swipe",
                "left_right",
                "slider",
                "media_scrub",
            ),
            new_rule("back_3f", 3, "swipe", "right", "key", "").with_keys("ALT+LEFT"),
            new_rule("fwd_3f", 3, "swipe", "left", "key", "").with_keys("ALT+RIGHT"),
            new_rule("mid_click_3f", 3, "tap", "any", "mouse_btn", "BTN_MIDDLE"),
            new_rule("vol_right_edge", 1, "swipe", "up_down", "slider", "vol")
                .with_zone("right_edge"),
            new_rule(
                "bright_left_edge",
                1,
                "swipe",
                "up_down",
                "slider",
                "bright",
            )
            .with_zone("left_edge"),
            new_rule("play_4f_hold", 4, "hold", "any", "mpris", "PlayPause"),
        ],
        "minimal" => vec![
            new_rule("vol_4f_default", 4, "swipe", "up_down", "slider", "vol"),
            new_rule(
                "bright_4f_default",
                4,
                "swipe",
                "left_right",
                "slider",
                "bright",
            ),
            new_rule(
                "media_4f_tap_default",
                4,
                "tap",
                "any",
                "mpris",
                "PlayPause",
            ),
        ],
        "gnome" => vec![
            new_rule("vol_4f_default", 4, "swipe", "up_down", "slider", "vol"),
            new_rule(
                "bright_4f_default",
                4,
                "swipe",
                "left_right",
                "slider",
                "bright",
            ),
            new_rule(
                "media_4f_tap_default",
                4,
                "tap",
                "any",
                "mpris",
                "PlayPause",
            ),
            new_rule("play_4f_hold", 4, "hold", "any", "mpris", "PlayPause"),
            new_rule("mid_click_3f", 3, "tap", "any", "mouse_btn", "BTN_MIDDLE"),
            new_rule("pinch_zoom_2f", 2, "pinch", "in_out", "slider", "zoom"),
            new_rule("bright_edge_1f", 1, "swipe", "up_down", "slider", "bright")
                .with_zone("right_edge"),
        ],
        _ => vec![
            new_rule("vol_4f_default", 4, "swipe", "up_down", "slider", "vol"),
            new_rule(
                "bright_4f_default",
                4,
                "swipe",
                "left_right",
                "slider",
                "bright",
            ),
            new_rule(
                "media_4f_tap_default",
                4,
                "tap",
                "any",
                "mpris",
                "PlayPause",
            ),
            new_rule("ws_next_3f", 3, "swipe", "left", "key", "").with_keys("CTRL+ALT+RIGHT"),
            new_rule("ws_prev_3f", 3, "swipe", "right", "key", "").with_keys("CTRL+ALT+LEFT"),
            new_rule("overview_3f", 3, "swipe", "up", "key", "").with_keys("SUPER"),
            new_rule("mid_click_3f", 3, "tap", "any", "mouse_btn", "BTN_MIDDLE"),
            new_rule("pinch_zoom_2f", 2, "pinch", "in_out", "slider", "zoom"),
            new_rule("bright_edge_1f", 1, "swipe", "up_down", "slider", "bright")
                .with_zone("right_edge"),
        ],
    }
}

pub fn has_gnome_3f_overlap(cfg: &StudioConfig) -> bool {
    let de = env::var("XDG_CURRENT_DESKTOP").unwrap_or_default();
    if !de.contains("GNOME") || cfg.mode == "ipc_only" {
        return false;
    }
    cfg.gestures
        .iter()
        .any(|g| g.enabled && g.fingers == 3 && g.gtype == "swipe")
}

pub fn config_path() -> PathBuf {
    if let Ok(xdg) = env::var("XDG_CONFIG_HOME") {
        if !xdg.is_empty() {
            return PathBuf::from(xdg).join("precislide").join("config.toml");
        }
    }
    let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    PathBuf::from(home)
        .join(".config")
        .join("precislide")
        .join("config.toml")
}

fn get_str(t: &Map<String, Value>, k: &str, def: &str) -> String {
    t.get(k)
        .and_then(|v| v.as_str())
        .map(|s| s.to_string())
        .unwrap_or_else(|| def.to_string())
}

fn get_f64(t: &Map<String, Value>, k: &str, def: f64) -> f64 {
    t.get(k)
        .and_then(|v| v.as_float().or_else(|| v.as_integer().map(|i| i as f64)))
        .unwrap_or(def)
}

fn get_i32(t: &Map<String, Value>, k: &str, def: i32) -> i32 {
    t.get(k)
        .and_then(|v| v.as_integer().map(|i| i as i32))
        .unwrap_or(def)
}

fn get_bool(t: &Map<String, Value>, k: &str, def: bool) -> bool {
    t.get(k).and_then(|v| v.as_bool()).unwrap_or(def)
}

fn keys_array_to_csv(t: &Map<String, Value>, k: &str) -> String {
    t.get(k)
        .and_then(|v| v.as_array())
        .map(|arr| {
            arr.iter()
                .filter_map(|x| x.as_str())
                .collect::<Vec<_>>()
                .join("+")
        })
        .unwrap_or_default()
}

pub fn load_config() -> (StudioConfig, Option<String>) {
    let path = config_path();
    let raw = fs::read_to_string(&path).ok();
    let mut cfg = StudioConfig::default();

    let Some(ref text) = raw else {
        return (cfg, None);
    };

    let Ok(val) = toml::from_str::<Value>(text) else {
        return (cfg, raw);
    };
    cfg.raw_doc = val.clone();

    if let Some(root) = val.as_table() {
        let gsec = root
            .get("general")
            .and_then(|v| v.as_table())
            .unwrap_or(root);
        cfg.mode = get_str(gsec, "mode", "auto");
        cfg.rearm_after_zero = get_bool(gsec, "rearm_after_zero", true);
        cfg.natural_scroll = get_bool(gsec, "natural_scroll", false);
        cfg.allow_two_finger = get_bool(gsec, "allow_two_finger", false);
        cfg.allow_edge_gestures = get_bool(gsec, "allow_edge_gestures", true);
        cfg.allow_cursor_passthrough = get_bool(gsec, "allow_cursor_passthrough", false);
        cfg.edge_guard_mm = get_f64(gsec, "edge_guard_mm", 5.0);
        cfg.typing_guard_ms = get_i32(gsec, "typing_guard_ms", 250);
        cfg.ignore_when_locked = get_bool(gsec, "ignore_when_locked", true);
        cfg.max_volume_pct = get_i32(gsec, "max_volume_pct", 100);

        if let Some(crv) = root.get("curve").and_then(|v| v.as_table()) {
            let s = get_str(crv, "shape", "");
            cfg.curve.shape = if s.is_empty() {
                get_str(crv, "curve_type", "smoothstep")
            } else {
                s
            };
            cfg.curve.units_mode = get_str(crv, "mode", "auto");
            cfg.curve.ref_span_mm = get_f64(crv, "ref_span_mm", 75.0);
            cfg.curve.v_low = get_f64(crv, "v_low", 0.20);
            cfg.curve.v_high = get_f64(crv, "v_high", 2.20);
            cfg.curve.gain_min = get_f64(crv, "gain_min", 0.65);
            cfg.curve.gain_max = get_f64(crv, "gain_max", 3.20);
            cfg.curve.exponent = get_f64(crv, "exponent", 2.0);
        }
        if let Some(sm) = root.get("smoothness").and_then(|v| v.as_table()) {
            cfg.curve.filter = get_str(sm, "filter", "none");
            cfg.curve.audio_scale = get_str(sm, "audio_scale", "linear");
            cfg.curve.bright_scale = get_str(sm, "bright_scale", "linear");
            cfg.min_brightness_pct = get_i32(sm, "min_brightness_pct", 0);
            cfg.bright_dbus_max_hz = get_i32(sm, "bright_dbus_max_hz", 0);
        }
        if let Some(bk) = root.get("backends").and_then(|v| v.as_table()) {
            cfg.osd_backend_pref = get_str(bk, "osd", "auto");
        }
        if let Some(arr) = root.get("gesture").and_then(|v| v.as_array()) {
            let mut rules = Vec::new();
            for (idx, item) in arr.iter().enumerate() {
                if let Some(t) = item.as_table() {
                    let when_app = t
                        .get("when")
                        .and_then(|w| w.as_table())
                        .map(|w| get_str(w, "app", ""))
                        .unwrap_or_default();
                    let action = get_str(t, "action", "slider");
                    let keys_csv = keys_array_to_csv(t, "keys");
                    let target = if action == "exec" {
                        let cmd = get_str(t, "command", "");
                        if cmd.is_empty() {
                            get_str(t, "target", "")
                        } else {
                            cmd
                        }
                    } else if action == "mouse_btn" && !keys_csv.is_empty() {
                        keys_csv.clone()
                    } else {
                        get_str(
                            t,
                            "target",
                            if action == "mpris" {
                                "PlayPause"
                            } else {
                                "vol"
                            },
                        )
                    };
                    rules.push(GestureRuleItem {
                        id: get_str(t, "id", &format!("rule_{}", idx + 1)),
                        enabled: get_bool(t, "enabled", true),
                        gtype: get_str(t, "type", "swipe"),
                        fingers: get_i32(t, "fingers", 4),
                        direction: get_str(t, "direction", "any"),
                        zone: get_str(t, "zone", "full"),
                        action,
                        target,
                        keys_csv,
                        when_app,
                        invert: get_bool(t, "invert", false),
                        osd_silent: get_bool(t, "osd_silent", false),
                        raw_table: Some(t.clone()),
                    });
                }
            }
            if !rules.is_empty() {
                cfg.gestures = rules;
            }
        }
    }

    (cfg, raw)
}

fn ensure_table<'a>(root: &'a mut Map<String, Value>, key: &str) -> &'a mut Map<String, Value> {
    if !root.get(key).map(|v| v.is_table()).unwrap_or(false) {
        root.insert(key.to_string(), Value::Table(Map::new()));
    }
    root.get_mut(key).unwrap().as_table_mut().unwrap()
}

fn csv_to_toml_keys(csv: &str) -> Vec<Value> {
    csv.split('+')
        .map(|s| s.trim().to_uppercase())
        .filter(|s| !s.is_empty())
        .map(Value::String)
        .collect()
}

pub fn save_config_atomic(cfg: &StudioConfig) -> Result<(), String> {
    let path = config_path();
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }

    let mut root = cfg.raw_doc.as_table().cloned().unwrap_or_else(Map::new);

    // Auto-enable 2-finger support when user configures non-edge 2F rules
    let has_full_2f = cfg
        .gestures
        .iter()
        .any(|g| g.enabled && g.fingers == 2 && (g.zone == "full" || g.zone == "center"));
    let allow_2f = cfg.allow_two_finger || has_full_2f;

    {
        let gen = ensure_table(&mut root, "general");
        gen.insert("mode".into(), Value::String(cfg.mode.clone()));
        gen.insert(
            "rearm_after_zero".into(),
            Value::Boolean(cfg.rearm_after_zero),
        );
        gen.insert("natural_scroll".into(), Value::Boolean(cfg.natural_scroll));
        gen.insert("allow_two_finger".into(), Value::Boolean(allow_2f));
        gen.insert(
            "allow_edge_gestures".into(),
            Value::Boolean(cfg.allow_edge_gestures),
        );
        gen.insert(
            "allow_cursor_passthrough".into(),
            Value::Boolean(cfg.allow_cursor_passthrough),
        );
        gen.insert("edge_guard_mm".into(), Value::Float(cfg.edge_guard_mm));
        gen.insert(
            "typing_guard_ms".into(),
            Value::Integer(cfg.typing_guard_ms as i64),
        );
        gen.insert(
            "ignore_when_locked".into(),
            Value::Boolean(cfg.ignore_when_locked),
        );
        gen.insert(
            "max_volume_pct".into(),
            Value::Integer(cfg.max_volume_pct as i64),
        );
    }
    {
        let crv = ensure_table(&mut root, "curve");
        crv.insert("mode".into(), Value::String(cfg.curve.units_mode.clone()));
        crv.insert("shape".into(), Value::String(cfg.curve.shape.clone()));
        crv.insert("ref_span_mm".into(), Value::Float(cfg.curve.ref_span_mm));
        crv.insert(
            "v_low".into(),
            Value::Float((cfg.curve.v_low * 100.0).round() / 100.0),
        );
        crv.insert(
            "v_high".into(),
            Value::Float((cfg.curve.v_high * 100.0).round() / 100.0),
        );
        crv.insert(
            "gain_min".into(),
            Value::Float((cfg.curve.gain_min * 100.0).round() / 100.0),
        );
        crv.insert(
            "gain_max".into(),
            Value::Float((cfg.curve.gain_max * 100.0).round() / 100.0),
        );
        crv.insert(
            "exponent".into(),
            Value::Float((cfg.curve.exponent * 100.0).round() / 100.0),
        );
    }
    {
        let sm = ensure_table(&mut root, "smoothness");
        sm.insert("filter".into(), Value::String(cfg.curve.filter.clone()));
        sm.insert(
            "audio_scale".into(),
            Value::String(cfg.curve.audio_scale.clone()),
        );
        sm.insert(
            "bright_scale".into(),
            Value::String(cfg.curve.bright_scale.clone()),
        );
        sm.insert(
            "min_brightness_pct".into(),
            Value::Integer(cfg.min_brightness_pct as i64),
        );
        sm.insert(
            "bright_dbus_max_hz".into(),
            Value::Integer(cfg.bright_dbus_max_hz as i64),
        );
    }
    if cfg.osd_backend_pref != "auto" || root.contains_key("backends") {
        let bk = ensure_table(&mut root, "backends");
        bk.insert("osd".into(), Value::String(cfg.osd_backend_pref.clone()));
    }

    let mut garr = Vec::with_capacity(cfg.gestures.len());
    for g in &cfg.gestures {
        // Patch existing raw table in-place so unknown fields (hold, step_pos, when.modifiers, hooks, curves) never vanish!
        let mut t = g.raw_table.clone().unwrap_or_else(Map::new);
        t.insert("id".into(), Value::String(g.id.clone()));
        t.insert("enabled".into(), Value::Boolean(g.enabled));
        t.insert("type".into(), Value::String(g.gtype.clone()));
        t.insert("fingers".into(), Value::Integer(g.fingers as i64));
        t.insert("direction".into(), Value::String(g.direction.clone()));
        t.insert("zone".into(), Value::String(g.zone.clone()));
        t.insert("action".into(), Value::String(g.action.clone()));

        if g.action == "exec" {
            t.remove("target");
            t.remove("keys");
            t.insert("command".into(), Value::String(g.target.clone()));
        } else if g.action == "key" {
            t.remove("command");
            t.remove("target");
            let arr = csv_to_toml_keys(&g.keys_csv);
            if !arr.is_empty() {
                t.insert("keys".into(), Value::Array(arr));
            }
        } else if g.action == "mouse_btn" {
            t.remove("command");
            t.remove("keys");
            let btn = if g.target.is_empty() {
                "BTN_MIDDLE"
            } else {
                g.target.as_str()
            };
            t.insert("target".into(), Value::String(btn.into()));
        } else {
            t.remove("command");
            t.insert("target".into(), Value::String(g.target.clone()));
        }

        if !g.when_app.trim().is_empty() {
            let wm = ensure_table(&mut t, "when");
            wm.insert("app".into(), Value::String(g.when_app.trim().to_string()));
        } else if let Some(Value::Table(wm)) = t.get_mut("when") {
            wm.remove("app");
            if wm.is_empty() {
                t.remove("when");
            }
        }

        if g.invert {
            t.insert("invert".into(), Value::Boolean(true));
        } else {
            t.remove("invert");
        }
        if g.osd_silent {
            t.insert("osd_silent".into(), Value::Boolean(true));
        } else {
            t.remove("osd_silent");
        }
        garr.push(Value::Table(t));
    }
    root.insert("gesture".into(), Value::Array(garr));

    let body = format!(
        "# Generated & managed cleanly by precislide\n{}",
        toml::to_string_pretty(&Value::Table(root)).map_err(|e| e.to_string())?
    );
    let tmp = path.with_extension("toml.tmp");
    fs::write(&tmp, body).map_err(|e| e.to_string())?;
    fs::rename(&tmp, &path).map_err(|e| e.to_string())?;
    Ok(())
}

pub fn restore_raw_config(raw: Option<&str>) -> Result<(), String> {
    let path = config_path();
    match raw {
        Some(text) => {
            if let Some(parent) = path.parent() {
                fs::create_dir_all(parent).map_err(|e| e.to_string())?;
            }
            let tmp = path.with_extension("toml.tmp");
            fs::write(&tmp, text).map_err(|e| e.to_string())?;
            fs::rename(&tmp, &path).map_err(|e| e.to_string())?;
        }
        None => {
            let _ = fs::remove_file(&path);
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lossless_raw_table_preserves_advanced_fields() {
        let raw_toml = r#"
[general]
mode = "auto"

[[gesture]]
id = "custom_hold"
enabled = true
type = "swipe"
fingers = 3
direction = "left_right"
zone = "full"
action = "key_hold"
hold = ["LEFTALT"]
step_pos = ["TAB"]
step_neg = ["LEFTSHIFT", "TAB"]
cooldown_ms = 90
"#;
        let doc: Value = toml::from_str(raw_toml).unwrap();
        let arr = doc
            .as_table()
            .unwrap()
            .get("gesture")
            .unwrap()
            .as_array()
            .unwrap();
        let item_tbl = arr[0].as_table().unwrap().clone();
        let rule = GestureRuleItem {
            id: "custom_hold".into(),
            enabled: false,
            gtype: "swipe".into(),
            fingers: 3,
            direction: "left_right".into(),
            zone: "full".into(),
            action: "key_hold".into(),
            target: "".into(),
            keys_csv: "".into(),
            when_app: "firefox".into(),
            invert: false,
            osd_silent: false,
            raw_table: Some(item_tbl),
        };
        let mut t = rule.raw_table.unwrap();
        t.insert("enabled".into(), Value::Boolean(rule.enabled));
        assert!(t.contains_key("step_pos"));
        assert_eq!(t.get("cooldown_ms").and_then(|v| v.as_integer()), Some(90));
    }

    #[test]
    fn osd_backend_pref_parses_from_backends_table() {
        let raw_toml = r#"
[general]
mode = "standalone"

[backends]
osd = "swayosd"
"#;
        let doc: Value = toml::from_str(raw_toml).unwrap();
        let root = doc.as_table().unwrap();
        let osd = root
            .get("backends")
            .and_then(|v| v.as_table())
            .map(|b| get_str(b, "osd", "auto"))
            .unwrap();
        assert_eq!(osd, "swayosd");
    }

    #[test]
    fn gnome_safe_preset_avoids_three_finger_swipes() {
        let g = build_preset_gestures("gnome");
        assert!(!g.is_empty());
        assert!(!g
            .iter()
            .any(|r| r.enabled && r.fingers == 3 && r.gtype == "swipe"));
    }
}
