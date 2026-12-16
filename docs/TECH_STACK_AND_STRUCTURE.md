# Tech Stack, Folder Structure & Long-Term Maintainer Patterns

This document defines the canonical technology choices, directory layout, dependency DAG, memory/concurrency model, and release governance for maintaining `precislide` over the long term across the Linux ecosystem.

---

## 1. Tech Stack & Rationale

| Layer | Choice | Why This Choice Wins Long-Term |
| --- | --- | --- |
| **Core Language** | **ISO C11** (`-std=c11 -D_POSIX_C_SOURCE=200809L`) | Deterministic sub-millisecond latency, tiny RSS footprint (`<5 MB`), zero GC pauses, native compatibility with kernel `<linux/input.h>`, `<linux/uinput.h>`, `libpulse`, `libpipewire`, `libdbus-1`, `glibc` & `musl`. |
| **Primary Build System (Distros)** | **Meson + Ninja** *(planned v0.3)* | Industry standard for modern Linux system daemons (`systemd`, `libinput`, `wlroots`, GNOME, Mesa); clean cross-compilation, `@bindir@` unit templating, feature toggles (`-Ddbus=auto`, etc.). |
| **Zero-Dep Quick Build** | **POSIX `Makefile`** *(active v0.2+)* | Works out-of-the-box everywhere with just `gcc`/`clang` + `make`, including minimal rescue/container builds (`WITH_DBUS=0`). |
| **Config Format & Parser** | **TOML v1.0** via vendored MIT **`tomlc99`** (`third_party/`) | Typed, human-friendly declarative `[[gesture]]` + inline `[when]` tables without forcing external parser dependencies or fragile hand-rolled nested parsing. |
| **Input & Virtual Synthesis** | Kernel `evdev` + `/dev/uinput` (+ optional `libevdev` & `libudev`) | Direct Type-B MT / Type-A / Semi-MT physics and Wayland/X11-universal virtual key/scroll emission without compositor-specific extensions. |
| **Audio** | `libpulse` (`pipewire-pulse`/PulseAudio), `libpipewire-0.3` *(v0.3)*, `alsa` (`libasound`) | Covers virtually 100% of Linux desktops from Arch/Fedora PipeWire to minimal Alpine/Void ALSA. |
| **Desktop / Hardware IPC** | `libdbus-1` (PowerDevil, GNOME Shell/Power, `logind`, `UPower`, `MPRIS2`, `Notifications`) + `sysfs` + `libddcutil` *(worker)* | Lightweight C D-Bus client with zero Qt/GLib bloat in core daemon; works on KDE, GNOME, wlroots, XFCE, and headless/non-systemd init systems. |
| **Documentation & Manpages** | Markdown specs + **`scdoc`** *(for `precislided.1` / `precislide-ctl.1` / `precislide.5`)* | Zero-bloat man-page authoring packaged natively on Arch, Debian, Fedora, and Alpine. |

---

## 2. Target Production Repository Layout (`v0.3+`)

