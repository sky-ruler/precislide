# Changelog

All notable changes to `precislide` will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Planned (`v1.0`)
- Tagged `v1.0.0` stable release once multi-distro packaging & fuzz corpus stabilize across releases

## [0.9.1] - 2026-12-18

### Fixed
- **Debian Packaging & `lintian` Policy (`scripts/package-deb.sh`, `.github/workflows/ci.yml`)**: Included compressed `/usr/share/doc/precislide/changelog.gz` & `CHANGELOG.md.gz`, added manpage symlinks for `precislide-ctl`/`precislide-setup`/`precislide-studio`, removed empty `prerm`, and updated `lintian --tag-display-limit 0` in CI.

## [0.9.0] - 2026-12-18

### Fixed & Improved (Ubuntu / Multi-Distro Production Hardening)
- **Rootless `udev` Priority (`packaging/udev/60-precislide.rules`)**: Renamed `90-precislide.rules` -> `60-precislide.rules` so `TAG+="uaccess"` executes *before* systemd's `73-seat-late.rules`, added `OPTIONS+="static_node=uinput"`, changed `backlight`/`leds` rules to `ACTION=="add|change"`, and enhanced `precislide doctor` with explicit `[kbd_dwt]` reporting.
- **Zero-Link `libddcutil` (`src/backends/bright/bright_ddc.c`)**: Refactored external monitor brightness into runtime `dlopen()` (`libddcutil.so.5`, `.so.4`, `.so.3`) with `"DDIN"` ABI marker validation — zero hard `NEEDED libddcutil.so.*` dependency and zero `libddcutil-dev` compile requirement.
- **Portable `glibc 2.35` Release Baseline & Hardened `.deb`/`.rpm` (`.github/workflows/`, `scripts/package-*.sh`)**: Moved Ubuntu `.deb` & `precislide-studio` release builds onto `ubuntu:22.04`, fixed `0700 -> 0755` `.deb` root staging directory permissions, stripped ELFs, gzipped manpages, installed Debian copyright + `DEBIAN/conffiles` + `prerm`/`postrm` + targeted `udevadm trigger`, moved `libddcutil` to `Suggests:`, bundled `precislide-studio` into Fedora `.rpm`, and added `lintian`, GLIBC `<= 2.35`, and multi-Ubuntu (`22.04` / `24.04` / `26.04`) `.deb` install gates in CI.
- **GNOME 49/50+ `Mutter.DisplayConfig` Brightness (`src/backends/bright/bright_gnome.c`)**: Added `org.gnome.Mutter.DisplayConfig` (`Backlight` `(uaa{sv})` + `SetBacklight`) alongside legacy `gsd-power` for GNOME 42–50+, verified in `tests/test_osd_dbus.c`.
- **Reload UAF / Singleton Clobber Fix (`src/daemon/main.c`)**: Fixed `WORKER_JOB_INIT_DDC` destroying `st->bright_ext` *before* probing the next external monitor instance under `ext_mu`.
- **Studio Resilience & System Package Mode (`studio/`, `scripts/precislide-setup.sh`)**: Added automatic software renderer fallback (`SLINT_BACKEND=winit-software`) + `set_xdg_app_id("precislide-studio")`, `/usr/bin` `.deb`/`.rpm` package-owner awareness in `precislide-setup`, `restart` on active upgrades, `"GNOME Safe"` preset + 3-finger overlap hint, hardened `ctx.c` X11 error handlers / `WM_CLASS` / 64-bit `_NET_WM_PID`, and `precislide-daemon.desktop` XDG autostart fallback (`autostart-ensure`).

## [0.8.0] - 2026-12-18

