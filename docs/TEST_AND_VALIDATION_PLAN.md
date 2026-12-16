# `precislide` Test-Train, Validation & Acceptance Plan (v0.3+)

Every planned subsystem in `v0.3+` must pass a structured **5-stage verification pipeline** ("test train") before merging to `main` or tagging a release. No capability counts as supported without deterministic automated coverage or an explicit hardware verification record.

---

## Stage 1 — Static, Standard & Hygiene Gates (Every Commit)

| Check | Requirement | Scope |
| --- | --- | --- |
| **Strict C11** | `gcc` & `clang` with `-std=c11 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion` | All `src/` & `tests/` |
| **Formatting & Lint** | `clang-format --dry-run --Werror` + `cppcheck --enable=warning,performance,portability` | Modified & core C files |
| **Zero-Dep Portability** | `WITH_DBUS=0 WITH_PULSE=0 WITH_ALSA=0` compiles cleanly | Embedded / Alpine / minimal |
| **Preset Validation** | `precislided --validate` exits `0` on every file in `presets/` | All shipped configs & profiles |

---

## Stage 2 — Math & Filter Property Suite ("Unit Train")

Tests deterministic invariants across curve types and signal smoothing (`tests/test_curve.c`, `tests/test_filter.c`):

1. **Velocity Curve Properties**:
   - Strict monotonicity ($v_1 < v_2 \implies g(v_1) \le g(v_2)$) for `smoothstep`, `exponential`, `linear`, and monotonic `piecewise` tables.
   - Exact negative sign symmetry ($\Delta p(-n) = -\Delta p(+n)$).
   - Slow-glide precision invariance ($\le 1\%$ per $5\text{ mm}$ slow glide) and single-flick saturation (`0 -> 100%` within `~35–45%` span).
   - Perceptual dB audio and gamma brightness roundtrip monotonicity without dead-zone collapse near `1%`.
2. **One-Euro (`1€`) Filter & Reversal Guards**:
   - **Zero-spike initialization**: Calling `filter_reset(anchor_x, anchor_y, t0)` must yield `0` artificial velocity spike on frame 1 even when `anchor != (0, 0)`.
   - **High-speed zero-lag**: Step-ramp velocity converges smoothly without ringing.
   - **Fast reversal responsiveness**: Flipping swipe direction (`+Y -> -Y`) must respond within `1–2` frames without positive overshoot.
3. **Sub-Percent & Native Hardware Quantizer**:
   - `0.004` fractional steps accumulate smoothly without rounding back to `0`.
   - `step_pct = 5` produces clean discrete `5%` jumps without chatter around step boundaries.

---

## Stage 3 — Recorded `evdev` Golden Trace Replay ("Validation Train")

Replay deterministic kernel event traces through `src/gesture/` & `src/input/` (`tests/traces/`):

| Trace Corpus (`tests/traces/*.trace`) | Target Edge Case | Exact Pass Criteria |
| --- | --- | --- |
| `01_elan_staggered_4f_vol.trace` | `1 -> 2 -> 3 -> 4` fingers staggered over `25 ms`, slow glide then fast flick, staggered lift `4 -> 3 -> 0` | Classifies exactly one `vol_4f` session; never fires phantom `3F` tap/swipe on lift |
| `02_bt_magic_trackpad_burst.trace` | Clustered Bluetooth timestamps (`dt = 1 ms`) + slight wrist tilt | EMA + `dt` clamp prevents artificial velocity spike; steady travel within expected bounds |
| `03_synaptics_semi_mt_3f.trace` | `INPUT_PROP_SEMI_MT` (`BTN_TOOL_TRIPLETAP=1`, only 2 MT slots) | `3F` swipe/tap succeed; `3F` pinch & `2F` rotate are safely rejected |
| `04_clickpad_wobble_3f_click.trace` | `BTN_LEFT = 1/0` causes `2.2 mm` vertical depression shift | `click_stabilize_ms` suppresses swipe; matches `click(3F)` cleanly |
| `05_syn_dropped_mid_hold.trace` | `SYN_DROPPED` injected while `key_hold` holds `LEFTALT` | Immediately emits `LEFTALT` release (`value=0`) + resets all active slots |
| `06_rotate_2f_pi_wrap.trace` | 2-finger twist crossing `±π` radian discontinuity | Smooth unwrapped $\Delta\theta$, zero `360°` jump; skips if finger separation `< 15 mm` |
| `07_tap_double_hold_split.trace` | Compare single `tap` with and without a `double_tap` rule defined | Zero-delay (`0 ms`) fire on lift when no `double_tap` rule exists; clean split when configured |
| `08_1f_edge_zone_and_angle.trace` | Wrist `angle_offset_deg = -10°` + physical `right_edge` zone | Physical zone checks raw pad coordinates; swipe axis vector rotates `-10°` |
| `09_priority_specificity.trace` | Overlapping global, zone, modifier, and `when.app` rules | Winner matches deterministic specificity order; `--validate` warns on shadowed rules |

