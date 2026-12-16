# `precislide` Roadmap

## v0.1 — Proven Baseline (Completed & Seeded)
**Goal**: Validate zero-fork 140Hz `evdev` precision-curved sliders on real hardware.

- [x] Passive `/dev/input/event*` Type-B multitouch slot tracking + centroid averaging
- [x] `BTN_TOOL_QUADTAP` anchor capture + watchdog timeouts (`350 ms` idle, `2000 ms` max)
- [x] Cubic smoothstep velocity curve + floating sub-percent accumulator
- [x] Persistent `libpulse` (`pa_threaded_mainloop`) volume + auto-unmute
- [x] Persistent `libdbus-1` KDE PowerDevil brightness + Plasma OSD
- [x] Persistent `AF_UNIX` `SOCK_DGRAM` daemon + ultra-thin `gesture-ctl` binary
- [x] Live verification on CachyOS + KDE Plasma 6 Wayland + `InputActions` + `ELAN06FA` touchpad
- [x] Repository initialization, vision/scope framing, architecture & compatibility blueprint

---

## v0.2 — Universal Backends, Hardware Generalization & Configuration
**Goal**: Make `precislide` work out-of-the-box across **any Linux distro, DE, compositor, and laptop touchpad**.

- [ ] **Modular C11 refactor**: Split monolith into `core/`, `input/`, `ipc/`, `config/`, `backends/{audio,bright,osd}/`, `ctl/`
- [ ] **Build system**: `meson.build` (or clean `Makefile` + `pkg-config` feature flags) compiling with `-Wall -Wextra -Wpedantic`
- [ ] **Capability-based `evdev` discovery**: Replace name substring matching with `EVIOCGBIT` / `EVIOCGPROP` (`EV_ABS`, `ABS_MT_POSITION_X/Y`, `!INPUT_PROP_DIRECT`, `INPUT_PROP_POINTER`) + `--device` override
- [ ] **Coherent frame anchor fix**: Latch touchdown anchor at completing `SYN_REPORT` (`anchor_pending`)
- [ ] **Physical `mm/s` calibration**: Use `absinfo.resolution` when reported (`units/mm`) with pad-fraction fallback
- [ ] **Cross-DE Brightness chain**:
  - KDE PowerDevil (`org.kde.Solid.PowerManagement`)
  - GNOME Settings Daemon (`org.gnome.SettingsDaemon.Power.Screen`)
  - `systemd-logind` (`org.freedesktop.login1.Session.SetBrightness`)
  - Direct `sysfs` (`/sys/class/backlight/*`)
- [ ] **Cross-DE OSD chain**:
  - KDE Plasma (`org.kde.osdService`)
  - GNOME Shell (`org.gnome.Shell.ShowOSD`)
  - `org.freedesktop.Notifications` progress hint (`value` + synchronous replace-ID for Mako/Dunst/SwayNC/XFCE)
  - Wob / SwayOSD integration + `none` mode
- [ ] **Audio fallback**: Pure ALSA (`libasound`) backend alongside `libpulse`
- [ ] **TOML/INI User Config** (`~/.config/precislide/config.toml`): tune `v_low`, `v_high`, `gain_min`, `gain_max`, axis invert, preferred backends, over-amplification cap (`>100%` optional), per-device overrides
- [ ] **Presets**: Ship starter templates for `InputActions`, Hyprland, Sway, `libinput-gestures`, `fusuma`, and `touchegg`

---

## v0.3 — Standalone Gesture Mode, Hotplug & CI Test Harness
**Goal**: Support bare window managers without requiring an external gesture engine, plus reproducible automated testing.

- [ ] **Touchpad hotplug & multi-device tracking**: Support external Apple Magic Trackpad / USB pads connected/disconnected mid-session (`inotify` on `/dev/input`)
- [ ] **Native PipeWire backend** (`libpipewire-0.3`)
- [ ] **Optional Standalone Classifier Mode**: Configurable 3-/4-/5-finger directional swipe detection directly inside `precislided` for systems without `InputActions`/`libinput-gestures`
- [ ] **Deterministic test suite**:
  - Velocity curve mathematical property tests (monotonicity, slow-glide precision, fast-flick travel)
  - Recorded `evdev` binary trace capture & headless replay harness in CI

---

## v0.4 — Extended Targets & Custom Ecosystem Hooks
**Goal**: Expand beyond internal panel backlight and default sink volume.

- [ ] External monitor brightness via async `libddcutil` worker
- [ ] Keyboard backlight (`org.freedesktop.UPower.KbdBacklight` / `sysfs` LED class)
- [ ] Microphone input gain, active-app volume (PipeWire stream routing), media scrub / zoom targets
- [ ] Custom target adapter (FIFO / UNIX stream / D-Bus signal for creative apps, synth knobs, or OBS/custom scripts)

---

## v1.0 — Distro Packaging & Stable Release
**Goal**: Effortless installation across all major Linux families.

- [ ] `udev` rules (`TAG+="uaccess"` / `video` helper policy) so new users rarely need manual group setup
- [ ] Init service units: `systemd --user`, OpenRC, `runit`, `dinit`, XDG autostart
- [ ] Distro packages: Arch AUR (`PKGBUILD`), Debian/Ubuntu (`debian/`), Fedora (`precislide.spec`), Nix flake (`flake.nix`), Void/Alpine recipes
- [ ] Tagged `v1.0.0` stable release & documentation site