### Added & Improved
- **Compositor-Native `SwayOSD` D-Bus Backend (`src/backends/osd/osd_swayosd.c`)**: Added zero-fork `org.erikreider.swayosd-server` (`/org/erikreider/swayosd`) `HandleAction` integration using `"CUSTOM-PROGRESS"`, `"CUSTOM-ICON"`, and `"CUSTOM-PROGRESS-TEXT"` flags without mutating hardware volume/brightness twice; registered automatically ahead of `wob` and `notify` in `osd_registry.c`.
- **Studio OSD Preference Selector (`studio/`)**: Exposed `[backends].osd` (`Auto | KDE | GNOME | SwayOSD | Wob | Notify | Off`) in `precislide-studio` Hardware Health & Safety alongside lossless preservation in `config_mgr.rs`.
- **Continuous `libFuzzer` + Sanitizer Suite (`tests/fuzz/`)**:
  - Refactored `src/config/config.c` around shared zero-I/O `parse_toml_buffer()` + `ps_config_load_string()` (replacing undefined-overflow `atoi()`/`atof()` calls with `safe_atoi()`/`safe_atof()` via `strtol`/`strtod`).
  - Extracted `ps_ipc_parse_stream_op()` and exact-delimiter `cmd_prefix_eq()` validation in `src/ipc/ipc.c` (`daemon/main.c`).
  - Added `LLVMFuzzerTestOneInput` targets for `config`, `evdev`, and `ipc`, a curated seed corpus under `tests/fuzz/corpus/`, standalone regression driver `fuzz_driver.c` wired into `make test` & `meson test`, SwayOSD D-Bus wire verification in `tests/test_osd_dbus.c`, and a `clang` `-fsanitize=fuzzer,address,undefined` CI gate (`make fuzz`).

## [0.7.0] - 2026-12-17

### Added
- **Zero-Fork `Wob` Wayland Overlay Bar OSD (`src/backends/osd/osd_wob.c`)**: Added pure-POSIX non-blocking FIFO output via `$WOBSOCK` / `$XDG_RUNTIME_DIR/wob.sock` for Sway, Hyprland, Niri, River, and Wayfire — zero dependencies and `< 2 us` overhead (works in zero-dependency minimal builds too).
- **Multi-Vendor Kernel `input_event` Replay Suite (`tests/test_replay.c`)**: Verified real binary event sequences across `ELAN06FA` (`0 -> 100%` fast flick vs gentle micro precision), `Synaptics semi-MT` (rejecting spurious 2F rotate & `>2F` pinch while tracking 3F swipes), `Apple bcm5974` clickpad stabilization + Bluetooth gap clamping, staggered `4->3->1->0` tap lifts, `SYN_DROPPED` recovery, 3F/5F IPC anchors, and live POSIX `Wob` FIFO output in both `Makefile` and `meson.build`.
- **Cross-Distro Packaging Parity**: Added Alpine [`packaging/alpine/APKBUILD`](packaging/alpine/APKBUILD), Arch [`packaging/arch/.SRCINFO`](packaging/arch/.SRCINFO), and Nix [`flake.nix`](flake.nix).

### Fixed
- **Classifier `SETTLE -> EVALUATE` Transition (`src/gesture/classifier.c`)**: Preserved initial touchdown anchor coordinates and `locked_fingers` when graduating from `SETTLE` without a finger-count change, preventing missed initial swipe travel and ensuring staggered finger lifts right at `settle_window_ms` still trigger 4F taps.
- **Multi-Finger External IPC Anchor & Lift Detection (`src/input/evdev_input.c`, `src/daemon/main.c`)**: Generalized `anchor_pending` and `PS_INPUT_EV_TOOL_LIFT` across `3F`/`4F`/`5F` multi-finger touchdowns and ensured clean slider end on zero-finger frames.

## [0.6.4] - 2026-12-17

