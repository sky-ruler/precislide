# `precislide` Architecture

## 1. High-Level Dataflow

```text
  +--------------------+        AF_UNIX SOCK_DGRAM         +-------------------------+
  | Gesture Engine     |  "start vol" / "start bright"     |                         |
  | (InputActions,     | --------------------------------> |                         |
  |  Hyprland, Sway,   |              "stop"               |      precislided        |
  |  libinput-gestures |                                   |   (Single-Process C11   |
  |  or standalone)    |                                   |     poll() Loop)        |
  +--------------------+                                   |                         |
                                                           |  1. Frame Coalescing    |
  +--------------------+   EV_ABS (Type-B MT slots)        |  2. Centroid Math       |
  | Linux Kernel       |   BTN_TOOL_QUADTAP / SYN_REPORT   |  3. Cubic Velocity      |
  | /dev/input/event*  | --------------------------------> |  4. Float Accumulator   |
  +--------------------+                                   +------------+------------+
                                                                        |
                      +-------------------------------------------------+-------------------+
                      |                                 |                                   |
                      v                                 v                                   v
           +---------------------+           +---------------------+             +---------------------+
           | Audio Backend       |           | Brightness Backend  |             | OSD Backend         |
           | - libpulse (v0.1)   |           | - KDE PowerDevil    |             | - Plasma OSD (v0.1) |
           | - libpipewire       |           | - GNOME Power D-Bus |             | - GNOME Shell OSD   |
           | - ALSA mixer        |           | - systemd-logind    |             | - SwayOSD / Wob     |
           +---------------------+           | - direct sysfs      |             | - libnotify sync    |
                                             | - libddcutil (ext)  |             +---------------------+
                                             +---------------------+
```

---

## 2. Core Pipeline Mechanics

### 2.1 Trigger Lifecycle (Coexistence Mode)

1. The user's gesture tool owns swipe threshold detection, palm rejection, and directional disambiguation (e.g., 3-finger vs 4-finger, horizontal vs vertical, pinches, taps).
2. On gesture recognition (`begin`), the integrator invokes `precislide-ctl start <target>` (e.g. `vol`, `bright`, future `mic`, `kbd`, `zoom`, `custom:<id>`).
3. `precislided` fetches the current value synchronously *once* at gesture start, sets `target_pct`, consumes any buffered pre-trigger impulse since finger touchdown (`anchor_x`, `anchor_y`, `anchor_ms`), and begins streaming real-time `evdev` deltas at native hardware rate (`~140 Hz`).
4. On gesture release (`end` / `end_cancel`), `precislide-ctl stop` resets `mode = MODE_NONE`.
5. Independent watchdogs (`BTN_TOOL_QUADTAP == 0`, `>350 ms` frame silence, `>2000 ms` total duration) also stop active mode automatically so a dropped `stop` signal can never stick.

### 2.2 Multitouch `evdev` Frame State Machine

Touchpads report Type-B multitouch protocol:
- `EV_ABS / ABS_MT_SLOT`: selects active slot `[0 .. MAX_SLOTS-1]`
- `EV_ABS / ABS_MT_TRACKING_ID`: `>= 0` activates slot; `-1` deactivates slot
- `EV_ABS / ABS_MT_POSITION_X`, `ABS_MT_POSITION_Y`: updates coordinate inside current slot
- `EV_KEY / BTN_TOOL_TRIPLETAP`, `BTN_TOOL_QUADTAP`, `BTN_TOOL_QUINTTAP`: N-finger presence hints
- `EV_SYN / SYN_REPORT`: commits coherent frame snapshot

**Why Centroid Averaging Matters**:  
Computing `(sum(slot_x) / count, sum(slot_y) / count)` over all active slots rather than reading `ABS_X/Y` rejects individual finger wobble and produces smooth, linear trajectory vectors across 3-, 4-, and 5-finger gestures.

**Anchor Capture Invariant (v0.2 refinement note)**:  
In the initial v0.1 prototype, `anchor_x/y` is captured on `BTN_TOOL_QUADTAP == 1`. On some `i2c-hid` controllers, `BTN_TOOL_QUADTAP` can precede the final `ABS_MT_POSITION_X/Y` update inside the same `SYN_REPORT` packet. In v0.2+, `anchor` latching defers until the *completing `SYN_REPORT`* of the N-finger touchdown frame (`anchor_pending`), guaranteeing 100% consistent first-frame coordinates on every hardware controller.

### 2.3 Precision Velocity Gain Curve

For each `SYN_REPORT` frame with elapsed monotonic interval $\Delta t$ clamped to $[0.004\text{ s}, 0.120\text{ s}]$:

