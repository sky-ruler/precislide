# precislide — Project Vision & Scope

## 1. Mission Statement

Bring **Windows Precision Touchpad / macOS-grade continuous velocity-accelerated sliders** to **every Linux distribution, display server, compositor, and desktop environment** — with zero runtime jitter, zero subprocess spawning per tick, and full open-source modularity.

## 2. The Problem Being Solved

Existing Linux touchpad gesture tools (`InputActions`, `libinput-gestures`, `fusuma`, `touchegg`, compositor swipe bindings) handle discrete actions cleanly (switching desktops, launching Overview, Alt+Tab), but break down on **continuous analog-feel controls** such as volume, screen brightness, zoom, or media scrubbing:

1. **Stepped / Discrete Dispatch**: Calling an action every `N` swipe units forces users to choose between sluggish steps or spamming IPC commands.
2. **Subprocess Spawning Overhead**: Running `wpctl`, `pactl`, `brightnessctl`, or shell scripts on every gesture tick introduces 15–50 ms of fork/exec latency, IPC reordering races, and visual stuttering.
3. **Lack of True Velocity Curves**: Fast flicks get clamped, dropped, or require multiple full-pad swipes to travel 0–100%, while high gains make 1% slow adjustments impossible.
4. **Desktop & Distro Fragmentation**: Solutions written only for KDE D-Bus, GNOME extensions, or one compositor leave most of the Linux ecosystem behind.

## 3. Core Design Philosophy (Non-Negotiables)

1. **Zero-Fork Hot Path**: Once the daemon is running, swipe frames never call `fork()`, `exec()`, or shell wrappers. All kernel `evdev` reads, audio updates, backlight writes, and OSD triggers happen in-process over persistent connections (`fd`, socket, D-Bus, PulseAudio/PipeWire, sysfs).
2. **Direct Multitouch Physics**: Read Linux kernel `evdev` Type-B multitouch slots (`ABS_MT_SLOT`, `ABS_MT_TRACKING_ID`, `ABS_MT_POSITION_X/Y`) synchronized on `EV_SYN/SYN_REPORT`, averaging active finger centroids rather than trusting coarse compositor deltas.
3. **Precision Velocity Gain Curve**: Map physical/normalized finger speed smoothly from **micro-precision** (`~1%` fine adjustment during slow glides) to **single-flick range** (`0–100%` or `100–0%` in one fast swipe) via a continuous monotonic $C^1$ cubic smoothstep function, backed by a fractional floating accumulator so micro-movements are never lost to integer rounding.
4. **Universal Linux Compatibility**: Modular plugin/adapter layers with ordered auto-detection so one codebase supports Arch/CachyOS, Debian/Ubuntu, Fedora, openSUSE, Void, Alpine, Gentoo, NixOS — across Wayland & X11, systemd & non-systemd init systems, and every major DE/WM.
5. **Coexistence First, Standalone Capable**:
   - **Trigger-Assisted & IPC-Only Mode**: Let the user's preferred gesture engine (`InputActions`, `libinput-gestures`, `fusuma`, `touchegg`, Hyprland/Sway) own discrete shortcuts while `precislide` handles continuous sliders cleanly (`mode = "ipc_only"` or `mode = "hybrid"`).
   - **Standalone Mode (Implemented)**: Built-in passive `evdev` multi-finger classifier (`1`–`5` fingers) so bare compositors and everyday desktop installs work with zero external gesture daemons.
6. **Zero-Collision, Crash-Proof Reliability & Peak Efficiency**:
   - Single-instance `flock()`, active-device/gesture mutual exclusion (`rearm_after_zero`), peer-daemon conflict detection (`--doctor`), `SIGPIPE` immunity, bounded exponential reconnects, `0.0%` idle CPU (`poll(..., -1)`), zero-malloc hot loops, and `< 0.50 ms` p99 frame latency.

## 4. Scope Boundaries

### In Scope
- Continuous multi-finger touchpad sliders with adaptive One-Euro smoothing, native device-resolution fractional dispatch, and optional perceptual (dB / gamma) scaling & momentum coasting:
  - System audio output volume, microphone gain, active-app PipeWire stream routing, and mute-unmute recovery (`0–100%`, configurable up to `150%`)
  - Built-in panel backlight (`KDE PowerDevil`, `GNOME Power`, `systemd-logind`, `sysfs`)
  - External monitor brightness (`libddcutil` async) and keyboard backlight (`UPower` / `sysfs`)
  - Media timeline scrub, smooth page/app zoom (`Ctrl+Plus`/`Ctrl+Minus`), and custom FIFO/UNIX target streams
- Built-in standalone multitouch classifier (`1`–`5` fingers) supporting customizable `[[gesture]]` rules across `(swipe, tap, double_tap, triple_tap, hold, tap_hold, pinch, rotate, click)` and edge/corner zones, paired with virtual `/dev/uinput`, `MPRIS2`, and async shell actions + **`precislide-studio` (Rust + Slint)** desktop configurator
- Multi-device & hotplug support (`i2c-hid`, `psmouse`, Apple `bcm5974` / Magic Trackpad)
- Physical `units/mm` calibration (`input_absinfo.resolution`) with normalized pad-fraction fallback
- Full user customization (`~/.config/precislide/config.toml`) and companion desktop gesture presets (`presets/`)

### Out of Scope (Non-Goals)
- Replacing `libinput` pointer cursor motion, tap-to-click, palm rejection, or compositor-wide gesture engines where users already have a working setup
- Kernel-level driver patching or out-of-tree kernel modules
- Electron/heavy GUI frameworks in the core daemon (optional lightweight tray/config UI can live separately)

## 5. Proven v0.1 Baseline

`precislide` grew out of a working real-hardware prototype (`gesture-sliderd` + `gesture-ctl`) validated on **CachyOS (`7.3.8-1-cachyos`) / KDE Plasma 6 (`kwin 6.8.4`) / `ELAN06FA:00 04F3:327E Touchpad` / PipeWire-Pulse / InputActions `0.9.2.1`**.

That baseline established and validated the exact core loop preserved in `src/prototype/`:
- Persistent `AF_UNIX` `SOCK_DGRAM` listener + `poll()` loop over `/dev/input/event*`
- `BTN_TOOL_QUADTAP` anchor capture to avoid losing the initial swipe impulse
- Cubic smoothstep velocity curve (`v_low = 0.20`, `v_high = 2.20`, `gain_min = 0.65`, `gain_max = 3.20`)
- Persistent `libpulse` (`pa_threaded_mainloop`) + session `libdbus-1` connections
- Watchdog release timeouts (`2000 ms` max active gesture, `350 ms` idle motion timeout, and `BTN_TOOL_QUADTAP == 0` lift cancel)

Every future evolution MUST preserve or measurably improve upon the responsiveness and smoothness of this baseline.
