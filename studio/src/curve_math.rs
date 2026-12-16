#[derive(Clone, Debug)]
pub struct CurveParams {
    pub shape: String,     // smoothstep | linear | exponential
    pub units_mode: String, // auto | pad | mm
    pub ref_span_mm: f64,
    pub v_low: f64,
    pub v_high: f64,
    pub gain_min: f64,
    pub gain_max: f64,
    pub exponent: f64,
    pub filter: String,    // none | one_euro
    pub audio_scale: String,
    pub bright_scale: String,
}

impl Default for CurveParams {
    fn default() -> Self {
        Self {
            shape: "smoothstep".into(),
            units_mode: "auto".into(),
            ref_span_mm: 75.0,
            v_low: 0.20,
            v_high: 2.20,
            gain_min: 0.65,
            gain_max: 3.20,
            exponent: 2.0,
            filter: "none".into(),
            audio_scale: "linear".into(),
            bright_scale: "linear".into(),
        }
    }
}

pub fn eval_gain(p: &CurveParams, vel: f64) -> f64 {
    let span = (p.v_high - p.v_low).max(0.05);
    let t = ((vel - p.v_low) / span).clamp(0.0, 1.0);
    let factor = match p.shape.as_str() {
        "linear" => t,
        "exponential" => t.powf(p.exponent.max(0.2)),
        _ => t * t * (3.0 - 2.0 * t),
    };
    (p.gain_min + (p.gain_max - p.gain_min) * factor).max(0.05)
}

/// Generate crisp SVG Path commands inside a (0..width, 0..height) viewbox for Slint's GPU canvas.
pub fn build_curve_svg_path(p: &CurveParams, width: f64, height: f64, fill_area: bool) -> String {
    let v_max = (p.v_high * 1.25).max(3.0);
    let g_top = (p.gain_max * 1.15).max(4.0);
    let steps = 72usize;
    let mut s = String::with_capacity(1024);

    for i in 0..=steps {
        let f = i as f64 / steps as f64;
        let vel = f * v_max;
        let gain = eval_gain(p, vel);
        let x = f * width;
        let y = height - (gain / g_top).clamp(0.0, 1.0) * height;
        if i == 0 {
            if fill_area {
                s.push_str(&format!("M 0 {:.1} L {:.1} {:.1} ", height, x, y));
            } else {
                s.push_str(&format!("M {:.1} {:.1} ", x, y));
            }
        } else {
            s.push_str(&format!("L {:.1} {:.1} ", x, y));
        }
    }
    if fill_area {
        s.push_str(&format!("L {:.1} {:.1} Z", width, height));
    }
    s
}

pub fn velocity_to_xy(p: &CurveParams, vel: f64, width: f64, height: f64) -> (f64, f64, f64) {
    let v_max = (p.v_high * 1.25).max(3.0);
    let g_top = (p.gain_max * 1.15).max(4.0);
    let gain = eval_gain(p, vel);
    let x = (vel / v_max).clamp(0.0, 1.0) * width;
    let y = height - (gain / g_top).clamp(0.0, 1.0) * height;
    (x, y, gain)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn curve_monotonic_and_svg_valid() {
        let mut p = CurveParams::default();
        assert!((eval_gain(&p, 0.05) - 0.65).abs() < 1e-6);
        assert!((eval_gain(&p, 3.0) - 3.20).abs() < 1e-6);

        let mut prev = 0.0;
        for i in 0..=40 {
            let g = eval_gain(&p, i as f64 * 0.1);
            assert!(g >= prev);
            prev = g;
        }
        let svg = build_curve_svg_path(&p, 440.0, 220.0, false);
        assert!(svg.starts_with("M 0.0 "));

        p.shape = "exponential".into();
        let fill = build_curve_svg_path(&p, 440.0, 220.0, true);
        assert!(fill.ends_with("Z"));
    }
}
