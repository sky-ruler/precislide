# precislide

**Everyday multi-finger touchpad gestures and hardware-smooth sliders for every Linux distro, desktop, and compositor.**

Built around a zero-fork C11 `evdev` engine (`< 0.35 ms` p99 latency, `< 8 MB` RSS) paired with **`precislide`** — a clean native-grade customization studio (`Rust + Slint 1.19`).

- **Day-to-day finger control out of the box**: Map **1-to-5 finger swipes, taps, multi-taps, holds, tap-and-drag, pinches, rotations, and pad edge/corner slides** to Volume, Display/Monitor Brightness, App Audio, Keyboard Shortcuts (with click-to-record), Media Controls, Mouse Buttons, Smooth Zoom, or custom shell commands.
- **1-Click Starter Presets & Per-App Rules**: Start with *Essentials*, *macOS Trackpad Feel*, or *Media & Coding*, and customize shortcuts per focused app across **KDE Plasma, GNOME, Hyprland, Sway/i3, Niri, and X11**.
- **True Velocity Sensitivity & Continuous Precision**: Slow slides fine-tune by `1%`; a fast flick sweeps `0–100%` cleanly with zero stepped stutter.

---

## Install, Update & Clean Uninstall

### Debian / Ubuntu / Fedora Packages (GitHub Releases)
Download the latest `.deb`, `.rpm`, or standalone `precislide-studio-linux-x86_64` from [GitHub Releases](https://github.com/sky-ruler/precislide/releases/latest):

```bash
# Ubuntu / Debian / Mint / Pop!_OS (recommended over GUI gdebi on Wayland):
sudo apt install ./precislide_<version>_amd64.deb
systemctl --user daemon-reload && systemctl --user enable --now precislided.service
precislide doctor

# Fedora / RHEL:
sudo dnf install ./precislide-<version>-1.*.rpm
systemctl --user daemon-reload && systemctl --user enable --now precislided.service
```

Release binaries target a portable **`glibc 2.35`** baseline (`Ubuntu 22.04 LTS`+ / `Debian 12`+), load optional `libddcutil` (`brightness_ext`) at runtime via `dlopen()`, and automatically fall back to Studio's bundled software renderer if OpenGL/EGL is unavailable.

### One-Line User Install (With 1-Click Revert)
Installs `precislided`, `precislide-ctl`, `precislide`, **`precislide-studio`**, desktop icon, AppStream metadata, manpages, shell completions, and snapshots your prior setup before touching anything:

```bash
curl -fsSL https://raw.githubusercontent.com/sky-ruler/precislide/main/scripts/install.sh | bash
```

Everyday commands:
```bash
precislide               # Open precislide Studio (Gestures, Per-App Rules, Touch Test, Updates)
precislide update        # Verify SHA256SUMS and install the latest release safely (preserves config)
precislide revert        # One-click restore back to your exact pre-install touchpad setup
precislide uninstall     # Stop daemon and cleanly remove all installed files (--purge deletes config too)
precislide doctor        # Inspect touchpad access, uinput permissions, backends & peer conflicts
```

### Build Dependencies
- **Arch / CachyOS**: `sudo pacman -S --needed git base-devel pkgconf dbus pipewire libpulse alsa-lib systemd-libs libevdev`
- **Debian / Ubuntu**: `sudo apt install git build-essential pkg-config libdbus-1-dev libpipewire-0.3-dev libpulse-dev libasound2-dev libudev-dev libevdev-dev`
- **Fedora**: `sudo dnf install git gcc make pkgconf-pkg-config dbus-devel pipewire-devel pulseaudio-libs-devel alsa-lib-devel systemd-devel libevdev-devel`
- **Alpine / Void (minimal)**: builds cleanly with `WITH_DBUS=0 WITH_PIPEWIRE=0 WITH_PULSE=0 WITH_ALSA=0 WITH_UDEV=0 WITH_EVDEV=0 WITH_DDCUTIL=0`

### Touchpad & `uinput` Seat Permissions (`udev`)
`packaging/udev/60-precislide.rules` runs at priority `< 73` (before systemd's `73-seat-late.rules`) so active local desktop seats get rootless ACL access to touchpads and `/dev/uinput` without adding your user to the broad `input` group. If `precislide doctor` flags permissions, run:
```bash
sudo make install-udev && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input --action=change && sudo udevadm trigger --subsystem-match=misc --action=change
```

---

## Architecture Highlights

- **Non-Blocking Multi-Thread Core**: Real-time `evdev` input thread isolated from `pw_thread_loop` PipeWire stream cache, native Hyprland/Sway/Niri/KDE/GNOME/X11 focus watchers, and an `eventfd` coalesce-latest worker (`libddcutil` + `MPRIS2`).
- **Auto-Coexistence & 15s Safety Guard**: Switches cleanly between full standalone gestures and hybrid mode alongside `InputActions`, `libinput-gestures`, or `fusuma`. Changes saved in Studio auto-revert cleanly if unconfirmed within 15 seconds.

---

## Documentation & License

- [PROJECT.md](PROJECT.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [COMPATIBILITY.md](COMPATIBILITY.md) · [ROADMAP.md](ROADMAP.md) · [CHANGELOG.md](CHANGELOG.md) · [SECURITY.md](SECURITY.md)
- [MIT License](LICENSE)