### Performance, UX & Reliability
- **On-Demand Stream Telemetry & Reconnect Hardening (`studio/src/ipc_client.rs`, `studio/src/main.rs`)**: Subscribed to high-frequency touchpad point JSON frames only when the user opens Live Touch Test or Hardware Calibration, detected broken IPC writes immediately for seamless daemon reconnects, and computed `pad_aspect` from live millimeter hardware dimensions (`w_mm / h_mm`).
- **Context-Filtered Motion Directions (`studio/ui/main.slint`, `studio/src/main.rs`)**: Filtered Inspector direction chips specifically per `swipe` (`Up/Down`, `Left/Right`, `Up`, `Down`, `Left`, `Right`, `Any`), `pinch` (`In & Out`, `Pinch In`, `Spread Out`), and `rotate` (`CW & CCW`, `Clockwise`, `Counter-CW`) with automatic direction normalization when switching motion types.
- **Single-Pass Atomic Uninstall (`scripts/precislide-setup.sh`) & Config Leak Soak (`tests/test_config.c`)**: Eliminated duplicate `systemctl --user daemon-reload` / cache updates during `precislide uninstall`, and ran `500x` `config_load` + `validate` iterations under `ASan+UBSan`.

## [0.6.3] - 2026-12-17

### Performance & Reliability
- **Sub-1% PipeWire/PulseAudio smoothing & 60 Hz OSD pacing (`src/daemon/main.c`)**: Extracted shared `apply_audio_slider()` delivering continuous fractional `0.20%` hardware volume steps (`native_max = 65536`) and rate-limiting OSD D-Bus flushes (`>= 16ms` during motion + exact final value on release) so rapid `0 -> 100%` swipes never choke Plasma/GNOME OSD queues.
- **IPC Dead-Zone Recovery (`src/daemon/main.c`)**: Removed the `quad_down`-only restriction on `PS_IPC_START` anchor delta recovery so 3F/5F external IPC triggers recover entry motion identically to 4F triggers.
- **Collision-Free Coexistence (`src/config/config.c`, `scripts/precislide-setup.sh`)**: Prevented `ipc_only` configurations from injecting standalone 3F/4F default rules, defaulted InputActions-present installs to clean `ipc_only` slider delegation, persisted `source_repo` for `precislide update --from-source`, and enforced `make test` before swapping binaries during self-updates.
- **Studio Engine Mode Switcher (`studio/ui/main.slint`, `studio/src/main.rs`)**: Exposed `[Auto | Standalone | Hybrid | IPC Only]` controls in System & Updates plus a 1-click *Enable Hybrid Rules* inline hint when running in `ipc_only`.

## [0.6.2] - 2026-12-17

### Fixed & Improved
- **Meson backend macro scoping (`meson.build`)**: Scoped `-DPRECISLIDE_HAVE_*` flags strictly to `precislided` via `c_args: backend_c_args` instead of project-wide globals so standalone unit tests (`test_curve`, `test_config`, `test_input`, `test_ipc_v2`) never fail on split-distro headers.
- **Impeccable UI & Accessibility Pass (`studio/ui/theme.slint`, `studio/ui/components.slint`, `studio/ui/main.slint`, `studio/src/main.rs`)**:
  - Upgraded `text_muted` (`#8D95A5`) to pass WCAG AA contrast (`>= 5.3:1`) across card and canvas surfaces.
  - Replaced nested card wrappers in the Gesture List and Per-App Discovery panels with crisp hairline-bordered flat rows featuring smooth hover and selection highlights.
  - Added full Slint `AccessibleRole` roles, disabled/pressed button feedback, and keyboard focus (`Space`/`Return`) toggles on switches; fixed shortcut recorder `Escape` cancellation and non-recording `reject` forwarding.
  - Rendered human-readable rule headlines (`3-Finger Horizontal Swipe`, `1-Finger Right Edge Slide`) via `gesture_summary()`, added `Bottom Edge` pad selection, updated `TrackpadDiagram` coordinates for all edges/corners and `rotate`, and added interactive empty-state CTAs and Rust unit tests (`cargo test`).

## [0.6.1] - 2026-12-17

