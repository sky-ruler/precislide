# precislide

**Windows Precision Touchpad & macOS-grade continuous velocity-accelerated sliders for Linux.**

`precislide` is a lightweight, zero-fork C daemon (`evdev` -> cubic velocity curve -> native audio/backlight/OSD backends) that turns multi-finger touchpad glides and flicks into **buttery-smooth continuous controls**:

- **Slow glide** -> `~1%` micro-precision adjustments
- **Normal swipe** -> natural proportional scaling
- **Fast flick** -> smooth `0–100%` (or `100–0%`) in a single swipe, without dropped events or shell-spawn lag

> **Project Status**: **v0.1 Prototype Seeded & Roadmap Framed.**  
> The core `evdev` + cubic smoothstep + persistent `libpulse`/`libdbus-1` daemon has been proven on live hardware (CachyOS / KDE Plasma 6 / PipeWire / `InputActions`). We are actively evolving it into a universal, cross-distro, cross-DE project.

---

## Why `precislide` Exists

Most Linux touchpad gesture utilities (`InputActions`, `libinput-gestures`, `fusuma`, `touchegg`) are designed around **discrete actions**. Using them to run `wpctl`, `pactl`, or `brightnessctl` on interval ticks creates:
- Stepped jumps and visual stutter
- Process-spawn overhead and race conditions during fast swipes
- Either sluggish slow swipes or uncontrollable fast jumps

`precislide` fixes this by keeping **one tiny persistent C daemon** connected directly to kernel `evdev` multitouch slots, audio, backlight, and OSD APIs — computing sub-percent smoothstep velocity deltas at your touchpad's native reporting rate (`~140 Hz`).

---

## Target Compatibility

Designed to scale cleanly across the Linux ecosystem (see [COMPATIBILITY.md](COMPATIBILITY.md) and [ROADMAP.md](ROADMAP.md)):

| Layer | Planned & Current Support |
| --- | --- |
| **Distros** | Arch / CachyOS, Debian / Ubuntu, Fedora, openSUSE, Void, Alpine, Gentoo, NixOS |
| **Display / Compositors** | KDE Plasma 6/5, GNOME, Hyprland, Sway, Niri, River, Wayfire, COSMIC, X11 (XFCE, i3, Cinnamon, MATE) |
| **Init Systems** | `systemd --user`, OpenRC, `runit`, `dinit`, standalone session autostart |
| **Audio** | PipeWire-Pulse / PulseAudio (`libpulse`), native PipeWire (`libpipewire` planned), ALSA (`libasound` planned) |
| **Brightness** | KDE PowerDevil (`org.kde.Solid.PowerManagement`), GNOME Power D-Bus (planned), `systemd-logind` (planned), direct `sysfs` (planned), `libddcutil` external monitors (planned) |
| **OSD** | Plasma OSD (`org.kde.osdService`), GNOME Shell OSD, SwayOSD / Wob / `libnotify` progress hints (planned) |
| **Gesture Integrators** | `InputActions`, Hyprland/Sway bindings, `libinput-gestures`, `fusuma`, `touchegg`, plus planned standalone mode |

---

## Repository Map

- [PROJECT.md](PROJECT.md) — Mission, core philosophy, scope, and baseline invariants
- [ARCHITECTURE.md](ARCHITECTURE.md) — Dataflow, `evdev` frame state machine, velocity curve math, and modular C interfaces
- [COMPATIBILITY.md](COMPATIBILITY.md) — Universal Linux matrix (kernels, drivers, audio, backlight, OSD, DEs, distros)
- [ROADMAP.md](ROADMAP.md) — Milestone plan from v0.1 prototype to v1.0 universal release
- [AGENTS.md](AGENTS.md) — Engineering invariants and conventions for contributors and AI agents
- [CONTRIBUTING.md](CONTRIBUTING.md) — How to build, test, and contribute
- `src/prototype/` — Verified v0.1 C prototype (`gesture-sliderd.c`, `gesture-ctl.c`)
- `presets/` — Companion desktop gesture configurations (e.g., KDE Plasma 6 + `InputActions`)
- `packaging/` — Systemd unit template & upcoming distro packaging (`udev`, `PKGBUILD`, OpenRC)

---

## Quick Prototype Build (v0.1 Baseline)

Currently targets KDE Plasma 6 + PipeWire/PulseAudio + `libdbus-1`:

```bash
make
```

See [presets/kde-inputactions/README.md](presets/kde-inputactions/README.md) for wiring the v0.1 prototype with `InputActions` on KDE Plasma 6 Wayland, and ensure your user belongs to the `input` group so `/dev/input/event*` can be read passively.

---

## License

Licensed under the [MIT License](LICENSE).
