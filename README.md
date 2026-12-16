# precislide

**Windows Precision Touchpad & macOS-grade continuous velocity-accelerated sliders, multi-finger gestures, and an artistic GPU telemetry studio for every Linux distro, compositor, and desktop environment.**

Zero-fork C11 background engine (`< 0.35 ms` p99 latency, `0 ms` default raw centroid lag, `< 8 MB` RSS) paired with **`precislide-studio`** (`Rust + Slint` single-binary Obsidian Telemetry Console).

- **Slow glide** -> `~1%` micro-precision adjustments
- **Normal swipe** -> smooth natural scaling
- **Fast flick** -> `0–100%` (or `100–0%`) in a single swipe, without stepped stutter or dropped fast flicks
- **Deep Custom Targets** -> Master Audio (`vol`), **Per-App PipeWire Stream Volume** (`app_vol:focused` / `spotify`), Microphone (`mic`), Panel & **DDC/CI External Monitor Brightness** (`bright`, `bright_ext`), Keyboard LED (`kbd_bright`), **Velocity-Scaled MPRIS Media Scrubbing** (`media_scrub`), Hi-Res Zoom/Scroll, and custom macros

---

## Install Like Any Everyday Linux App

### 1. One-Line User Install (Recommended, With 1-Click Revert)
Installs `precislided`, `precislide-ctl`, `precislide` CLI, and **`precislide Studio`** (downloads the prebuilt GPU binary automatically — no Rust compiler needed), takes a lossless backup snapshot of your current touchpad setup, and adds **`precislide Studio`** + **`Revert precislide Setup`** to your application launcher:

```bash
curl -fsSL https://raw.githubusercontent.com/sky-ruler/precislide/main/scripts/install.sh | bash
```

Then just click **`precislide Studio`** in your app launcher or run:
```bash
precislide               # Opens precislide Studio (Live Stage, Curve Lab, Gesture Matrix, Doctor)
precislide doctor        # Check touchpad access, uinput, PipeWire, DDC/CI monitors & peer daemons
precislide targets       # Inspect live PipeWire streams, displays & media players
precislide revert        # Restores your exact pre-install configuration cleanly anytime
```

### 2. Prerequisites (First-Time Source Build)
- **Arch / CachyOS**: `sudo pacman -S --needed git base-devel pkgconf dbus pipewire libpulse alsa-lib systemd-libs libevdev ddcutil`
- **Debian / Ubuntu**: `sudo apt install git build-essential pkg-config libdbus-1-dev libpipewire-0.3-dev libpulse-dev libasound2-dev libudev-dev libevdev-dev libddcutil-dev`
- **Fedora**: `sudo dnf install git gcc make pkgconf-pkg-config dbus-devel pipewire-devel pulseaudio-libs-devel alsa-lib-devel systemd-devel libevdev-devel libddcutil-dev`
- **Alpine / Void (minimal)**: builds cleanly even with `WITH_DBUS=0 WITH_PIPEWIRE=0 WITH_PULSE=0 WITH_ALSA=0 WITH_UDEV=0 WITH_EVDEV=0 WITH_DDCUTIL=0`!

### 3. Touchpad & Backlight Seat Permissions (`udev`)
If you are on a fresh Linux install and `precislide doctor` reports permission denied on `/dev/input/event*` or `/dev/uinput`, install the seat ACL rules once:
```bash
sudo make install-udev && sudo udevadm control --reload-rules && sudo udevadm trigger
```

---

## Architecture Highlights

- **3-Thread Non-Blocking Engine**: Real-time `evdev` input loop (`EVIOCSCLOCKID` `CLOCK_MONOTONIC`, `libudev` netlink hotplug, `0 ms` raw centroid default) isolated from `pw_thread_loop` PipeWire graph cache, `Hyprland`/`Sway`/`i3`/`X11` focus watchers, and an `eventfd` coalesce-latest worker (`libddcutil` external monitors + `MPRIS2` seek).
- **Zero-Collision Auto-Coexistence (`mode = "auto"`)**: Automatically switches to `hybrid` mode if `InputActions`, `libinput-gestures`, `fusuma`, or `touchegg` is already active, or runs full `1–5F` standalone gesture classification on bare WMs.
- **15-Second Studio Safety Guard**: Any curve or rule changes applied inside `precislide-studio` auto-revert cleanly if not confirmed within 15 seconds.

---

## Presets & Documentation

- User configuration (`~/.config/precislide/config.toml`) seeded automatically or from [presets/config.toml.example](presets/config.toml.example)
- External gesture presets: [KDE Plasma 6 + InputActions](presets/kde-inputactions/README.md) · [Hyprland](presets/hyprland/hyprland-gestures.conf) · [libinput-gestures](presets/libinput-gestures/libinput-gestures.conf) · [Fusuma](presets/fusuma/config.yml)
- Architecture & Engineering Docs: [PROJECT.md](PROJECT.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [COMPATIBILITY.md](COMPATIBILITY.md) · [ROADMAP.md](ROADMAP.md) · [CHANGELOG.md](CHANGELOG.md) · [SECURITY.md](SECURITY.md)

## License

[MIT](LICENSE)