---

## Stage 4 — Sanitizers, Fuzzing & Fault Injection ("Adversarial Train")

1. **Sanitizer Execution**:
   - Run Stage 2 + Stage 3 under `-fsanitize=address,undefined` (`ASan` + `UBSan` + `LeakSanitizer`).
   - Run **1,000 simulated `SIGHUP` / `reload` cycles** asserting zero memory leaks and zero open file-descriptor growth (`lsof` / `/proc/self/fd` delta == `0`).
2. **Fault Injection**:
   - **Touchpad Disconnect (`ENODEV`) Mid-Swipe**: Verify held `uinput` keys are released, session cancels, and hotplug re-attaches cleanly.
   - **Control Socket Abuse**: Truncated/malformed datagrams, oversized strings, `status` without bound client socket -> zero crash or hang.
   - **Config Fuzzing**: Corpus + malformed TOML inputs passed into `tomlc99` loader -> clean error return + transactional preservation of active config on failed `reload`.
   - **Suspend / Lockscreen Guard**: Simulate `PrepareForSleep(true)` & `LockedHint=true` -> held keys release immediately and gestures remain suppressed until unlock/wake.
   - **Slow / Hung Backend Isolation**: Mock slow `ddcutil` (`60 ms` delay per write) in async worker queue -> verify `evdev` frame loop never stalls.
   - **Self-Collision & Lock Rejection**: Launch two `precislided` instances -> second rejects cleanly via `flock()` without corrupting socket or doubling deltas; send interleaved frames from two touchpads -> secondary pad ignored until active pad releases (`rearm_after_zero`).
   - **Crash & Signal Resilience (`SIGPIPE`, `NaN`, Disconnects)**: Closed FIFO/pipe target (`SIGPIPE` ignored), `NaN`/`Inf` float injection, `0`-span divisors -> zero crashes, zero tight CPU spin (exponential backoff verified).

---

## Stage 5 — Latency Benchmark, Soak Stability & Cross-Distro Gate

1. **Hot-Loop Latency & Soak Benchmark (`precislided --bench`)**:
   - Replay `1,000,000` synthetic `SYN_REPORT` frames (`~2h` heavy continuous swiping equivalent) under `--bench` mode.
   - **Pass Gates**:
     - `p99` frame processing latency `< 0.50 ms`, `0` dropped `SYN_REPORT` frames
     - Heap allocations during frame processing loop == `0` (`malloc` hook counter == `0`)
     - Resident memory steady (`RSS < 8 MB`), `0.0%` CPU wakeups when idle (`poll(..., -1)`)
2. **Multi-Distro Container Matrix**:
   - Strict `-Werror` compile + full unit & trace-replay suite inside:
     - **Ubuntu LTS** (`gcc`, `clang`, `ASan+UBSan`)
     - **Arch Linux** (`archlinux:latest` + `PKGBUILD` check)
     - **Fedora** (`fedora:latest`)
     - **Alpine Linux** (`alpine:latest` `musl` libc check)
3. **Human Hardware Smoke & Peer Coexistence Checklist (Pre-Tag Signoff)**:
   - Verify `precislided --probe` and `precislided --doctor` report zero active collisions on KDE Plasma Wayland (`InputActions` hybrid mode) and GNOME / Hyprland / Sway before tagging `v0.3.0`.
