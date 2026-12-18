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
- Read-only passive access to `/dev/input/event*` (`ID_INPUT_TOUCHPAD=1`) and `/dev/uinput` (`OPTIONS+="static_node=uinput"`) via:
  - Provided `udev` priority-`60` rule (`packaging/udev/60-precislide.rules`, running before systemd `73-seat-late.rules`) granting active local seat ACLs (`TAG+="uaccess"`) without adding your user to the broad `input` group (`sudo make install-udev`).
  - Optional keyboard DWT (`[kbd_dwt]`): passive keyboard keystroke monitoring stays restricted by kernel policy; if keyboard DWT suppression during rapid typing is desired, add your user to `input` (touchpads work 100% rootlessly either way).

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
| 2 | **GNOME DisplayConfig / SettingsDaemon** | GNOME 49/50+ (`Mutter.DisplayConfig`) & GNOME 42–46 (`gsd-power`), Budgie | Session D-Bus `org.gnome.Mutter.DisplayConfig` (`Backlight` / `SetBacklight`) & fallback `org.gnome.SettingsDaemon.Power.Screen` | **Implemented (v0.2 / v0.9)** |
| 3 | **`systemd-logind`** | Hyprland, Sway, Niri, River, Wayfire, COSMIC, XFCE, LXQt, i3 (any systemd distro, zero `video` group needed) | System D-Bus `org.freedesktop.login1.Session.SetBrightness` | **Implemented (v0.2)** |
| 4 | **Direct `sysfs`** | OpenRC / `runit` / `dinit` / Artix / Void / Alpine / Gentoo (non-systemd) | Direct persistent fd / write to `/sys/class/backlight/*/brightness` + `udev` `video` rule | **Implemented (v0.2)** |
| 5 | **External Monitors (DDC/CI)** | Desktop monitors & docked laptops | Runtime `dlopen()` (`libddcutil.so.5/.4/.3`) async worker thread (`bright_ext`, optional runtime dep) | **Implemented (v0.4 / v0.9)** |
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
| **GNOME (Wayland / X11)** | GNOME `Mutter.DisplayConfig` + `ShowOSD`, `GNOME Safe` preset (avoids native 3F overlap), plus optional `Focused Window D-Bus` extension for per-app rules | **Implemented** |
| **X11 / Non-`graphical-session` Desktops (XFCE, i3, LXQt, Cinnamon, MATE)** | Hardened `libX11` `_NET_ACTIVE_WINDOW` / `WM_CLASS` focus watcher + `precislide-daemon.desktop` XDG autostart fallback (`autostart-ensure`) | **Implemented** |

*(Note: Wayland compositors without a native focus IPC protocol — e.g. River, Labwc, Wayfire, COSMIC — run all gestures/sliders cleanly but omit per-app `when.app` matching until `ext_foreign_toplevel_list` / `zwlr_foreign_toplevel_manager_v1` support lands.)*

---

## 6. Distributions & Init Systems

| Category | Targets | Packaging / Build Plan |
| --- | --- | --- |
| **Distros** | Arch, CachyOS, EndeavourOS, Debian, Ubuntu, Linux Mint, Pop!\_OS, Fedora, RHEL/CentOS, openSUSE, Void, Alpine (`musl`), Gentoo, NixOS, Silverblue/Bazzite | Portable C11 + `Makefile` + `Meson` (CI covers Ubuntu/Arch/Fedora/Alpine `musl`) |
| **Init Systems** | `systemd --user`, OpenRC, `runit`, `s6`, `dinit`, XDG `.desktop` autostart | Service templates under `packaging/` |
| **Distro Packages** | `.deb`, `.rpm` (`fc45` + debuginfo), standalone `precislide-studio`, Arch `PKGBUILD` | **Automated GitHub Releases (v0.6)**; Nix/Void/APK planned |
