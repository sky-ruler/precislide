# `precislide` Compatibility Matrix

Goal: **Zero hard lock-in** to any single Linux distribution, init system, display server, desktop environment, compositor, audio daemon, or touchpad vendor.

Legend:
- **Implemented (`v0.1`–`v0.8`)**: Built, tested, and shipping in the repository.
- **Planned (`v0.9+` / `v1.0`)**: Future ecosystem additions (see `ROADMAP.md`).

---

## 1. Touchpad Hardware & Kernel Drivers

`precislide` speaks standard Linux `evdev` (`<linux/input.h>`) Type-B multitouch, requiring **kernel >= 4.x** (practically every maintained Linux system).

| Hardware / Driver Class | Detection Strategy | Status |
| --- | --- | --- |
| `i2c-hid` touchpads (ELAN, Synaptics, Cirque, Goodix, Microsoft Precision) | `ABS_MT_POSITION_X/Y` + `INPUT_PROP_POINTER` (`!INPUT_PROP_DIRECT`) | **Implemented (v0.2)** |
| `psmouse` (Synaptics RMI4, ALPS, Elantech PS/2) | Same `evdev` MT Type-B capability probe | **Implemented (v0.2)** |
| Apple Trackpads (`bcm5974`, Magic Trackpad USB/BT `hid-magicmouse`) | Capability bitmask + multi-device watch + `/dev/input` `inotify` hotplug | **Implemented (v0.2)** |
| Small vs Large Trackpads (resolution normalization) | Read `input_absinfo.resolution` (`units/mm`); fallback to `[min..max]` span | **Implemented (v0.2)** |

**Permissions**:
- Read-only passive access to `/dev/input/event*` via:
  - Membership in `input` group (standard across Arch/CachyOS, Debian/Ubuntu, Fedora, Void, Alpine), **or**
  - Provided `udev` tag (`TAG+="uaccess"`) in `packaging/udev/90-precislide.rules` for active local seat access without manual group edits (`sudo make install-udev`).

---

## 2. Audio Backends

| Backend | Target Systems | Library / API | Status |
| --- | --- | --- | --- |
| **Native PipeWire** | Modern PipeWire setups (`master`, `mic`, `app_vol` per-stream routing) | `libpipewire-0.3` (`pw_thread_loop`, default sink & stream node cache) | **Implemented (v0.4+)** |
| **PulseAudio / PipeWire-Pulse** | PipeWire (`pipewire-pulse`), PulseAudio on Arch, CachyOS, Fedora, Ubuntu, Debian, openSUSE, Void | `libpulse` (`pa_threaded_mainloop`, `@DEFAULT_SINK@`, auto-unmute on raise) | **Implemented (v0.1+)** |
| **ALSA Mixer** | Minimal X11/Wayland systems without PipeWire or PulseAudio (Alpine, Void, Devuan, Artix) | `libasound` (`snd_mixer_selem_*` Master/PCM) | **Implemented (v0.2+)** |

---

## 3. Brightness Backends

Ordered auto-probe ensures instant zero-root adjustment everywhere:

| Priority | Backend | Target Systems | Mechanism | Status |
| --- | --- | --- | --- | --- |
| 1 | **KDE PowerDevil** | KDE Plasma 5 & 6 (Wayland & X11) | Session D-Bus `org.kde.Solid.PowerManagement` | **Implemented (v0.1)** |
| 2 | **GNOME Settings Daemon** | GNOME Shell (Wayland & X11), Budgie | Session D-Bus `org.gnome.SettingsDaemon.Power.Screen` | **Implemented (v0.2)** |
| 3 | **`systemd-logind`** | Hyprland, Sway, Niri, River, Wayfire, COSMIC, XFCE, LXQt, i3 (any systemd distro, zero `video` group needed) | System D-Bus `org.freedesktop.login1.Session.SetBrightness` | **Implemented (v0.2)** |
| 4 | **Direct `sysfs`** | OpenRC / `runit` / `dinit` / Artix / Void / Alpine / Gentoo (non-systemd) | Direct persistent fd / write to `/sys/class/backlight/*/brightness` + `udev` `video` rule | **Implemented (v0.2)** |
| 5 | **External Monitors (DDC/CI)** | Desktop monitors & docked laptops | `libddcutil` async worker thread (`bright_ext`) | **Implemented (v0.4+)** |
| 6 | **Keyboard Backlight** | Laptop keyboard LEDs (`kbd_bright`) | `UPower.KbdBacklight` D-Bus + `/sys/class/leds/*::kbd_backlight` | **Implemented (v0.4+)** |

