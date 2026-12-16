# precislide

**Windows Precision Touchpad & macOS-grade continuous velocity-accelerated sliders for every Linux distro, compositor, and desktop environment.**

`precislide` (`precislided` + `precislide-ctl`) is a zero-fork C11 daemon that reads Linux kernel `evdev` multitouch frames directly, applies a $C^1$ cubic smoothstep velocity curve with physical `mm/s` normalization, and drives native audio, brightness, and OSD APIs over persistent connections:

- **Slow glide** -> `~1%` micro-precision adjustments
- **Normal swipe** -> smooth natural scaling
- **Fast flick** -> `0–100%` (or `100–0%`) in a single swipe, without stepped stutter or dropped fast flicks

---

## Why `precislide`

Existing Linux touchpad gesture tools (`InputActions`, `libinput-gestures`, `fusuma`, `touchegg`) trigger discrete commands at interval ticks. Spawning `wpctl`, `pactl`, or `brightnessctl` per tick creates process-spawn lag, IPC races, and jerky jumps.

`precislide` keeps one tiny persistent C daemon connected to:
- **Input**: passive `/dev/input/event*` `evdev` Type-B multitouch (`EVIOCGBIT` capability auto-discovery + `inotify` hotplug for USB/Bluetooth trackpads)
- **Audio**: `libpulse` (PipeWire-Pulse / PulseAudio) -> `alsa` (`libasound` fallback)
- **Brightness**: `kde` (PowerDevil) -> `gnome` (`gsd-power`) -> `systemd-logind` (rootless on Hyprland/Sway/Niri/XFCE/i3) -> direct `sysfs` (OpenRC/runit/Void/Alpine)
- **OSD**: `kde` (`org.kde.osdService`) -> `gnome` (`ShowOSD`) -> `org.freedesktop.Notifications` progress hints (Mako, Dunst, SwayNC, XFCE, MATE)

---

## Quick Start

### 1. Install Dependencies

- **Arch / CachyOS**: `sudo pacman -S gcc make pkgconf dbus libpulse alsa-lib`
- **Debian / Ubuntu**: `sudo apt install build-essential pkg-config libdbus-1-dev libpulse-dev libasound2-dev`
- **Fedora**: `sudo dnf install gcc make pkgconf-pkg-config dbus-devel pulseaudio-libs-devel alsa-lib-devel`
- **Minimal / Alpine / Void (sysfs + evdev only)**: builds cleanly even with `WITH_DBUS=0 WITH_PULSE=0 WITH_ALSA=0`!

### 2. Build, Test & Inspect Hardware

```bash
make
make test
./build/precislided --probe
```

### 3. Safe Try-and-Revert Install (Recommended)

Try `precislide` risk-free—`precislide-setup` snapshots your existing configs & user services first and adds a **1-click desktop launcher (`Revert precislide Setup`)** + CLI revert command:

```bash
./scripts/precislide-setup.sh install   # snapshots original configs -> installs -> enables service
precislide-setup status                 # inspect active snapshot & service state
precislide-setup revert                 # restores exact pre-install configs, binaries & services
```

Or install manually:

```bash
sudo make install
sudo make install-udev   # passive uaccess touchpad + /dev/uinput + video backlight rules
systemctl --user daemon-reload
systemctl --user enable --now precislided.service
precislide-ctl status
```

*(For OpenRC / runit, see `packaging/openrc/` and `packaging/runit/`.)*

### 4. Configuration & Gesture Presets

- Optional config: copy [presets/config.toml.example](presets/config.toml.example) to `~/.config/precislide/config.toml` and reload live with `precislide-ctl reload` (or `kill -HUP`).
- Ready-to-use gesture bindings:
  - [KDE Plasma 6 + InputActions](presets/kde-inputactions/README.md)
  - [Hyprland / wlroots](presets/hyprland/hyprland-gestures.conf)
  - [libinput-gestures (GNOME/XFCE/i3/Sway)](presets/libinput-gestures/libinput-gestures.conf)
  - [Fusuma](presets/fusuma/config.yml)

---

## Documentation

- [PROJECT.md](PROJECT.md) — Vision, scope, and non-negotiables
- [ARCHITECTURE.md](ARCHITECTURE.md) — Dataflow, `SYN_REPORT` anchor latching, cubic smoothstep curve, IPC protocol
- [COMPATIBILITY.md](COMPATIBILITY.md) — Kernel, audio, brightness, OSD, compositor, and distro matrix
- [ROADMAP.md](ROADMAP.md) — Milestones (`v0.2` implemented, `v0.3` universal standalone, `v0.4` DDC/custom, `v1.0` packages)
- [docs/V03_UNIVERSAL_SPEC.md](docs/V03_UNIVERSAL_SPEC.md) — `v0.3` smoothness v2 (`1€` filter, native-unit dispatch, perceptual curves), standalone classifier, `uinput`/`MPRIS2`, full `[[gesture]]` config spec
- [docs/EDGE_CASES_AND_HARDENING.md](docs/EDGE_CASES_AND_HARDENING.md) — Hardware (`SYN_DROPPED`, Semi-MT/Type-A, clickpad wobble), compositor collisions, OLED/multi-card traps, boot-race & security hardening
- [docs/TEST_AND_VALIDATION_PLAN.md](docs/TEST_AND_VALIDATION_PLAN.md) — 5-stage test-train, recorded `evdev` trace corpus, fault injection, sanitizer & latency benchmarks
- [docs/TECH_STACK_AND_STRUCTURE.md](docs/TECH_STACK_AND_STRUCTURE.md) — Long-term tech stack, production folder layout, module DAG, zero-malloc & SemVer maintainer patterns
- [docs/CICD_AND_PACKAGING.md](docs/CICD_AND_PACKAGING.md) — Multi-distro CI/CD, ASan/UBSan sanitizers, trace replay, and release packaging plan
- [SECURITY.md](SECURITY.md) — Vulnerability disclosure & least-privilege boundary policy
- [CHANGELOG.md](CHANGELOG.md) — Version history (`Keep a Changelog` / `SemVer`)
- [AGENTS.md](AGENTS.md) — Maintainer & AI agent engineering invariants
- [CONTRIBUTING.md](CONTRIBUTING.md) — Contributing guide

## License

[MIT](LICENSE)