1. **Normalized Displacement**:
   - **v0.1 Pad-Fraction Mode** (universal fallback when `absinfo.resolution == 0`):
     $$\Delta n_x = \frac{\Delta x}{\max_x - \min_x}, \qquad \Delta n_y = -\frac{\Delta y}{\max_y - \min_y}$$
   - **v0.2+ Physical Distance Mode** (preferred whenever kernel reports non-zero `units/mm`):
     $$\Delta d_{\text{mm}} = \frac{\Delta\text{units}}{\text{resolution}_{\text{units/mm}}}, \qquad v = \frac{|\Delta d_{\text{mm}}|}{\Delta t}\ [\text{mm/s}]$$
     Normalizing velocity in `mm/s` against a reference physical travel span (e.g., `~75 mm` effective swipe) ensures an identical feel across compact 95 mm laptop trackpads and large 160 mm desktop/MacBook trackpads.

2. **Cubic Smoothstep Gain** (v0.1 proven constants in pad-lengths/sec):
   $$v = \frac{|\Delta n|}{\Delta t}$$
   $$t = \operatorname{clamp}\left(\frac{v - v_{\text{low}}}{v_{\text{high}} - v_{\text{low}}},\ 0,\ 1\right)$$
   $$s(t) = t^2(3 - 2t)$$
   $$g(v) = g_{\min} + (g_{\max} - g_{\min})\cdot s(t)$$
   $$\Delta p = \Delta n \cdot g(v) \cdot 100$$

   Verified v0.1 baseline defaults:
   - $v_{\text{low}} = 0.20$ pad/s, $v_{\text{high}} = 2.20$ pad/s
   - $g_{\min} = 0.65$ (slow glide: micro-smooth ~1% steps)
   - $g_{\max} = 3.20$ (fast flick: full 0–100% traverse within ~35% of pad height/width)

3. **Sub-Percent Continuous Accumulator**:
   - `target_pct` accumulates `double` fractional deltas across frames and clamps to `[0.0, 100.0]`.
   - Backend dispatch occurs only when `llround(target_pct) != last_sent_pct`, avoiding redundant D-Bus/PulseAudio traffic while preserving sub-percent finger movement.

---

## 3. Target Modular Code Structure (v0.2 Implemented -> v0.3+ Target)

*(See [docs/TECH_STACK_AND_STRUCTURE.md](docs/TECH_STACK_AND_STRUCTURE.md) for the complete long-term directory layout, strict downward module dependency DAG, zero-malloc hot path rules, and Meson/Makefile build architecture.)*

Current `v0.2.0` active modules:
```text
precislide/
├── include/           # Shared core, curve, config, input, ipc, backend interfaces
├── src/
│   ├── core/          # log.c, curve.c (cubic smoothstep + mm/s normalization)
│   ├── config/        # XDG config.toml loader (~/.config/precislide/config.toml)
│   ├── input/         # evdev capability discovery, inotify hotplug, MT slot centroid
│   ├── ipc/           # AF_UNIX SOCK_DGRAM server (start/stop/status/reload/ping)
│   ├── backends/
│   │   ├── audio/     # pulse, alsa, none
│   │   ├── bright/    # kde, gnome, logind, sysfs, none
│   │   └── osd/       # kde, gnome, notify, none
│   ├── daemon/        # main.c (poll loop, watchdogs, --probe, --list-devices)
│   ├── ctl/           # precislide-ctl thin CLI
│   └── prototype/     # Initial v0.1 reference source (to retire in v0.3)
├── presets/           # InputActions, Hyprland, libinput-gestures, fusuma, config.toml.example
├── packaging/         # systemd, OpenRC, runit, udev rules, Arch PKGBUILD
└── tests/             # Unit tests (test_curve, test_config, test_input)
```

### Clean Backend Interface Contracts (Planned)

Each subsystem exports a minimal vtable so backends are hot-swappable or compiled conditionally:

```c
typedef struct {
    const char *name;
    int  (*probe)(void *ctx);              /* 0 if supported in current environment */
    int  (*fetch)(void *ctx, double *pct); /* Read current [0..100] */
    int  (*apply)(void *ctx, int pct);     /* Apply [0..100] cleanly without forking */
    void (*destroy)(void *ctx);
} PrecislideBackend;
```

Auto-selection tries registered backends in priority order (configurable override `backend = "auto" | "<name>"`).

---

## 4. Control Protocol Evolution

### v0.1 Datagram Messages (`$XDG_RUNTIME_DIR/gesture-slider.sock`)
- `start vol`
- `start bright`
- `stop`

### v0.2+ Extensible Text / Key-Value Protocol (`$XDG_RUNTIME_DIR/precislide.sock`)
- `start target=vol fingers=4 axis=y`
- `start target=bright fingers=4 axis=x`
- `start target=vol dir=-1` (directional hint / inversion)
- `stop`
- `status` (diagnostics JSON/text: active touchpad, detected resolution, active backends, last velocity)
- `reload` (re-read config without dropping active connections)

Backward compatibility with `start vol`, `start bright`, and `stop` will be preserved indefinitely.