### Fixed & Improved
- **Meson test dependency propagation (`meson.build`)**: Linked `test_input` against `evdev_dep` and `udev_dep` when detected so `#include <libevdev/libevdev.h>` resolves cleanly across split-include distros (Ubuntu/Debian/Fedora).
- **Fedora RPM `MANDIR` & spec packaging (`Makefile`, `scripts/package-rpm.sh`, `.github/workflows/ci.yml`)**: Added overridable `MANDIR ?= $(PREFIX)/share/man`, fixed `%{_mandir}` paths and dynamic `%changelog` date in `precislide.spec`, and added `.rpm` build + manifest verification inside Fedora CI.
- **Studio dynamic build version (`studio/ui/main.slint`, `studio/src/main.rs`)**: Bound the sidebar version footer directly to `env!("CARGO_PKG_VERSION")`.

## [0.6.0] - 2026-12-17

### Added
- **Redesigned Everyday Customization Studio (`precislide-studio`, Slint `1.19`)**:
  - Replaced neon telemetry curve screens with a matte slate-graphite UI opening directly to **Gestures** (`[All | 1F & Edges | 2F | 3F | 4F | 5F]`), 1-click starter profiles (*Essentials*, *macOS Feel*, *Media & Coding*, *Minimal*), interactive **click-to-record Keyboard Shortcuts**, tactile trackpad diagram preview, Per-App Rules, Live Touch Tester, and System & Updates (moving raw acceleration curves strictly into a collapsed *Last Resort Calibration* panel)
  - Lossless TOML rule editing (`studio/src/config_mgr.rs`) preserving custom rule tables (`hold`, `step_pos`, modifiers, hooks, per-rule curves) and dynamic runtime UID socket resolution (`studio/src/ipc_client.rs`)
- **Complete C11 Multi-Finger Engine (`src/gesture/classifier.c`, `src/backends/ctx/ctx.c`)**:
  - Added staggered multi-finger tap lift grace window (`tap_lift_grace_ms`, default `55ms`) so real `4->3->0` finger lifts trigger reliably without centroid jump lockout
  - Implemented `tap_hold`, continuous `hold` + drag progression, continuous `pinch` + `PS_TARGET_ZOOM` step emission, discrete `rotate` action fix, `PS_ACTION_MOUSE_BTN` (`BTN_MIDDLE`/`SIDE`/`EXTRA`), global `natural_scroll`, and independent `1F`/`2F` edge/corner zone opt-in
  - Added native **KDE Plasma Wayland (KWin D-Bus scripting)**, **Niri**, and **GNOME Shell (`FocusedWindow`)** active app tracking plus real `/sys/class/power_supply` & ACPI lid state polling
- **Authoritative Lifecycle, XDG Standards & Packaging**:
  - Added `precislide update` (GitHub Release check + `SHA256SUMS` verification + atomic binary swap + automatic rollback on ping failure) and `precislide uninstall [--purge]`
  - Added bespoke vector icon (`io.github.sky_ruler.precislide.svg`), validated AppStream metadata (`io.github.sky_ruler.precislide.metainfo.xml`), manpages (`.1`/`.5`/`.8`), `bash`/`zsh`/`fish` completions, `meson.build` full install parity, `.deb` (`scripts/package-deb.sh`) & `.rpm` (`scripts/package-rpm.sh`) builders, and `.github/workflows/release.yml`

### Changed & Fixed
- Fixed `.desktop` XDG `Categories` validation warning, removed obsolete `gesture-sliderd.service`, upgraded GitHub Actions to `actions/checkout@v7` & `softprops/action-gh-release@v3` (zero Node 20 deprecation warnings), and added `shellcheck`, `desktop-file-validate`, `appstreamcli`, `cargo fmt`, `cargo clippy`, and `meson` CI gates

## [0.5.1] - 2026-12-17