```text
precislide/
├── include/
│   └── precislide/          # Clean internal module contracts (no circular includes)
│       ├── types.h          # Version macros, ps_err_t, target enums, shared POD structs
│       ├── log.h            # Structured stderr/journald logging + monotonic clock
│       ├── curve.h          # Smoothstep / exponential / linear / piecewise math
│       ├── filter.h         # One-Euro adaptive filter + EMA burst smoother
│       ├── config.h         # Staged config struct, defaults, validation API
│       ├── input.h          # evdev discovery, MT Type-A/B/Semi-MT state, SYN_DROPPED sync
│       ├── gesture.h        # Touchpad lifecycle FSM (tap/hold/swipe/pinch/rotate/zone)
│       ├── actions.h        # Dispatcher + uinput held-key safety + async coalesce worker
│       ├── backends.h       # Audio / Brightness / OSD / Active-App Context vtables
│       └── ipc.h            # AF_UNIX datagram protocol + UID-scoped fallback
├── third_party/
│   └── tomlc99/             # Vendored MIT TOML parser (tracked cleanly with LICENSE + version)
├── src/
│   ├── core/                # log.c, curve.c, filter.c, worker.c (eventfd coalesce queue)
│   ├── config/              # toml_loader.c (tomlc99), validator.c, profiles.c
│   ├── input/               # evdev_probe.c, evdev_sync.c, udev_hotplug.c, dwt_keyboard.c
│   ├── gesture/             # classifier.c, zones.c, matcher.c (specificity/priority)
│   ├── actions/             # uinput_kbd.c, uinput_scroll.c, mpris.c, exec_async.c, custom_io.c
│   ├── backends/
│   │   ├── dbus_common.c    # Shared session/system bus + NameHasOwner + ListActivatableNames
│   │   ├── audio/           # pulse.c, pipewire.c, alsa.c, registry.c
│   │   ├── bright/          # kde.c, gnome.c, logind.c, sysfs.c, ddcutil.c, registry.c
│   │   ├── osd/             # kde.c, gnome.c, notify.c, swayosd.c, registry.c
│   │   └── ctx/             # focus_sway.c, focus_hypr.c, focus_kde.c, focus_x11.c, logind_session.c
│   ├── ipc/                 # server.c, protocol.c
│   ├── daemon/              # main.c, cli.c (--probe, --doctor, --monitor, --validate, --bench)
│   └── ctl/                 # precislide_ctl.c (start, stop, status, reload, explain, profile)
├── tests/
│   ├── unit/                # test_curve.c, test_filter.c, test_config.c, test_matcher.c
│   ├── replay/              # trace_runner.c + tests/traces/*.trace golden hardware corpus
│   ├── fuzz/                # fuzz_config.c, fuzz_ipc.c, fuzz_evdev.c (libFuzzer targets)
│   └── bench/               # bench_hotloop.c (< 0.50 ms p99 gate)
├── presets/                 # Zero-friction configs for InputActions, Hyprland, Sway, GNOME, XFCE
├── packaging/
│   ├── systemd/             # precislided.service.in (@BINDIR@ templated)
│   ├── openrc/              # precislided.initd.in
│   ├── runit/               # precislided/run
│   ├── udev/                # 90-precislide.rules (uaccess touchpad + uinput + video backlight)
│   ├── arch/                # PKGBUILD + .SRCINFO
│   ├── debian/              # control, rules, install
│   ├── fedora/              # precislide.spec
│   ├── alpine/              # APKBUILD
│   └── nix/                 # flake.nix + default.nix
├── man/                     # scdoc sources (precislided.1.scd, precislide-ctl.1.scd, precislide.5.scd)
├── docs/                    # Architecture, Compatibility, Edge Cases, Test Train, CI/CD
├── .clang-format            # Deterministic C11 formatting
├── .editorconfig            # Cross-editor indentation & LF line endings
├── meson.build              # Primary packaging build (v0.3+)
├── meson_options.txt
├── Makefile                 # Always-working POSIX fallback build
├── CHANGELOG.md             # Keep a Changelog history per tagged release
├── SECURITY.md              # Vulnerability disclosure policy for input/uinput daemon
└── .github/workflows/       # CI matrix + sanitizers + tag-release artifact pipeline
```

*(Note: `src/prototype/` preserved the `v0.1` reference during `v0.2.0` bootstrapping and can be retired cleanly before `v0.3.0` now that its mechanics live in modular `src/`.)*

---

## 3. Strict Module Dependency DAG (Zero Circular Coupling)

Dependencies MUST flow strictly downward:

```text
  [daemon / cli]
        |
   +----+-------------------------------+
   v                                    v
[config + validator]           [gesture + classifier]
   |                                    |
   |         +--------------------------+--------------------------+
   |         v                          v                          v
   |     [actions]                  [backends]                  [input]
   |   (uinput/mpris/exec)    (audio/bright/osd/ctx)      (evdev/udev/hotplug)
   +---------+--------------------------+--------------------------+
                                        |
                                        v
                          [core (types/log/curve/filter/worker)]
```

**Hard Architectural Rules**:
1. `core/` depends ONLY on libc + `<math.h>` (`types`, `log`, `curve`, `filter`, `worker`). Zero D-Bus, PulseAudio, or `<linux/input.h>` headers inside `core/`.
2. `backends/` never `#include` `input/` or `gesture/`.
3. `gesture/` outputs normalized semantic events (`GESTURE_SWIPE_DELTA`, `GESTURE_TAP`, `GESTURE_HOLD`, `GESTURE_LIFT`)—it never calls `libpulse`, `libdbus`, or `exec()` directly.

---

## 4. Long-Term C Maintainer Patterns

### 4.1 Zero-Allocation Hot Path
- Pre-allocate slot arrays (`PS_MAX_SLOTS`), rule tables (fixed capacity or `reload`-time allocation), filter states, and IPC buffers **at startup / `reload` only**.
- `malloc()` / `calloc()` / `free()` are **forbidden** inside `SYN_REPORT` frame handling and `timerfd` coasting ticks.

### 4.2 Transactional Config & Lifecycle Ownership
- Every subsystem exposes explicit `init()` / `destroy()` pairing, verified by **1,000x `SIGHUP` reload stress tests** under LeakSanitizer (`LSan`).
- Reload builds a complete staging `PrecislideConfig` and runs `config_validate()` before replacing live config or re-initializing backends.

### 4.3 Semantic Versioning & Compatibility Contracts (`SemVer`)
- **IPC Backward Compatibility**: `start vol`, `start bright`, and `stop` datagrams remain supported across all `0.x` and `1.x` releases.
- **TOML Config Versioning**: Include optional `config_version = 1`; deprecated keys emit a `WARN` migration hint for at least **one full minor release cycle** before removal.
- **Changelog Discipline**: Every PR updates `CHANGELOG.md` under `[Unreleased]` (`Added`, `Changed`, `Fixed`, `Security`).
