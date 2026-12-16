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
    pub gtype: String,     // swipe | tap | double_tap | pinch | rotate | hold | click
    pub fingers: i32,
    pub direction: String, // up_down | left_right | up | down | left | right | in | out | cw_ccw | any
    pub zone: String,      // full | center | left_edge | right_edge | top_edge | bottom_edge
    pub action: String,    // slider | mpris | key | key_hold | rel_scroll | exec
    pub target: String,    // vol | bright | mic | app_vol:focused | bright_ext | kbd_bright | media_scrub | PlayPause | cmd...
    pub when_app: String,
    pub invert: bool,
    pub osd_silent: bool,
}

#[derive(Clone, Debug)]
pub struct StudioConfig {
    pub mode: String, // auto | standalone | hybrid | ipc_only
    pub rearm_after_zero: bool,
    pub edge_guard_mm: f64,
    pub typing_guard_ms: i32,
    pub ignore_when_locked: bool,
    pub max_volume_pct: i32,
    pub min_brightness_pct: i32,
    pub bright_dbus_max_hz: i32,
    pub curve: CurveParams,
    pub gestures: Vec<GestureRuleItem>,
    raw_doc: Value,
}

impl Default for StudioConfig {
    fn default() -> Self {
        Self {
            mode: "auto".into(),
            rearm_after_zero: true,
            edge_guard_mm: 5.0,
            typing_guard_ms: 250,
            ignore_when_locked: true,
            max_volume_pct: 100,
            min_brightness_pct: 0,
            bright_dbus_max_hz: 0,
            curve: CurveParams::default(),
            gestures: default_gestures(),
            raw_doc: Value::Table(Map::new()),
        }
    }
}

fn default_gestures() -> Vec<GestureRuleItem> {
    vec![
        GestureRuleItem {
            id: "vol_4f_default".into(),
            enabled: true,
            gtype: "swipe".into(),
            fingers: 4,
            direction: "up_down".into(),
            zone: "full".into(),
            action: "slider".into(),
            target: "vol".into(),
            when_app: "".into(),
            invert: false,
            osd_silent: false,
        },
        GestureRuleItem {
            id: "bright_4f_default".into(),
            enabled: true,
            gtype: "swipe".into(),
            fingers: 4,
            direction: "left_right".into(),
            zone: "full".into(),
            action: "slider".into(),
            target: "bright".into(),
            when_app: "".into(),
            invert: false,
            osd_silent: false,
        },
        GestureRuleItem {
            id: "media_4f_tap_default".into(),
            enabled: true,
            gtype: "tap".into(),
            fingers: 4,
            direction: "any".into(),
            zone: "full".into(),
            action: "mpris".into(),
            target: "PlayPause".into(),
            when_app: "".into(),
            invert: false,
            osd_silent: false,
        },
    ]
}

pub fn config_path() -> PathBuf {
    if let Ok(xdg) = env::var("XDG_CONFIG_HOME") {
        if !xdg.is_empty() {
            return PathBuf::from(xdg).join("precislide").join("config.toml");
        }
    }
    let home = env::var("HOME").unwrap_or_else(|_| "/tmp".into());
    PathBuf::from(home).join(".config").join("precislide").join("config.toml")
}

