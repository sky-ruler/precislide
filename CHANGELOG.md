# Changelog

All notable changes to `precislide` will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Planned (`v0.3.0`)
- Adaptive One-Euro (`1€`) smoothing, native device-resolution fractional dispatch, and perceptual audio/display curves
- Standalone multi-finger gesture classifier (`1–5` fingers, taps/holds/clicks/swipes/pinches/rotation, pad edge/corner zones, `angle_offset_deg`)
- Universal `/dev/uinput` key/`key_hold`/`rel_scroll`, native `MPRIS2`, async coalesce worker (`eventfd`), and `[[gesture]]` TOML customization (`tomlc99`)
- Native `libpipewire-0.3` audio, `libudev` hotplug + DWT, `SwayOSD`/`Wob` OSD, Meson build system, and 5-stage trace-replay CI gates

### Added (Planning & Repo Governance)
- Comprehensive `v0.3` architecture, customization, edge-case hardening, test-train validation, CI/CD, and maintainer structure docs under `docs/`
- Repository hygiene files: `.editorconfig`, `.clang-format`, `SECURITY.md`, `CHANGELOG.md`
- Multi-distro CI container matrix (`Ubuntu GCC/Clang`, `ASan+UBSan`, `Zero-Dep`, `Arch`, `Fedora`, `Alpine musl`)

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
