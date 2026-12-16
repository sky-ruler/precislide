# AGENTS.md — Maintainer & AI Agent Guidelines

This document is the authoritative operating manual for human maintainers and AI coding agents working inside the `precislide` repository. Read it together with `PROJECT.md`, `ARCHITECTURE.md`, `COMPATIBILITY.md`, `docs/TECH_STACK_AND_STRUCTURE.md`, `docs/V03_UNIVERSAL_SPEC.md`, `docs/EDGE_CASES_AND_HARDENING.md`, `docs/TEST_AND_VALIDATION_PLAN.md`, and `docs/CICD_AND_PACKAGING.md` before making structural or runtime changes.

## 1. Repository State & Source of Truth

- **v0.1 Seed Prototype**: Lives in `src/prototype/` (`gesture-sliderd.c`, `gesture-ctl.c`). This code is directly derived from the first working CachyOS / KDE Plasma 6 daemon and serves as the reference implementation while the modular architecture in `ROADMAP.md` is built out.
- **Modular Target Architecture**: Described in `ARCHITECTURE.md`. New subsystems (`input/`, `core/`, `backends/`, `config/`, `ctl/`) must follow those interfaces rather than re-monolithizing into `main()`.

## 2. Hard Engineering Invariants

Any PR or patch that violates these invariants should be rejected:

1. **No `fork()` / `exec()` in the Hot Path**:
   - Swipe processing (`EV_ABS` / `SYN_REPORT` -> velocity curve -> audio/brightness/OSD update) must NEVER spawn subprocesses (`system()`, `popen()`, `fork()+exec()`).
   - If a third-party CLI tool exists only as a binary (e.g., an optional notification hook), it must only run asynchronously on non-hot paths or be replaced with native C libraries (`libpulse`, `libpipewire`, `libdbus-1`, `sysfs`, `libddcutil`).
2. **Event-Loop Determinism**:
   - Read all queued `struct input_event` records on each `POLLIN` cycle until `EAGAIN`.
   - Compute geometry and apply deltas strictly on `EV_SYN / SYN_REPORT` boundaries (or well-defined anchor capture transitions) so X/Y updates from a frame stay coherent across multitouch slots.
3. **Sub-Percent Accumulator Discipline**:
   - Keep `target_pct` as continuous `double` precision throughout a swipe; quantize to integer/device units ONLY at backend dispatch (`last_sent_pct`), comparing against the last *dispatched* device value to avoid noisy duplicate IPC calls.
4. **Touchpad Discovery & Isolation**:
   - Never hardcode `/dev/input/eventN` or a single vendor name like `ELAN06FA`.
   - Identify touchpads via kernel capability bits (`EV_ABS`, `ABS_MT_POSITION_X`, `ABS_MT_POSITION_Y`, `INPUT_PROP_POINTER` / `!INPUT_PROP_DIRECT`, plus `BTN_TOOL_FINGER`), with explicit user device/ID overrides.
   - Open `evdev` passively (`O_RDONLY | O_NONBLOCK`) unless an explicit standalone-grab mode is intentionally enabled by the user. Never break `libinput` / compositor cursor control by accident.
5. **Fail-Safe Watchdogs**:
   - Stuck active modes must always auto-terminate on:
     - `stop` control message,
     - finger lift (`BTN_TOOL_* == 0` or active slot count dropping below threshold),
     - idle movement watchdog (`~350 ms` configurable),
     - maximum gesture duration watchdog (`~2000 ms` configurable).
6. **Zero Regression on Host Live Setup**:
   - Keep testing isolated cleanly (local build artifacts inside `build/`, custom socket paths like `--socket /tmp/precislide-test.sock` once implemented) so development does not break the maintainer's active `~/.local/bin/` desktop service until intentionally promoted.
7. **Input Synthesis (`uinput`) Key-Release Guarantee (v0.3+)**:
   - Any modifier or key held by `key_hold` (e.g., `LEFTALT` during interactive switching) MUST be tracked in an active key mask and forcefully released on finger lift, gesture cancel, `SYN_DROPPED`, device disconnect, `PrepareForSleep`, `SIGHUP`, and `SIGINT`/`SIGTERM` shutdown. Never leave a stuck modifier key!
