# Contributing to `precislide`

Thank you for helping bring Precision-grade continuous touchpad sliders to all of Linux!

## Before You Start

1. Read [PROJECT.md](PROJECT.md) for project scope and non-goals.
2. Read [ARCHITECTURE.md](ARCHITECTURE.md) and [AGENTS.md](AGENTS.md) for hard architectural invariants (especially **zero `fork()`/`exec()` in hot paths**, **SYN_REPORT frame coherency**, and **portable C11**).
3. Check [COMPATIBILITY.md](COMPATIBILITY.md) and [ROADMAP.md](ROADMAP.md) to align with active milestones.

## Good Areas to Contribute

- **Backend Adapters**: Adding/testing GNOME D-Bus, `systemd-logind` backlight, `sysfs` backlight, ALSA mixer, SwayOSD, or `org.freedesktop.Notifications` OSD backends.
- **Hardware Calibration & Quirks**: Testing `ABS_MT_POSITION_X/Y` and `resolution` (`units/mm`) reporting across Synaptics, Apple `bcm5974`, Goodix, Cirque, and newer ELAN touchpads.
- **Packaging**: Writing clean `meson.build`, `udev` rules, Arch `PKGBUILD`, Debian/Fedora specs, OpenRC/runit scripts, and Nix flakes.
- **Testing**: Reproducible `evdev` trace capture/replay tests verifying smoothstep output and watchdog behavior without requiring physical hardware in CI.

## Pull Request Expectations

- Keep PRs focused on a single subsystem or milestone goal.
- Build cleanly with C11 warnings enabled (`-Wall -Wextra`).
- Document any new environment variables, CLI flags, config keys, or runtime permissions (`udev`, `input`/`video` groups, D-Bus interfaces) in `COMPATIBILITY.md` and `README.md`.
- Note exact hardware/distro/DE tested in your PR description.