### Added
- **Everyday-User One-Line Installer & Launcher (`scripts/install.sh`, `scripts/precislide-cli.sh`)**:
  - Added `curl -fsSL ... | bash` / local repo one-line installer (`scripts/install.sh`) that builds or fetches prebuilt `precislide-studio` binaries, installs `precislide`, `precislided`, `precislide-ctl`, and `precislide-setup`, backs up prior setups losslessly, and prints udev/input group instructions when device permissions are missing
  - Added unified `precislide` CLI entrypoint (`precislide` -> opens `precislide-studio`; supports `install`, `revert`, `doctor`, `status`, `targets`, `ping`, `reload`, `start`, `stop` and preserves `-s`/`-c`/`-d` flags cleanly before subcommands)
  - Added in-app 1-click **"Activate precislide Engine"** and **"1-Click Revert to Previous Setup"** controls directly inside `precislide-studio`
  - Added `make e2e` / [`tests/test_everyday_user.sh`](tests/test_everyday_user.sh) simulating an isolated fresh Linux user install -> live daemon/Wayland Studio connection -> `AF_UNIX` IPC v2 check -> lossless `revert`

### Fixed
- **Real-world `libddcutil` + `libdbus-1` `futex_wait` deadlock & startup stall (`src/backends/dbus_common.c`, `src/daemon/main.c`)**:
  - Replaced shared `dbus_bus_get()` with thread-safe `dbus_threads_init_default()` + `dbus_bus_get_private()` under a connection mutex so `libddcutil`'s internal `sleep_watch_thr` poll loop can no longer starve main-thread `logind` lock/brightness queries
  - Offloaded slow `ddca_get_display_info_list2()` monitor enumeration (`~600ms`) onto Worker Thread 2 (`WORKER_JOB_INIT_DDC`) and moved IPC socket binding (`precislide.sock` / `precislide-ctl.sock`) right after fast initialization
  - Fixed `Makefile` `install-studio` `.desktop` filename typo and added PipeWire/PulseAudio ordering in `precislided.service`

## [0.5.0] - 2026-12-17

### Added
- **`precislide-studio` (`studio/` — `Rust + Slint` Custom Obsidian Telemetry Console)**:
  - Single-binary standalone GUI (`FemtoVG` OpenGL ES + pure-Rust Software CPU fallback, native Wayland & X11, zero Qt/WebKit/GTK bloat)
  - **Live Touchpad Hologram Stage**: Proportional `mm` pad canvas rendering active individual finger slots (`pts`), centroid beacon, velocity/gain gauges, active rule indicator, and **Dry-Run Sandbox** toggle streamed at native hardware rate over `precislide-ctl.sock`
  - **Velocity Curve & Physics Lab**: Live GPU-rendered spline path + real-time moving velocity marker, 1-click feel presets (*OG Zero-Lag*, *macOS Silk*, *Win11 Hybrid*, *Studio Fine*), and instant shape/filter/scale toggles
  - **Gesture Matrix & Target Patchbay**: Multi-finger rule creator/inspector + live auto-discovered PipeWire app streams, internal/DDC monitors, MPRIS players, and keyboard backlight targets
  - **15-Second Safety Guard**: Atomic `~/.config/precislide/config.toml` saves with automatic revert on countdown expiry or 1-click rollback + XDG desktop launcher ([precislide-studio.desktop](packaging/xdg/precislide-studio.desktop))
- **Daemon Studio Enhancements ([src/daemon/main.c](src/daemon/main.c))**: Added individual active slot coordinates (`pts`), matched `rule`, and `uinput`/`peers` doctor status inside `precislide-ctl.sock` telemetry frames

## [0.4.0] - 2026-12-17

### Added
- **Native `libpipewire-0.3` Graph Engine (`src/backends/audio/audio_pipewire.c`) + Extended `libpulse` (`audio_pulse.c`)**:
  - Live-cached `pw_thread_loop` registry & metadata tracker (`0 us` swipe-start fetch) supporting **Master Sink (`vol`)**, **Microphone Input (`mic`)**, and **Per-App Stream Mixing (`app_vol:focused` / `app_vol:<name>`)**
