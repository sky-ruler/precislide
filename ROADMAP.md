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

## v0.2 — Universal Backends, Hardware Generalization & Configuration (Implemented)
**Goal**: Make `precislide` work out-of-the-box across **any Linux distro, DE, compositor, and laptop touchpad**.

- [x] **Modular C11 refactor**: Split monolith into `core/`, `input/`, `ipc/`, `config/`, `backends/{audio,bright,osd}/`, `daemon/`, `ctl/`
- [x] **Build system**: Auto-probing `Makefile` (`pkg-config` feature flags + zero-dep `WITH_DBUS=0 WITH_PULSE=0 WITH_ALSA=0` mode) compiling cleanly under `-Wall -Wextra -Wpedantic -Werror -std=c11`
- [x] **Capability-based `evdev` discovery & hotplug**: `EVIOCGBIT` / `EVIOCGPROP` (`EV_ABS`, `ABS_MT_POSITION_X/Y`, `!INPUT_PROP_DIRECT`, `INPUT_PROP_POINTER`) + multi-touchpad support + `/dev/input` `inotify` hotplug + `--device` override + `--list-devices` + `--probe`
- [x] **Coherent frame anchor fix**: Latch touchdown anchor at completing `SYN_REPORT` (`anchor_pending`)
- [x] **Physical `mm/s` calibration**: Uses `absinfo.resolution` when reported (`units/mm`) with pad-fraction fallback (`auto`, `mm`, `pad`)
- [x] **Cross-DE Brightness chain**:
  - KDE PowerDevil (`org.kde.Solid.PowerManagement`)
  - GNOME Settings Daemon (`org.gnome.SettingsDaemon.Power.Screen`)
  - `systemd-logind` (`org.freedesktop.login1.Session.SetBrightness`)
  - Direct `sysfs` (`/sys/class/backlight/*`)
- [x] **Cross-DE OSD chain**:
  - KDE Plasma (`org.kde.osdService`)
  - GNOME Shell (`org.gnome.Shell.ShowOSD`)
  - `org.freedesktop.Notifications` progress hint (`value` + `x-canonical-private-synchronous` + `replaces_id`)
  - Silent (`none`) mode
- [x] **Audio fallback**: Pure ALSA (`libasound`) backend alongside `libpulse`
- [x] **TOML User Config** (`~/.config/precislide/config.toml`): tune `v_low`, `v_high`, `gain_min`, `gain_max`, `ref_span_mm`, axis invert, preferred backends, over-amplification cap (`10..150%`), live reload (`SIGHUP` / `precislide-ctl reload`)
- [x] **Presets & Universal Packaging Foundation**: Presets for `InputActions`, Hyprland, `libinput-gestures`, `fusuma`; `udev` rules; `systemd`, OpenRC, `runit`, Arch `PKGBUILD`, GitHub Actions CI
- [x] **Deterministic unit tests**: Curve math, config parser clamping, synthetic `evdev` frame anchor latching, and IPC parsing (`make test`)

---

## v0.3 — Universal Standalone Gestures, Ultra-Smoothness & Native Parity
**Goal**: Eliminate external gesture dependencies so `precislide` works out-of-the-box on **GNOME, KDE, Hyprland, Sway, Niri, COSMIC, XFCE, i3, X11, and any distro**, with full customization of every `(type, fingers, direction)` combination. *(Full spec: [docs/V03_UNIVERSAL_SPEC.md](docs/V03_UNIVERSAL_SPEC.md))*

- [ ] **Smoothness v2**:
  - Adaptive **One-Euro (`1€`) low-pass filter** in mm-space (`filter_reset` on anchor + signed reversal guard) + Bluetooth burst velocity smoothing
  - **Backend-aware quantization**: dispatch raw `max_brightness` / `PA_VOLUME_NORM` units when `native_max > 100 && !handles_native_osd`, while throttling fade managers (`kde`/`gnome`) cleanly
  - Selectable **curve shapes** (`smoothstep`, `linear`, `exponential`, `piecewise`) + `step_pct` / `min_val` / `max_val` / `wrap` + optional **perceptual audio (dB)** & **perceptual backlight (gamma)** curves
  - Optional **momentum coasting** (`120 Hz` `timerfd` decay with instant touch brake)
- [ ] **Standalone Multitouch Classifier & Standard TOML Engine (`src/gesture/`, `third_party/tomlc99`)**:
  - Coherent `settle_window_ms` finger-count stabilization (`1–5` fingers, `1F`/`2F` gated by explicit passthrough opt-ins)
  - Full classification: `tap`, `double_tap`, `triple_tap`, `hold` (`hold_ms`), `tap_hold`, `click`, `swipe`, `pinch`, `rotate` (`cw`/`ccw`), wrist `angle_offset_deg`, clickpad stabilization, and `libudev` DWT guard
  - Transactional config reload (`tomlc99`) + modes (`standalone | hybrid | ipc_only`) + DE profiles + `[profile.<name>]` overlays
- [ ] **Cross-Everything Action Engine (`src/actions/`)**:
  - Async coalesce-latest worker (`eventfd`, `< 0.5 ms` p99 hot loop), `slider` (`vol`/`bright`/custom `pipe:/unix:/dbus:`), `rel_scroll`, `key`/`key_hold` (`/dev/uinput`), `mouse_btn`, `mpris`, `dbus`, async `exec`, and lifecycle hooks
- [ ] **Diagnostics & 5-Stage Test-Train Verification (`docs/TEST_AND_VALIDATION_PLAN.md`)**:
  - `precislided --validate`, `--doctor`, `--monitor`, `--bench`, `precislide-ctl explain`/`profile`
  - Sanitizers (`ASan+UBSan+LSan`), `tomlc99` fuzzing, `1,000x` reload leak check, and `9+` golden recorded `evdev` trace replay gates
- [ ] **Backend & Build Parity**: Native `libpipewire-0.3` backend, `libudev` netlink hotplug, `SwayOSD`/`Wob` OSD adapters, `Meson` build system alongside `Makefile`
- [ ] **Sanitizer + Replay CI**: ASan/UBSan + recorded multi-finger `evdev` binary trace replay tests

---

## v0.4 — Extended Targets & Custom Ecosystem Hooks
**Goal**: Expand beyond internal panel backlight and default sink volume.

- [ ] External monitor brightness via async `libddcutil` worker
- [ ] Keyboard backlight (`org.freedesktop.UPower.KbdBacklight` / `sysfs` LED class)
- [ ] Microphone input gain, active-app volume (PipeWire stream routing), media scrub / zoom targets
- [ ] Custom target adapter (FIFO / UNIX stream / D-Bus signal for creative apps, synth knobs, or OBS/custom scripts)

---

## v1.0 — Automated Multi-Distro Packaging & Stable Release
**Goal**: One-command installation across all major Linux families. *(Full CI/CD plan: [docs/CICD_AND_PACKAGING.md](docs/CICD_AND_PACKAGING.md))*

- [ ] Enhanced `udev` rules (`uaccess` for `/dev/input/event*` + `/dev/uinput` + backlight `video` group policy)
- [ ] Init service units: `systemd --user`, OpenRC, `runit`, `s6`, `dinit`, XDG autostart
- [ ] Automated tag release pipeline producing Arch AUR (`PKGBUILD`/`.SRCINFO`), `.deb`, `.rpm`, Nix `flake.nix`, Void/Alpine packages + SHA256 checksums
- [ ] Tagged `v1.0.0` stable release & documentation site
