# `precislide` Compatibility Matrix

Goal: **Zero hard lock-in** to any single Linux distribution, init system, display server, desktop environment, compositor, audio daemon, or touchpad vendor.

Legend:
- **Implemented (v0.1)**: Running and verified in the `src/prototype/` baseline.
- **Planned (v0.2 / v0.3 / v0.4)**: Designed architecture target (see `ROADMAP.md`).

---

## 1. Touchpad Hardware & Kernel Drivers

`precislide` speaks standard Linux `evdev` (`<linux/input.h>`) Type-B multitouch, requiring **kernel >= 4.x** (practically every maintained Linux system).

| Hardware / Driver Class | Detection Strategy | Status |
| --- | --- | --- |
| `i2c-hid` touchpads (ELAN, Synaptics, Cirque, Goodix, Microsoft Precision) | `ABS_MT_POSITION_X/Y` + `INPUT_PROP_POINTER` (`!INPUT_PROP_DIRECT`) | v0.1 (`Touchpad`/`ELAN06FA`), v0.2 full capability bitmask |
| `psmouse` (Synaptics RMI4, ALPS, Elantech PS/2) | Same `evdev` MT Type-B capability probe | v0.2 capability probe |
| Apple Trackpads (`bcm5974`, Magic Trackpad USB/BT `hid-magicmouse`) | Capability bitmask + multiple device watch + BT hotplug (`inotify`/`udev`) | Planned (v0.2–v0.3) |
| Small vs Large Trackpads (resolution normalization) | Read `input_absinfo.resolution` (units/mm); fallback to normalized `[min..max]` span | v0.1 fallback, v0.2 `units/mm` |

**Permissions**:
- Read-only passive access to `/dev/input/event*` via:
  - Membership in `input` group (standard across Arch/CachyOS, Debian/Ubuntu, Fedora, Void, Alpine), **or**
  - Provided `udev` tag (`TAG+="uaccess"`) for active local seat user without manual group edits (planned in `packaging/udev/`).

---

## 2. Audio Backends

| Backend | Target Systems | Library / API | Status |
| --- | --- | --- | --- |
| **PulseAudio / PipeWire-Pulse** | PipeWire (`pipewire-pulse`), PulseAudio on Arch, CachyOS, Fedora, Ubuntu, Debian, openSUSE, Void | `libpulse` (`pa_threaded_mainloop`, `@DEFAULT_SINK@`, auto-unmute on raise) | **Implemented (v0.1)** |
| **Native PipeWire** | PipeWire setups running without `pipewire-pulse` | `libpipewire-0.3` / WirePlumber default sink node | Planned (v0.2–v0.3) |
| **ALSA Mixer** | Minimal X11/Wayland systems without PipeWire or PulseAudio (Alpine, Void, Devuan, Artix) | `libasound` (`snd_mixer_selem_*` Master/PCM) | Planned (v0.2) |

---

## 3. Brightness Backends

Ordered auto-probe ensures instant zero-root adjustment everywhere:

| Priority | Backend | Target Systems | Mechanism | Status |
| --- | --- | --- | --- | --- |
| 1 | **KDE PowerDevil** | KDE Plasma 5 & 6 (Wayland & X11) | Session D-Bus `org.kde.Solid.PowerManagement` | **Implemented (v0.1)** |
| 2 | **GNOME Settings Daemon** | GNOME Shell (Wayland & X11), Budgie | Session D-Bus `org.gnome.SettingsDaemon.Power.Screen` | Planned (v0.2) |
| 3 | **`systemd-logind`** | Hyprland, Sway, Niri, River, Wayfire, COSMIC, XFCE, LXQt, i3 (any systemd distro, zero `video` group needed) | System D-Bus `org.freedesktop.login1.Session.SetBrightness` | Planned (v0.2) |
| 4 | **Direct `sysfs`** | OpenRC / `runit` / `dinit` / Artix / Void / Alpine / Gentoo (non-systemd) | Direct persistent fd / write to `/sys/class/backlight/*/brightness` + `udev` `video` rule | Planned (v0.2) |
| 5 | **External Monitors (DDC/CI)** | Desktop monitors & docked laptops | `libddcutil` async worker thread | Planned (v0.4) |

---

## 4. On-Screen Display (OSD) Backends

| Backend | Target Environments | Mechanism | Status |
| --- | --- | --- | --- |
| **KDE Plasma OSD** | KDE Plasma 5 & 6 | Session D-Bus `org.kde.osdService` (`volumeChanged`, PowerDevil auto-OSD) | **Implemented (v0.1)** |
| **GNOME Shell OSD** | GNOME | Session D-Bus `org.gnome.Shell.ShowOSD` | Planned (v0.2) |
| **`org.freedesktop.Notifications`** | Mako, Dunst, SwayNC, XFCE Notifyd, MATE, Cinnamon, COSMIC | `libdbus-1` synchronous replace-ID + `value` int hint (progress bar) | Planned (v0.2) |
| **SwayOSD / Wob** | Hyprland, Sway, wlroots compositors | Persistent pipe / D-Bus / non-blocking socket | Planned (v0.2) |
| **Silent (`none`)** | Minimal / bar-driven setups (Waybar, Polybar, Eww) | Rely on compositor bar updates only | Planned (v0.2) |

---

## 5. Display Servers, Compositors & Gesture Integrators

`precislide` works across **Wayland AND X11** because kernel `evdev`, `libpulse`, `D-Bus`, `logind`, and `sysfs` are display-server agnostic:

| Environment | Integration Method | Status |
| --- | --- | --- |
| **KDE Plasma 6 Wayland** | `InputActions` (`on: begin` / `on: end_cancel`) | **Implemented (v0.1 preset)** |
| **Hyprland / Sway / Niri / Wayfire / COSMIC** | Compositor gesture plugin/bindings OR `libinput-gestures` / `fusuma` OR Standalone Mode | Presets planned (v0.2); Standalone (v0.3) |
| **GNOME (Wayland / X11)** | `touchegg` / `fusuma` / `libinput-gestures` OR Standalone Mode | Planned (v0.2–v0.3) |
| **X11 Desktops (XFCE, i3, bspwm, Cinnamon, MATE)** | `touchegg` / `libinput-gestures` OR Standalone Mode | Planned (v0.2–v0.3) |

---

## 6. Distributions & Init Systems

| Category | Targets | Packaging / Build Plan |
| --- | --- | --- |
| **Distros** | Arch, CachyOS, EndeavourOS, Debian, Ubuntu, Linux Mint, Pop!\_OS, Fedora, RHEL/CentOS, openSUSE, Void, Alpine, Gentoo, NixOS | Standard `meson`/`CMake` build with optional `pkg-config` backend detection (`libpulse`, `libdbus-1`, `libasound`, `libpipewire-0.3`) |
| **Init Systems** | `systemd --user` (v0.1 provided), OpenRC, `runit`, `s6`, `dinit`, XDG `.desktop` autostart | Service templates under `packaging/` |
| **Distro Packages** | Arch AUR `PKGBUILD`, `.deb`, `.rpm`, Nix flake, Void template, Alpine `APKBUILD` | Planned in v1.0 |