---

## 4. On-Screen Display (OSD) Backends

| Backend | Target Environments | Mechanism | Status |
| --- | --- | --- | --- |
| **KDE Plasma OSD** | KDE Plasma 5 & 6 | Session D-Bus `org.kde.osdService` (`volumeChanged`, PowerDevil auto-OSD) | **Implemented (v0.1)** |
| **GNOME Shell OSD** | GNOME | Session D-Bus `org.gnome.Shell.ShowOSD` | **Implemented (v0.2)** |
| **`org.freedesktop.Notifications`** | Mako, Dunst, SwayNC, XFCE Notifyd, MATE, Cinnamon, COSMIC | `libdbus-1` synchronous replace-ID + `value` int hint (progress bar) | **Implemented (v0.2)** |
| **Wob (`WOBSOCK`)** | Sway, Hyprland, Niri, River, Wayfire (`wlr-layer-shell`) | Non-blocking `O_WRONLY \| O_NONBLOCK` FIFO line write (`< 2 us`) | **Implemented (v0.7)** |
| **SwayOSD** | Sway, Hyprland, River (`swayosd-server`) | Zero-fork Session D-Bus `org.erikreider.swayosd-server` `HandleAction` (`CUSTOM-PROGRESS`) | **Implemented (v0.8)** |
| **Silent (`none`)** | Minimal / bar-driven setups (Waybar, Polybar, Eww) | Config `osd = "none"` | **Implemented (v0.2)** |

---

## 5. Display Servers, Compositors & Gesture Integrators

`precislide` works across **Wayland AND X11** because kernel `evdev`, `libpulse`, `D-Bus`, `logind`, and `sysfs` are display-server agnostic:

| Environment | Integration Method | Status |
| --- | --- | --- |
| **KDE Plasma 6 Wayland** | `InputActions` preset + KWin D-Bus Scripting window focus + `standalone`/`hybrid`/`ipc_only` | **Implemented** |
| **Hyprland / Sway / Niri** | Native socket/IPC focus watchers + built-in standalone `1F`–`5F` & `uinput` + presets | **Implemented** |
| **GNOME (Wayland / X11)** | GNOME Shell D-Bus focus watcher + standalone `uinput` + presets | **Implemented** |
| **X11 Desktops (XFCE, i3, bspwm, Cinnamon, MATE)** | Native X11/`_NET_WM` focus & `standalone` `uinput` + `libinput-gestures`/`fusuma` presets | **Implemented** |

---

## 6. Distributions & Init Systems

| Category | Targets | Packaging / Build Plan |
| --- | --- | --- |
| **Distros** | Arch, CachyOS, EndeavourOS, Debian, Ubuntu, Linux Mint, Pop!\_OS, Fedora, RHEL/CentOS, openSUSE, Void, Alpine (`musl`), Gentoo, NixOS, Silverblue/Bazzite | Portable C11 + `Makefile` + `Meson` (CI covers Ubuntu/Arch/Fedora/Alpine `musl`) |
| **Init Systems** | `systemd --user`, OpenRC, `runit`, `s6`, `dinit`, XDG `.desktop` autostart | Service templates under `packaging/` |
| **Distro Packages** | `.deb`, `.rpm` (`fc45` + debuginfo), standalone `precislide-studio`, Arch `PKGBUILD` | **Automated GitHub Releases (v0.6)**; Nix/Void/APK planned |
