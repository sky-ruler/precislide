# `precislide` Universal Architecture & Smoothness Specification (v0.3+)

This document defines the lossless engineering blueprint to evolve `precislide` from a trigger-assisted continuous slider (`v0.2.0`) into a **universal, standalone, distro- and DE-independent Linux multitouch gesture + precision-slider engine**.

---

## 1. Next-Generation Continuity & Smoothness Engine

Users notice two subtle flaws in naive continuous touchpad sliders:
1. **Slow-glide micro-jitter & quantization**: At low speed (`0.05–0.20` spans/s), hardware sensor quantization (`1-unit` jumps) plus integer `0..100%` rounding causes uneven steps.
2. **Fast-flick Bluetooth / polling burst spikes**: Wireless trackpads (e.g., Apple Magic Trackpad over Bluetooth) and coalesced `i2c-hid` frames occasionally deliver clustered `SYN_REPORT` timestamps with tiny apparent `dt`, inflating instantaneous velocity.

### 1.1 Adaptive `1€` (One-Euro) Velocity & Signal Filter
Apply a frame-rate-independent **One-Euro adaptive low-pass filter** in physical millimeter space before differentiating velocity:
- At **low velocity** (slow fine adjustment): low cutoff frequency (`f_c,min ~ 3.5 Hz`) filters 1-unit sensor tremor into silky continuous float motion.
- At **high velocity** (fast flick): cutoff frequency scales proportionally with $|\dot{x}|$ (`beta ~ 0.08`), eliminating perceptible phase lag so fast 0–100% flicks respond instantaneously.
- **EMA Velocity Window (`N=2–3` frames)** + `dt` clamping prevents single-packet Bluetooth timing jitter from spiking gain prematurely.

### 1.2 Native Device-Resolution Accumulator (Beyond 100 Integer Steps)
Currently `v0.2.0` accumulates float `target_pct` (`0.0..100.0`) and quantizes to integer `[0..100]` at dispatch (`last_sent_pct`). That limits backlight smoothness on modern 12-bit/16-bit eDP/OLED panels (`max_brightness` = `400`, `10000`, `65535`) and fractional PipeWire gain (`pa_volume_t` = `0..65536`).

**v0.3 Upgrade (`native_units` fractional dispatch):**
- Store target state in normalized float `[0.0 .. 1.0]` (`double`).
- Dispatch whenever the **device's native hardware step** changes (e.g., `1` unit out of `max_brightness = 10000`, or `1/400th` of `PA_VOLUME_NORM`) while throttling OSD IPC updates cleanly to `1%` visual steps (or `~60 Hz` max OSD refresh) so Plasma/GNOME/Mako never choke on redundant OSD redraws while the actual audio gain and backlight PWM fade with **sub-percent silkiness**!

### 1.3 Perceptual Audio & Backlight Response Curves
- **Audio (`audio_scale = "perceptual" | "linear"`)**: Human hearing is logarithmic; a linear `1%` jump at `5%` volume feels 5x louder than `85% -> 86%`. Optional perceptual dB / power curve (`pct_out = pct_in^gamma`, or `pa_sw_volume_from_dB`) makes slow volume glides feel uniformly smooth from silent whisper to full blast.
- **Backlight (`bright_scale = "perceptual" | "linear"`)**: Display luminance follows roughly $L \propto x^{2.2}$; perceptual gamma option makes slow brightness slides near low ambient light ultra-smooth instead of jumping sharply between `0%` and `15%`.

### 1.4 Optional Micro-Momentum Coasting (Configurable)
For long sliders (scroll, media scrub, zoom, or optional volume/brightness):
- Track release velocity $v_{\text{release}}$ over the final `30 ms` before lift.
- When `coast = true`, drive smooth exponential decay (`timerfd` at `120 Hz`) until $|\Delta| < \epsilon$ or any finger touches the pad (instant brake on re-touch).

---

## 2. Universal Standalone Gesture Classifier (`src/gesture/`)