- **Studio IPC v2 Stream Hub & Telemetry (`src/ipc/ipc.c`)**:
  - Added non-blocking multi-client `AF_UNIX SOCK_STREAM` server (`precislide-ctl.sock`) alongside fast-path `SOCK_DGRAM`, supporting `hello`, `probe_targets` / `precislide-ctl targets`, `subscribe` (`dry_run` + live 140Hz frame telemetry), and `reload`
- **Universal External Monitors, Keyboard Backlight & Media Timeline Scrubbing**:
  - Added `libddcutil` external monitor brightness (`bright_ext`, isolated on `eventfd` coalesce-latest worker so `40–120 ms` I2C writes never block input) and `UPower` / `sysfs` LED `kbd_bright`
  - Added `MPRIS2` playing-priority player selection + continuous velocity-scaled `Seek` scrubbing (`media_scrub`)
- **Hardware Hotplug & Event-Driven Focus Context**:
  - Added `libudev` netlink hotplug monitor (preserving zero-dep `inotify` fallback), `BUS_BLUETOOTH` hardware flag, updated `90-precislide.rules` (`i2c-dev` + `kbd_backlight` `uaccess`/group policy), and non-blocking Focus Context Watchers (`Hyprland`, `Sway`/`i3`, `X11` via `dlopen`)

## [0.3.2] - 2026-12-17

### Changed & Fixed
- **Zero-Lag 1:1 Tactile Precision (`gesture-sliderd` parity)**:
  - Changed default `[smoothness] filter` from `"one_euro"` to `"none"` (`0 ms` centroid phase delay, eliminating initial swipe impulse damping and trailing feel; `"one_euro"` remains selectable for noisy pads)
  - Extracted shared `ps_curve_normalize_mm()` so `AUTO` and `PAD` modes normalize X and Y deltas against actual touchpad axis width/height (`pad_w_mm` / `pad_h_mm`) rather than a fixed `75 mm` divisor on wide `16:10` pads
  - Removed the `60 Hz` (`16 ms`) PowerDevil throttle default (`bright_dbus_max_hz = 0` = immediate on `1%` integer transitions) and eliminated redundant volume/OSD re-sends when `force_flush` fires on finger lift
  - Enabled `CLOCK_MONOTONIC` kernel event timestamps via `EVIOCSCLOCKID` (with safe fallback) so buffered `SYN_REPORT` frames preserve exact hardware scan intervals

## [0.3.1] - 2026-12-17

### Fixed
- **Visual Volume/Brightness Bar Glitching**: Removed the discontinuous position teleport inside `ps_filter_step` signed-reversal handling, raised default One-Euro responsiveness (`min_cutoff_hz = 12.0`, `beta = 0.15`), synced OSD percentages 1:1 with actual hardware `dev_pct`, switched default audio/brightness scales to `linear` (matching PipeWire/PowerDevil native perceptual curves), and throttled PipeWire/OSD updates cleanly to `1%` steps
- **Mid-Swipe D-Bus Stall**: Restricted `ps_ctx_is_session_locked()` queries strictly to idle state (`!st.active && ge.state == PS_GSTATE_IDLE`)
- **Initial IPC Burst**: Applied pre-trigger `anchor` impulse on `PS_IPC_START` cleanly in `ipc_override` mode
- **Setup Helper Polish**: Fixed `precislide-setup status` duplicate `inactive` print when legacy service is stopped

## [0.3.0] - 2026-12-17

