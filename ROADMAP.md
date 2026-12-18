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

## v0.3–v0.6 — Universal Standalone Gestures, Extended Targets, Everyday Studio & Distro Packaging (Implemented)
**Goal**: Work out-of-the-box on **GNOME, KDE, Hyprland, Sway, Niri, COSMIC, XFCE, i3, X11, and any distro**, with full customization of every `(type, fingers, direction, zone)` combination and clean desktop lifecycle tools. *(Full spec: [docs/V03_UNIVERSAL_SPEC.md](docs/V03_UNIVERSAL_SPEC.md))*

- [x] **Smoothness & Acceleration**:
  - Adaptive **One-Euro (`1€`) low-pass filter** in mm-space (`filter_reset` on anchor + signed reversal guard)
  - **Backend-aware continuous dispatch**: fractional `0.20%` sub-percent updates on PipeWire/PulseAudio (`native_max > 100`) and sysfs/logind backlights, paired with `<= 60 Hz` VSync OSD pacing and final exact flush on lift
  - Selectable **curve shapes** (`smoothstep`, `linear`, `exponential`, `piecewise`) + `step_pct` / `min_val` / `max_val` / `wrap` + optional **perceptual audio (dB)** & **perceptual backlight (gamma)** curves + momentum coasting
- [x] **Standalone Multitouch Classifier & Standard TOML Engine (`src/gesture/`, `src/config/`)**:
  - Coherent `settle_window_ms` finger-count stabilization (`1–5` fingers, staggered lift grace `tap_lift_grace_ms`, `1F`/`2F` opt-ins)
  - Full classification: `tap`, `double_tap`, `triple_tap`, `hold` (`hold_ms`), `tap_hold`, `click`, `swipe`, `pinch`, `rotate` (`cw`/`ccw`), edge/corner zones, wrist `angle_offset_deg`, clickpad stabilization, and `libudev` DWT/typing guard
  - Modes (`auto | standalone | hybrid | ipc_only`) + DE/focus matchers (**KDE KWin D-Bus, GNOME Shell, Hyprland, Sway, Niri, X11**) + power/lid predicates
- [x] **Extended Hardware Targets & Action Engine (`src/actions/`, `src/backends/`)**:
  - Native `libpipewire-0.3` backend (`master`, `mic`, focused/named `app_vol`), async `libddcutil` external monitor brightness worker, `UPower`/`sysfs` keyboard backlight, `media_scrub`, smooth `zoom`, `mouse_btn`, `uinput` key combos, `MPRIS2`, async `exec`, custom `pipe:`/`unix:` streams
- [x] **Everyday Customization Studio (`studio/`, Rust + Slint `1.19`)**:
  - Finger & gesture configurator (`1F & Edges | 2F | 3F | 4F | 5F`), 1-click starter profiles, click-to-record keyboard shortcuts, Per-App discovery, on-demand Live Touch Test, 15s auto-revert guard, and collapsed last-resort calibration
- [x] **Diagnostics, Packaging & CI/CD (`packaging/`, `scripts/`, `.github/workflows/`)**:
  - `precislided --validate`, `--doctor`, `--monitor`, `--bench`; `precislide install | update | revert | uninstall | status` with lossless snapshots and `SHA256SUMS` updates
  - `ASan+UBSan` + `500x` reload soak, strict `-D_FORTIFY_SOURCE=3 -Werror` C11, `cargo fmt/clippy/test`, `Meson` parity, `shellcheck`, `desktop-file-validate`, `appstreamcli --strict`
  - Automated tag releases producing `.deb`, `.rpm` (`fc45` + debug packages), `precislide-studio-linux-x86_64`, `tar.gz`, `SHA256SUMS`, plus Arch `PKGBUILD`, `udev` `uaccess` rule, `systemd`, OpenRC, `runit`, manpages (`.1`/`.5`/`.8`), and `bash`/`zsh`/`fish` completions

---

## Remaining Roadmap (`v0.7+` / `v1.0`)
- [x] **Compositor-native `Wob` OSD & multi-vendor hardware replay suite (`v0.7.0`)**: Zero-fork `$WOBSOCK` FIFO backend + `test_replay` covering `ELAN`, `Synaptics semi-MT`, `Apple bcm5974`, staggered lifts, and `SYN_DROPPED`
- [x] **Alpine `APKBUILD`, Arch `.SRCINFO`, and Nix `flake.nix` (`v0.7.0`)**
- [x] **`SwayOSD` compositor D-Bus backend & Studio OSD selector (`v0.8.0`)**
- [x] **`libFuzzer` CI + OSS-Fuzz-ready targets for `config`, `evdev` & `ipc` (`v0.8.0`)**
- [x] **Multi-distro runtime hardening, `dlopen` `libddcutil`, `glibc 2.35` baseline, `Mutter.DisplayConfig`, and `lintian` + multi-Ubuntu CI (`v0.9.0`)**
- [ ] **Tagged `v1.0.0` stable release**
