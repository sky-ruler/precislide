# KDE Plasma 6 Wayland + InputActions Preset

This preset pairs **Windows 11 + macOS hybrid 3-finger navigation** with **4-finger continuous precision sliders** via `precislided` + `precislide-ctl`.

## Requirements

- KDE Plasma 6 Wayland (`kwin_gestures` / `inputactions-kwin` >= `0.9.2`)
- Passive `evdev` read permission (`packaging/udev/90-precislide.rules` or `input` group membership)
- `dbus-1` and `libpulse` (`pipewire-pulse` or PulseAudio)

## Install Steps

1. Build and install:

```bash
make
sudo make install
sudo make install-udev
```

*(Or install locally into `~/.local` with `PREFIX="$HOME/.local" make install` and update `ExecStart` / `config.yaml` paths accordingly.)*

2. Enable and start the user systemd unit:

```bash
systemctl --user daemon-reload
systemctl --user enable --now precislided.service
precislide-ctl status
```

3. Copy `config.yaml` to `~/.config/inputactions/config.yaml` and reload:

```bash
inputactions config reload
inputactions config issues
```