To work out-of-the-box on **GNOME, KDE, Hyprland, Sway, Niri, River, COSMIC, XFCE, Cinnamon, MATE, i3, X11, and bare compositors** without external daemons (`InputActions`, `libinput-gestures`, `fusuma`, `touchegg`), `precislided` gains a built-in classifier:

### 2.1 Coherent Touchpad Lifecycle State Machine
1. **`IDLE`**: Zero active MT slots.
2. **`SETTLE` (`settle_window_ms`, default `30 ms`)**:
   - Fingers rarely land on the same millisecond; 4 fingers often register as `1 -> 2 -> 3 -> 4` over `12–28 ms`.
   - Waiting `settle_window_ms` (or latching early once slots stabilize and centroid moves `> settle_early_mm`) stops 4-finger swipes from misfiring as 2- or 3-finger swipes!
3. **`EVALUATE`**:
   - Track centroid travel $(\Delta x_{\text{mm}}, \Delta y_{\text{mm}})$ and mean radial spread $R = \frac{1}{N}\sum_{i=1}^N \|p_i - c\|$.
   - **Tap / Multi-Tap / Hold / Tap-Hold candidates**: `tap` on clean lift (`<= tap_max_ms`, `< tap_max_travel_mm`); `double_tap` / `triple_tap` when matching multi-tap rules exist; `hold` when fingers dwell `< tap_max_travel_mm` for `hold_ms`; `tap_hold` on tap-then-glide (`1–5` fingers).
   - **Click candidate**: Physical clickpad `BTN_LEFT == 1` while `N` slots active -> click-combo (`click` `2–5` fingers).
   - **Pinch & Rotate candidates**: Radial spread $|\Delta R|$ -> `pinch` (`in`, `out`, `in_out`); unwrapped multi-slot angle change $|\Delta \theta| \ge \text{rotate\_threshold\_deg}$ -> `rotate` (`cw`, `ccw`, `cw_ccw`).
   - **Swipe candidate**: Centroid travel $\ge \text{swipe\_threshold\_mm}$ (`1–5` fingers, with `1`-finger scoped safely to pad `left_edge`/`right_edge`/`top_edge`/`bottom_edge` zones) -> lock axis within `angle_tolerance_deg` or free vector (`any`), optionally rotated by wrist `angle_offset_deg`.
4. **`ACTIVE_CONTINUOUS` / `ACTIVE_HOLD`**:
   - If matched rule is `slider`, `scroll`, or `key_hold`, stream `140 Hz` updates directly until lift (`slots < N`) or `stop` / watchdog timeout.
   - Zero-loss pre-classification impulse: once classified, apply the full displacement from the settled `anchor` (`t_0`) so the threshold distance isn't "dead travel."
5. **Palm & Typing Guards**:
   - **Edge guard**: Ignore initial touchdowns starting within `edge_guard_mm` (`5.0 mm`) unless matching an explicit `edge_swipe` rule.
   - **Disable-while-typing (DWT)**: Optional passive read of `ID_INPUT_KEYBOARD` `evdev` devices (`libudev`) to ignore accidental palm taps within `typing_guard_ms` (`250 ms`) of a non-modifier keypress (disabled during active holds!).

### 2.2 Operation Modes & Zero-Collision Policy (`general.mode`)
- `auto`: Automatically chooses `hybrid` when a known compositor gesture engine (`InputActions` / `kwin_gestures`, `hyprgrass`) is active so `precislide` never collides with compositor-owned gestures; otherwise `standalone`.
- `standalone`: `precislided` classifies all taps, clicks, swipes, and pinches directly (3F–5F default; `1F`/`2F` require explicit `allow_cursor_passthrough = true` / `allow_two_finger = true` because passive `O_RDONLY` does not suppress cursor motion/2F scroll in the compositor).
- `hybrid`: `precislided` handles non-conflicting gestures configured in `[[gesture]]` AND keeps accepting `precislide-ctl start/stop` over IPC (ideal for KDE `InputActions` or Hyprland plugins).
- `ipc_only`: `v0.2.0` mode—passive listener driven strictly by external gesture tools.