### Added
- **Clean Module DAG (`include/precislide/`)**: Refactored into `core/` (`log`, `curve`, `filter`, `worker`), `config/`, `input/`, `gesture/` (`classifier`, `matcher`), `actions/` (`uinput`, `mpris`, `exec`, `custom`), `backends/`, `ipc/`, `daemon/`, and `ctl/`
- **Smoothness v2**: Adaptive `One-Euro (1€)` low-pass filter (`filter_reset` on anchor + signed reversal guard), selectable `smoothstep` / `linear` / `exponential` / `piecewise` curves, perceptual audio/brightness scaling, `step_pct` / `wrap`, backend-aware `native_max` raw dispatch, and `eventfd` async worker queue
- **Hardened Multitouch Engine**: Type-A + Type-B + Semi-MT (`INPUT_PROP_SEMI_MT`), `SYN_DROPPED` recovery via `EVIOCGMTSLOTS`, ClickPad `BTN_LEFT` stabilization window, keyboard DWT + modifier chord tracking, `[device."..."]` wrist `angle_offset_deg` / orientation overrides, and `res_x`/`res_y` sanity clamps
- **Standalone Multi-Finger Classifier (`1–5` fingers)**: Supports `tap`, `double_tap`, `triple_tap`, `hold`, `click`, `swipe`, `pinch`, and `rotate` (`±π` unwrap), physical pad `zone`s (`center`, `*_edge`, `*_corner`), zero-delay single tap, `rearm_after_zero` lift lockout, and deterministic rule specificity + `precislide-ctl explain`
- **Universal Actions**: `/dev/uinput` virtual keyboard (`key`, `key_hold` with guaranteed key-release on lift/drop/exit) + `REL_WHEEL_HI_RES`, `MPRIS2`, non-blocking double-fork `exec`, and `pipe:`/`unix:` streams
- **Zero-Collision & Stability Hardening**: Single-instance `flock()`, `mode = "auto"` peer detection (`--doctor`), `SIGPIPE` immunity, UID-scoped `/tmp/precislide-<uid>.sock`/`.lock`, `ListActivatableNames` D-Bus OSD detection, lazy capped backoff backend retries, and transactional `reload`
- **Diagnostics, Build & Test Train**: `--validate`, `--doctor`, `--monitor`, `--bench` (`1,000,000` frames at `0.14 us` avg, `p99 < 500 us`), `meson.build` + `meson_options.txt`, `@BINDIR@`-templated systemd unit, `/dev/uinput` udev rule, and `tests/` replay/lock/fuzz checks

## [0.2.0] - 2026-12-16

### Added
- Modular C11 architecture (`precislided` + `precislide-ctl`) cleanly split across `core/`, `config/`, `input/`, `ipc/`, `backends/`, `daemon/`, and `ctl/`
- Hardware-agnostic `evdev` capability discovery (`EVIOCGBIT` / `EVIOCGPROP`, `!INPUT_PROP_DIRECT`) with `inotify` hotplug and `units/mm` physical velocity calibration
- Coherent `SYN_REPORT` touchdown anchor capture (`anchor_pending`)
- Cross-DE backends: PulseAudio/PipeWire-Pulse + ALSA audio; KDE PowerDevil + GNOME Power + `systemd-logind` + direct `sysfs` brightness; KDE OSD + GNOME Shell OSD + `org.freedesktop.Notifications` progress hints
- Zero-dependency `~/.config/precislide/config.toml` parser and `SIGHUP` / `precislide-ctl reload`
- `--list-devices` and `--probe` CLI diagnostics, plus bidirectional `status` / `ping` IPC
- Cross-distro packaging & presets: `systemd`, `udev` (`uaccess`/`video`), OpenRC, `runit`, Arch `PKGBUILD`, `InputActions`, Hyprland, `libinput-gestures`, `fusuma`
- Unit test suite (`test_curve`, `test_config`, `test_input`) passing cleanly under `-Werror -Wpedantic -std=c11` and `ASan+UBSan`

### Fixed
- Alpine `musl` `-Werror=overflow` on POSIX `ioctl()` requests (`PS_IOCTL` helper in `src/input/evdev_input.c`)
- `sysfs_backlight_find` path bounds under strict `-O1` truncation checks

## [0.1.0] - 2026-12-16

### Added
- Initial proven single-process `evdev` + cubic smoothstep prototype (`gesture-sliderd` + `gesture-ctl`) validated on CachyOS / KDE Plasma 6 Wayland (`ELAN06FA` touchpad)
