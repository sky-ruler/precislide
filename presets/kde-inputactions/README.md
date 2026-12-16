# KDE Plasma 6 Wayland + InputActions Preset

This preset pairs **Windows 11 + macOS hybrid 3-finger navigation** with **4-finger continuous precision sliders** via the v0.1 prototype (`gesture-sliderd` + `gesture-ctl`).

## Requirements

- KDE Plasma 6 Wayland (`kwin_gestures` / `inputactions-kwin` >= `0.9.2`)
- User added to the `input` group (`sudo usermod -aG input "$USER"`, followed by a fresh login)
- `libdbus-1` and `libpulse` (`pipewire-pulse` or PulseAudio)

## Install Steps

1. Build and install binaries (either system-wide `/usr/local/bin` or `~/.local/bin`):

```bash
make
PREFIX="$HOME/.local" make install
```

2. Install and start the user systemd unit (update `ExecStart` if installed to `~/.local/bin`):

```bash
mkdir -p ~/.config/systemd/user
cp packaging/systemd/gesture-sliderd.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now gesture-sliderd.service
```

3. Copy `config.yaml` to `~/.config/inputactions/config.yaml` (updating `gesture-ctl` path if using `~/.local/bin`), then reload:

```bash
inputactions config reload
inputactions config issues
```