### 2.3 Bounded-Latency, Crash-Proof & Single-Instance Guarantees
- **Single-Instance & Intra-Session Locks**: `flock(LOCK_EX | LOCK_NB)` on `<runtime>/precislide.lock` guarantees zero dual-daemon self-collisions; `active_dev_idx` + `rearm_after_zero` guarantees zero multi-touchpad or staggered-lift self-collisions.
- **Hot Loop (`< 0.5 ms` p99, `0.0%` idle CPU, `0` allocs)**: Idle `poll(..., -1)` sleeps with zero wakeups; active loop runs zero-malloc `evdev` MT slots, `1€` filter (`filter_reset` on anchor & reversal boost), `timerfd` coasting, IPC `sfd`, and `/dev/uinput` key synthesis. Never blocks on I2C (`libddcutil`), slow D-Bus calls, or subprocesses.
- **Crash Immunity & Clean Shutdown**: Ignores `SIGPIPE` (`SIG_IGN`), bans runtime `assert()`, validates divisors/`NaN`/`Inf`, uses capped exponential backoff (`50 ms -> 2000 ms`) on disconnected D-Bus/audio services, and always releases held `uinput` keys + `flock` + socket on exit.
- **Async Coalesce Worker**: Slow outputs (`libddcutil` external monitor brightness, optional focus polling) run on a worker queue woken via `eventfd`, coalescing intermediate updates to the latest target so 30–80 ms I2C latency never queues or drops touchpad frames.
- **Standard TOML Engine & Transactional Reload**: Uses embedded MIT `tomlc99` (`third_party/`) for full inline-table / `[[gesture]]` / `include` support; `SIGHUP` / `reload` stages and validates before swapping active config.

---

## 3. Universal Dependency Matrix & Build System

`precislide` stays modular: **every optional library enhances capability while baseline POSIX/C11 + `evdev` + `sysfs` always compiles with zero heavy dependencies.**

| Dependency (`pkg-config`) | Role in `precislide v0.3+` | Fallback When Absent (`WITH_*=0`) |
| --- | --- | --- |
| `libevdev` (optional) | Clean capability inspection, device quirk names, `libevdev_uinput` synthesis | Raw `<linux/input.h>` + `<linux/uinput.h>` |
| `libudev` (optional) | Instant netlink hardware hotplug + keyboard DWT pairing + `ID_INPUT_TOUCHPAD` | `inotify` on `/dev/input` + `EVIOCGBIT` |
| `libpipewire-0.3` (optional) | Native PipeWire default sink + per-app stream volume | `libpulse` (`pipewire-pulse` / PulseAudio) |
| `libpulse` (optional) | PipeWire-Pulse & PulseAudio volume + mute | `alsa` (`libasound`) |
| `alsa` (optional) | Pure ALSA `Master`/`PCM` mixer | Silent (`none`) |
| `dbus-1` (optional) | KDE/GNOME/logind brightness, KDE/GNOME/Notify OSD, `MPRIS2`, `UPower` kbd backlight, custom D-Bus | Direct `sysfs` brightness & headless mode |
| `libddcutil` (optional) | External monitor DDC/CI brightness in async worker thread | Internal panel backlight only |

### Build System (`Meson` + `Makefile`)
- Ship **`meson.build` + `meson_options.txt`** as the primary distro packaging build system (`-Ddbus=auto`, `-Dpipewire=auto`, `-Dpulse=auto`, `-Dalsa=auto`, `-Dudev=auto`, `-Dddcutil=auto`, `-Dtests=true`).
- Maintain **`Makefile`** for zero-tool quick builds (`make`, `make test`, `WITH_*=0`).

---

## 4. Exhaustive Customization Power Model (`~/.config/precislide/config.toml`)

`precislide` stays **zero-config for casual users** (shipping tuned DE profiles out of the box) while exposing **14 axes of full power-user customization**:

