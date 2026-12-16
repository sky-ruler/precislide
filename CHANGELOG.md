# Changelog

All notable changes to `precislide` will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Planned (`v0.4.0`)
- Native `libpipewire-0.3` backend (alongside existing PipeWire-Pulse / PulseAudio + ALSA)
- Asynchronous `ctx.c` compositor focus subscriber for live `when.app` / `when.title` updates on Hyprland, Sway, KDE, and X11
- External monitor DDC/CI (`libddcutil` over `eventfd` worker), keyboard backlight (`UPower`), `SwayOSD`/`Wob`, and `120 Hz` momentum coasting (`timerfd`)

## [0.3.2] - 2026-12-17

### Changed & Fixed
- **Zero-Lag 1:1 Tactile Precision (`gesture-sliderd` parity)**:
  - Changed default `[smoothness] filter` from `"one_euro"` to `"none"` (`0 ms` centroid phase delay, eliminating initial swipe impulse damping and trailing feel; `"one_euro"` remains selectable for noisy pads)
  - Extracted shared `ps_curve_normalize_mm()` so `AUTO` and `PAD` modes normalize X and Y deltas against actual touchpad axis width/height (`pad_w_mm` / `pad_h_mm`) rather than a fixed `75 mm` divisor on wide `16:10` pads
  - Removed the `60 Hz` (`16 ms`) PowerDevil throttle default (`bright_dbus_max_hz = 0` = immediate on `1%` integer transitions) and eliminated redundant volume/OSD re-sends when `force_flush` fires on finger lift
  - Enabled `CLOCK_MONOTONIC` kernel event timestamps via `EVIOCSCLOCKID` (with safe fallback) so buffered `SYN_REPORT` frames preserve exact hardware scan intervals

## [0.3.1] - 2026-12-17

### Fixed
- **Visual Volume/Brightness Bar Glitching**: Removed the discontinuous position teleport inside `ps_filter_step` signed-reversal handling, raised default One-Euro responsiveness (`min_cutoff_hz = 12.0`, `beta = 0.15`), synced OSD percentages 1:1 with actual hardware `dev_pct`, switched default audio/brightness scales to `linear` (matching PipeWire/PowerDevil native perceptual curves), and throttled PipeWire/OSD updates cleanly to `1%` steps
- **Mid-Swipe D-Bus Stall**: Restricted `ps_ctx_is_session_locked()` queries strictly to idle state (`!st.active && ge.state == PS_GSTATE_IDLE`)
- **Initial IPC Burst**: Applied pre-trigger `anchor` impulse on `PS_IPC_START` cleanly in `ipc_override` mode
- **Setup Helper Polish**: Fixed `precislide-setup status` duplicate `inactive` print when legacy service is stopped

## [0.3.0] - 2026-12-17

### Added
- **Clean Module DAG (`include/precislide/`)**: Refactored into `core/` (`log`, `curve`, `filter`, `worker`), `config/`, `input/`, `gesture/` (`classifier`, `matcher`), `actions/` (`uinput`, `mpris`, `exec`, `custom`), `backends/`, `ipc/`, `daemon/`, and `ctl/`
- **Smoothness v2**: Adaptive `One-Euro (1€)` low-pass filter (`filter_reset` on anchor + signed reversal guard), selectable `smoothstep` / `linear` / `exponential` / `piecewise` curves, perceptual audio/brightness scaling, `step_pct` / `wrap`, backend-aware `native_max` raw dispatch, and `eventfd` async worker queue
- **Hardened Multitouch Engine**: Type-A + Type-B + Semi-MT (`INPUT_PROP_SEMI_MT`), `SYN_DROPPED` recovery via `EVIOCGMTSLOTS`, ClickPad `BTN_LEFT` stabilization window, keyboard DWT + modifier chord tracking, `[device."..."]` wrist `angle_offset_deg` / orientation overrides, and `res_x`/`res_y` sanity clamps
- **Standalone Multi-Finger Classifier (`1–5` fingers)**: Supports `tap`, `double_tap`, `triple_tap`, `hold`, `click`, `swipe`, `pinch`, and `rotate` (`±π` unwrap), physical pad `zone`s (`center`, `*_edge`, `*_corner`), zero-delay single tap, `rearm_after_zero` lift lockout, and deterministic rule specificity + `precislide-ctl explain`
- **Universal Actions**: `/dev/uinput` virtual keyboard (`key`, `key_hold` with guaranteed key-release on lift/drop/exit) + `REL_WHEEL_HI_RES`, `MPRIS2`, non-blocking double-fork `exec`, and `pipe:`/`unix:` streams
- **Zero-Collision & Stability Hardening**: Single-instance `flock()`, `mode = "auto"` peer detection (`--doctor`), `SIGPIPE` immunity, UID-scoped `/tmp/precislide-<uid>.sock`/`.lock`, `ListActivatableNames` D-Bus OSD detection, lazy capped backoff backend retries, and transactional `reload`
- **Diagnostics, Build & Test Train**: `--validate`, `--doctor`, `--monitor`, `--bench` (`1,000,000` frames at `0.14 us` avg, `p99 < 500 us`), `meson.build` + `meson_options.txt`, `@BINDIR@`-templated systemd unit, `/dev/uinput` udev rule, and `tests/` replay/lock/fuzz checks

## [0.2.0] - 2026-12-16

### Added
- Modular C11 architecture (`precislided` + `precislide-ctl`) cleanly split across `core/`, `config/`, `input/`, `ipc/`, `backends/`, `daemon/`, and `ctl/`
- Hardware-agnostic `evdev` capability discovery (`EVIOCGBIT` / `EVIOCGPROP`, `!INPUT_PROP_DIRECT`) with `inotify` hotplug and `units/mm` physical velocity calibration
- Coherent `SYN_REPORT` touchdown anchor capture (`anchor_pending`)
- Cross-DE backends: PulseAudio/PipeWire-Pulse + ALSA audio; KDE PowerDevil + GNOME Power + `systemd-logind` + direct `sysfs` brightness; KDE OSD + GNOME Shell OSD + `org.freedesktop.Notifications` progress hints
- Zero-dependency `~/.config/precislide/config.toml` parser and `SIGHUP` / `precislide-ctl reload`
- `--list-devices` and `--probe` CLI diagnostics, plus bidirectional `status` / `ping` IPC
- Cross-distro packaging & presets: `systemd`, `udev` (`uaccess`/`video`), OpenRC, `runit`, Arch `PKGBUILD`, `InputActions`, Hyprland, `libinput-gestures`, `fusuma`
- Unit test suite (`test_curve`, `test_config`, `test_input`) passing cleanly under `-Werror -Wpedantic -std=c11` and `ASan+UBSan`

### Fixed
- Alpine `musl` `-Werror=overflow` on POSIX `ioctl()` requests (`PS_IOCTL` helper in `src/input/evdev_input.c`)
- `sysfs_backlight_find` path bounds under strict `-O1` truncation checks

## [0.1.0] - 2026-12-16

### Added
- Initial proven single-process `evdev` + cubic smoothstep prototype (`gesture-sliderd` + `gesture-ctl`) validated on CachyOS / KDE Plasma 6 Wayland (`ELAN06FA` touchpad)