8. **Hardware & Session Resilience Invariants (v0.3+)**:
   - Handle `SYN_DROPPED` via slot reset + `EVIOCGMTSLOTS` / `libevdev` sync, tolerate `INPUT_PROP_SEMI_MT` and Type-A MT pads cleanly, never mis-trigger on `PrepareForSleep` / locked VT (`LockedHint`), use UID-scoped `/tmp/precislide-<uid>.sock` fallback when `XDG_RUNTIME_DIR` is unset, and probe D-Bus `ListActivatableNames` + lazy `NameOwnerChanged` recovery so boot startup races never permanently disable audio/OSD/brightness.
9. **Non-Blocking Context & Zero-Delay Tap Rule (v0.3+)**:
   - Window focus / title matching (`when.app`, `when.title`) MUST read an asynchronously updated cache and never invoke synchronous subprocesses or blocking IPC on touchdown; single `tap` rules MUST fire immediately on lift unless a matching `double_tap` / `triple_tap` rule is configured for that `(fingers, zone, modifiers)` tuple.
10. **Hot-Loop Latency Budget & Transactional Reload (v0.3+)**:
   - Never run slow blocking I/O (`libddcutil` I2C, synchronous D-Bus >50 ms) on the `evdev` `poll()` thread; offload via coalesce-latest async worker (`eventfd`) maintaining `< 0.5 ms` p99 frame latency and `0.0%` idle CPU (`poll(..., -1)` when idle).
   - Config parsing uses embedded `tomlc99` (no brittle nested hand-parsers), and `SIGHUP` / `reload` MUST validate the new config completely before modifying active backends or held keys.
11. **Zero-Collision & Crash-Proof Runtime Invariants (v0.3+)**:
   - Enforce single-instance `flock()` on `<runtime>/precislide.lock`, lock `active_dev_idx` + `rearm_after_zero` to prevent self-collisions, ignore `SIGPIPE` (`SIG_IGN`), reject `NaN`/`Inf`/zero-divisors cleanly without runtime `assert()`, and use capped exponential backoff (`50 ms -> 2000 ms`) on disconnected audio/D-Bus services.

## 3. Coding Standards (C11)

- Language standard: **C11** (`-std=c11 -D_POSIX_C_SOURCE=200809L`).
- Strict warnings: `-Wall -Wextra -Wpedantic -Wshadow -Wconversion` (work toward `-Werror` cleanly in modular code).
- Keep functions small, single-purpose, and shallow-nested; avoid duplicated IPC/math blocks across backends.
- Every backend implements clean init / fetch / apply / cleanup lifecycle hooks with graceful fallback if a runtime dependency, D-Bus service, or hardware node is absent.
- Never silently swallow critical initialization errors (`open()`, `bind()`, capability checks); emit structured diagnostics to `stderr` (`journalctl`-friendly).

## 4. Compatibility Rules

Before adding any backend or feature:
- Check `COMPATIBILITY.md` to ensure no systemd-only, Wayland-only, X11-only, KDE-only, or PulseAudio-only assumptions leak into `core/` or `input/`.
- Guard optional compile-time dependencies (`libpipewire-0.3`, `libasound`, `libddcutil`, `libnotify`) via feature flags / `pkg-config` detection in the build system so minimal Alpine/Void/server-like environments still build cleanly with baseline POSIX + `evdev` + `sysfs`.
- Never require root privileges for the main daemon when `input` group + `systemd-logind` / `video` group + `udev` rules suffice.

## 5. Verification Checklist for Agents

Before claiming any change works:
1. Build cleanly with zero warnings on modified files (`make` / `meson compile`).
2. Run unit tests (velocity curve math, slot centroid tracker, config parser, frame replay tests once added).
3. Test socket control (`precislide-ctl start/stop`) without crashing or leaking descriptors.
4. For `evdev` / backend changes, verify with recorded event replay or live hardware smoke tests and inspect `journalctl` / stderr logs verbatim.
5. Update `ARCHITECTURE.md`, `COMPATIBILITY.md`, and `ROADMAP.md` whenever interfaces or supported platforms change.