1. **Finger Count & Primitives**: `fingers = 1..5`, `type = "tap" | "double_tap" | "triple_tap" | "hold" | "tap_hold" | "click" | "swipe" | "pinch" | "rotate"`.
2. **Directions**: `up | down | left | right | up_down | left_right | in | out | in_out | cw | ccw | cw_ccw | any`.
3. **Pad Regions & Corners (`zone`)**: `full | center | left_edge | right_edge | top_edge | bottom_edge | top_left_corner | top_right_corner | bottom_left_corner | bottom_right_corner` (`edge_width_mm`, `corner_size_mm`). Enables 1-finger edge sliders (volume/brightness) or corner hot-taps!
4. **Curve Shapes & Quantization**: `curve_type = "smoothstep" | "linear" | "exponential" | "piecewise"` (`exponent`, `curve_points = [[v, g], ...]`), `v_low`, `v_high`, `gain_min`, `gain_max`, `step_pct` (`0` = raw continuous, `5` = notched steps), `min_val`, `max_val`, `wrap`.
5. **Per-Gesture Geometry & Timing**: `threshold_mm`, `pinch_threshold_ratio`, `rotate_threshold_deg`, `angle_tolerance_deg`, `hold_ms`, `cooldown_ms`, `repeat_delay_ms`, `repeat_rate_hz`, `step_mm`.
6. **Per-App & Context Matching (`when`)**: Async-cached `when.app`, `when.title` (zero blocking on `evdev` hot path!), `when.modifiers = ["LEFTCTRL"]`, `when.device`, `when.power = "ac" | "battery"`, `when.lid_closed = true | false`.
7. **Deterministic Rule Resolution (`priority`)**: Sorted by `(specificity: app + modifiers + device + zone, explicit priority, config order)`. Inspect anytime via `precislide-ctl explain`.
8. **All Action Primitives**: `slider` (`vol`, `mic`, `bright`, `bright_ext`, `kbd_bright`, `pipe:/path`, `unix:/path`, `dbus:...`), `rel_scroll` (`REL_WHEEL_HI_RES` / `REL_HWHEEL_HI_RES` high-res scrub/zoom), `key`, `key_hold`, `mouse_btn`, `mpris`, `dbus`, `exec`, `none`.
9. **Lifecycle Hooks (`on_begin`, `on_update`, `on_end`, `on_cancel`)**: Chain multiple actions or side-effects cleanly on any gesture phase.
10. **Per-Gesture OSD Overrides**: `osd_silent`, `osd_icon`, `osd_label`.
11. **Per-Device Calibration & Ergonomics (`[device."..."]`)**: `swap_xy`, `invert_x`, `invert_y`, `res_x`, `res_y`, `edge_guard_mm`, `deadzone_left_mm`, `deadzone_right_mm`, **`angle_offset_deg`** (rotates swipe vector to match natural angled wrist posture!).
12. **Includes & Live Profiles**: `include = ["profiles/*.toml"]`, `[profile.<name>]` blocks switched dynamically via hotkey or `precislide-ctl profile <name>`.