fn get_str<'a>(t: &'a Map<String, Value>, k: &str, def: &str) -> String {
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
        if let Some(gen) = root.get("general").and_then(|v| v.as_table()) {
            cfg.mode = get_str(gen, "mode", "auto");
            cfg.rearm_after_zero = get_bool(gen, "rearm_after_zero", true);
            cfg.edge_guard_mm = get_f64(gen, "edge_guard_mm", 5.0);
            cfg.typing_guard_ms = get_i32(gen, "typing_guard_ms", 250);
            cfg.ignore_when_locked = get_bool(gen, "ignore_when_locked", true);
            cfg.max_volume_pct = get_i32(gen, "max_volume_pct", 100);
        }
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
                    let target = if action == "exec" {
                        let cmd = get_str(t, "command", "");
                        if cmd.is_empty() { get_str(t, "target", "") } else { cmd }
                    } else {
                        get_str(t, "target", "vol")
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
                        when_app,
                        invert: get_bool(t, "invert", false),
                        osd_silent: get_bool(t, "osd_silent", false),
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

pub fn save_config_atomic(cfg: &StudioConfig) -> Result<(), String> {
    let path = config_path();
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }

    let mut root = cfg
        .raw_doc
        .as_table()
        .cloned()
        .unwrap_or_else(Map::new);

    {
        let gen = ensure_table(&mut root, "general");
        gen.insert("mode".into(), Value::String(cfg.mode.clone()));
        gen.insert("rearm_after_zero".into(), Value::Boolean(cfg.rearm_after_zero));
        gen.insert("edge_guard_mm".into(), Value::Float(cfg.edge_guard_mm));
        gen.insert("typing_guard_ms".into(), Value::Integer(cfg.typing_guard_ms as i64));
        gen.insert("ignore_when_locked".into(), Value::Boolean(cfg.ignore_when_locked));
        gen.insert("max_volume_pct".into(), Value::Integer(cfg.max_volume_pct as i64));
    }
    {
        let crv = ensure_table(&mut root, "curve");
        crv.insert("mode".into(), Value::String(cfg.curve.units_mode.clone()));
        crv.insert("shape".into(), Value::String(cfg.curve.shape.clone()));
        crv.insert("ref_span_mm".into(), Value::Float(cfg.curve.ref_span_mm));
        crv.insert("v_low".into(), Value::Float((cfg.curve.v_low * 100.0).round() / 100.0));
        crv.insert("v_high".into(), Value::Float((cfg.curve.v_high * 100.0).round() / 100.0));
        crv.insert("gain_min".into(), Value::Float((cfg.curve.gain_min * 100.0).round() / 100.0));
        crv.insert("gain_max".into(), Value::Float((cfg.curve.gain_max * 100.0).round() / 100.0));
        crv.insert("exponent".into(), Value::Float((cfg.curve.exponent * 100.0).round() / 100.0));
    }
    {
        let sm = ensure_table(&mut root, "smoothness");
        sm.insert("filter".into(), Value::String(cfg.curve.filter.clone()));
        sm.insert("audio_scale".into(), Value::String(cfg.curve.audio_scale.clone()));
        sm.insert("bright_scale".into(), Value::String(cfg.curve.bright_scale.clone()));
        sm.insert("min_brightness_pct".into(), Value::Integer(cfg.min_brightness_pct as i64));
        sm.insert("bright_dbus_max_hz".into(), Value::Integer(cfg.bright_dbus_max_hz as i64));
    }

    let mut garr = Vec::with_capacity(cfg.gestures.len());
    for g in &cfg.gestures {
        let mut t = Map::new();
        t.insert("id".into(), Value::String(g.id.clone()));
        t.insert("enabled".into(), Value::Boolean(g.enabled));
        t.insert("type".into(), Value::String(g.gtype.clone()));
        t.insert("fingers".into(), Value::Integer(g.fingers as i64));
        t.insert("direction".into(), Value::String(g.direction.clone()));
        t.insert("zone".into(), Value::String(g.zone.clone()));
        t.insert("action".into(), Value::String(g.action.clone()));
        if g.action == "exec" {
            t.insert("command".into(), Value::String(g.target.clone()));
        } else {
            t.insert("target".into(), Value::String(g.target.clone()));
        }
        if !g.when_app.trim().is_empty() {
            let mut wm = Map::new();
            wm.insert("app".into(), Value::String(g.when_app.clone()));
            t.insert("when".into(), Value::Table(wm));
        }
        if g.invert {
            t.insert("invert".into(), Value::Boolean(true));
        }
        if g.osd_silent {
            t.insert("osd_silent".into(), Value::Boolean(true));
        }
        garr.push(Value::Table(t));
    }
    root.insert("gesture".into(), Value::Array(garr));

    let body = format!(
        "# Generated & managed cleanly by precislide-studio\n{}",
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