```toml
[general]
mode = "auto"                # auto | standalone | hybrid | ipc_only
profile = "auto"             # auto | kde | gnome | hyprland | sway | xfce | generic | custom
include = ["profiles/*.toml"]
settle_window_ms = 30
click_stabilize_ms = 40
rearm_after_zero = true
tap_max_ms = 220
double_tap_window_ms = 260   # Only delays single-tap if a matching double_tap rule exists
hold_ms = 350
tap_max_travel_mm = 4.0
swipe_threshold_mm = 6.0
pinch_threshold_ratio = 0.14
rotate_threshold_deg = 12.0
edge_width_mm = 10.0
corner_size_mm = 16.0
edge_guard_mm = 5.0
typing_guard_ms = 250
ignore_when_locked = true
allow_two_finger = false     # Opt-in guard so 2F scroll/zoom isn't broken by accident
allow_cursor_passthrough = false # Opt-in guard for 1F edge rules in passive mode

[smoothness]
filter = "one_euro"          # none | one_euro
min_cutoff_hz = 3.5
beta = 0.08
audio_scale = "perceptual"   # perceptual | linear
unmute_on = "up_only"        # up_only | always | never
bright_scale = "perceptual"  # perceptual | linear
min_brightness_pct = 1       # Prevent accidental 0% OLED/eDP blackout
bright_dbus_max_hz = 60
momentum_coast = false

[backends]
alsa_card = "auto"           # auto | default | hw:0 | hw:1

[device."Magic Trackpad"]
angle_offset_deg = -7.0      # Match natural angled desk posture without breaking pad edge zones
swap_xy = false
invert_x = false
invert_y = false

[[gesture]]
id = "vol_4f"
priority = 0
type = "swipe"
fingers = 4
direction = "up_down"
zone = "full"
action = "slider"
target = "vol"
curve_type = "smoothstep"    # smoothstep | linear | exponential | piecewise
v_low = 0.20
v_high = 2.20
gain_min = 0.65
gain_max = 3.20
step_pct = 0                 # 0 = continuous native units; >0 = tactile step size

[[gesture]]
id = "vol_fine_ctrl_4f"
priority = 10
type = "swipe"
fingers = 4
direction = "up_down"
when = { modifiers = ["LEFTCTRL"] }
action = "slider"
target = "vol"
curve_type = "linear"
gain_min = 0.25
gain_max = 0.25              # Ultra-fine constant precision gear when holding Ctrl

[[gesture]]
id = "edge_bright_1f"
type = "swipe"
fingers = 1
zone = "right_edge"
direction = "up_down"
action = "slider"
target = "bright"

[[gesture]]
id = "browser_zoom_3f"
priority = 10
type = "pinch"
fingers = 3
direction = "in_out"
when = { app = "firefox|chromium|google-chrome" }
action = "rel_scroll"        # Or key step ["LEFTCTRL", "EQUAL"] / ["LEFTCTRL", "MINUS"]
target = "zoom"

[[gesture]]
id = "alttab_3f"
type = "swipe"
fingers = 3
direction = "left_right"
action = "key_hold"
hold = ["LEFTALT"]
step_pos = ["TAB"]
step_neg = ["LEFTSHIFT", "TAB"]
step_mm = 18.0
repeat = true

[[gesture]]
id = "media_4f_hold"
type = "hold"
fingers = 4
hold_ms = 400
action = "mpris"
target = "PlayPause"

[[gesture]]
id = "timeline_rotate_2f"
type = "rotate"
fingers = 2
direction = "cw_ccw"
when = { app = "kdenlive|resolve|audacity|blender" }
action = "rel_scroll"
target = "wheel_hi_res"
cooldown_ms = 0

[[gesture]]
id = "custom_fifo_5f"
type = "swipe"
fingers = 5
direction = "left_right"
action = "slider"
target = "pipe:/tmp/my-synth-knob.fifo"
osd_silent = true
```

### Companion CLI Diagnostics
- `precislided --probe`: Inspect touchpads, Semi-MT/Type-A flags, `absinfo.resolution`, `/dev/uinput` permissions, audio/brightness/OSD backends, and active DE profile.
- `precislided --validate [-c <file>]`: Syntax, schema, curve-bounds, and shadowed-rule validator (non-zero exit on errors; ideal for CI and config edits).
- `precislided --doctor`: Detect compositor gesture collisions (GNOME 3F gestures, KWin 4F gestures, missing `uinput`/backlight ACLs, startup D-Bus activation state, missing window tracker permissions) and print targeted fixes.
- `precislided --monitor`: Live terminal HUD displaying active MT slots, physical mm coordinates, zone, active app/modifiers, filtered velocity, classified gesture, and matched `[[gesture]]` rule ID (`--dry-run`).
- `precislide-ctl explain`: Print the rule resolution trace for the last classified gesture (why rule A matched over rule B).
- `precislide-ctl profile <name>`: Switch active `[profile.<name>]` rule overlay on the fly.
- `precislided --bench <trace.bin>`: Deterministic latency & velocity-curve benchmark against recorded `evdev` traces.

*(See [docs/EDGE_CASES_AND_HARDENING.md](EDGE_CASES_AND_HARDENING.md) for the complete edge-case register and [docs/TEST_AND_VALIDATION_PLAN.md](TEST_AND_VALIDATION_PLAN.md) for the 5-stage test-train, recorded trace corpus, fault-injection, and `< 0.5 ms` latency acceptance gates.)*
