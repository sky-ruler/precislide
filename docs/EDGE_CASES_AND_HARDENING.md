# Edge Cases, Compatibility Traps & Hardening Register

This document catalogs real-world Linux hardware, protocol, compositor, security, and distribution edge cases audited **before** implementing `v0.3.0`, along with the required architectural solutions and verification tests.

---

## 1. Kernel `evdev` & Touchpad Hardware Edge Cases

### 1.1 `SYN_DROPPED` Ring-Buffer Overflows
- **Trap**: Under CPU spikes, suspend/resume, or noisy sensors, the kernel `evdev` ring buffer overflows and emits `EV_SYN / SYN_DROPPED`, discarding `ABS_MT_TRACKING_ID = -1` lift events. Without recovery, `slot_active[]` remains permanently stuck with phantom fingers, corrupting future centroids and finger counts.
- **Solution**: On `SYN_DROPPED`, reset all active slots and gesture state, immediately release any held `uinput` modifiers, and resync active slots/coordinates via `EVIOCGMTSLOTS` (or `libevdev_next_event(..., LIBEVDEV_READ_FLAG_SYNC)`).

### 1.2 Semi-MT (`INPUT_PROP_SEMI_MT`) & Type-A Controllers
- **Trap**: Older Synaptics/Elantech/Cypress pads expose `INPUT_PROP_SEMI_MT` (accurate `BTN_TOOL_TRIPLETAP` / `BTN_TOOL_QUADTAP` finger count, but bounding-box-only 2-slot coordinates), or legacy Type-A MT (`SYN_MT_REPORT` without `ABS_MT_SLOT`). Requiring 4 distinct active `TRACKING_ID` slots breaks 3/4-finger gestures on Semi-MT hardware, and bounding-box spread breaks pinch.
- **Solution**:
  - Use `BTN_TOOL_*TAP` flags alongside active `TRACKING_ID` count for finger-count determination.
  - Detect `INPUT_PROP_SEMI_MT`: allow taps & swipes using centroid of the bounding box, and gracefully disable multi-finger radial pinch (`>2` fingers) when Semi-MT is set.
  - Support Type-A `SYN_MT_REPORT` slot accumulation fallback.

### 1.3 Physical ClickPad Press Wobble (`INPUT_PROP_BUTTONPAD`)
- **Trap**: Hinged mechanical clickpads shift finger coordinates by `1–3 mm` vertically when the user physically presses down (`BTN_LEFT = 1`) or releases (`BTN_LEFT = 0`). Without gating, a 3-finger click triggers an unwanted micro-swipe.
- **Solution**: Add a configurable `click_stabilize_ms` (`40 ms`) delta suppression window around `BTN_LEFT` / `BTN_RIGHT` / `BTN_MIDDLE` transitions.

### 1.4 Bogus / Zero / Rotated `absinfo.resolution`
- **Trap**: Certain ACPI/HID descriptors omit `resolution` (`0`), report invalid values (`1` or `>200 units/mm`), or mount external trackpads rotated `90°/180°`.
- **Solution**: Treat `resolution < 5 || resolution > 200` as uncalibrated (falling back to normalized `[min..max]` span unless user overrides `res_x`/`res_y` in config), and support per-device `swap_xy`, `invert_x`, `invert_y`.

### 1.5 Suspend/Resume (`S3`/`s2idle`) & VT/Lockscreen Switching
- **Trap**:
  - Passive `O_RDONLY` on `/dev/input/event*` remains readable even when the session is locked (`LockedHint=true`) or switched to another TTY (`Active=false`), allowing accidental touchpad/volume/hotkey activity while locked or on another VT.
  - On resume (`PrepareForSleep`), `CLOCK_MONOTONIC` jumps or `ENODEV` occurs before Bluetooth/HID settles.
- **Solution**:
  - Watch `org.freedesktop.login1` (`Session.Active`, `LockedHint`, `PrepareForSleep`) + `org.freedesktop.ScreenSaver`: pause gesture/slider dispatch while locked or inactive (`ignore_when_locked = true`), reset slot state across sleep, and rescan devices on wake.

---

## 2. Standalone Classifier & Compositor Collision Edge Cases

### 2.1 Double-Handling Collision ("Two Daemons Reacting to One Swipe")
- **Trap**: Opening `/dev/input/event*` passively (`O_RDONLY`, no `EVIOCGRAB`) means the Wayland compositor (`KWin`, `GNOME Shell`, `Hyprland`) **still receives the same 3-finger and 4-finger events**!
  - Example: On GNOME, a 3-finger swipe up opens GNOME Overview natively; binding 3-finger swipe up in `precislide` to another shortcut causes *both* to fire simultaneously.
  - Binding 2-finger swipes/pinches unconditionally breaks 2-finger scrolling and browser zoom everywhere.
- **Solution**:
  - Keep **2-finger rules disabled by default** (explicit opt-in with conflict notice).
  - Default KDE Plasma 6 users to `hybrid` / `ipc_only` (`InputActions` inside KWin) when `InputActions` is detected, so KWin suppresses built-in gestures cleanly.
  - Provide `precislided --doctor` to detect running compositors/sessions and warn explicitly when enabled `[[gesture]]` rules overlap built-in compositor gestures, with per-DE setup guidance.

### 2.2 Staggered Touchdown & Lift Transitions
- **Trap**: Four fingers rarely land or lift in the same `SYN_REPORT` packet (`0 -> 2 -> 4 -> 3 -> 1`). Without settle/lift hysteresis, lifting 4 fingers triggers an accidental 3-finger tap or swipe at the end of a volume slide!
- **Solution**:
  - `settle_window_ms` (`30 ms`) on initial touchdown before locking finger count.
  - **Gesture lock-out after slide/swipe**: Once a gesture finishes, require returning to `0` active fingers (or explicit `rearm_after_zero = true`) before a lower finger count (`3` or `2`) can initiate a new gesture!

### 2.3 `/dev/uinput` Layouts, Permissions & Stuck Keys
- **Trap**:
  - Minimal/non-systemd or locked-down distros often restrict `/dev/uinput` to `root:root 0600`.
  - Wayland compositors ignore sparse virtual `uinput` devices lacking standard `KEY_ESC..KEY_MICMUTE` bits or `EV_REP`.
  - An active `key_hold` modifier (`LEFTALT`) can get stuck down if the touchpad disconnects mid-swipe or `precislided` exits.
- **Solution**:
  - Register complete virtual keyboard capabilities (`EV_KEY`, `EV_SYN`, `EV_REP`, vendor/product IDs) when initializing `uinput`.
  - Ship `/dev/uinput` `udev` rule (`TAG+="uaccess"` + `GROUP="input"`) and report `uinput` status clearly in `--probe` and `--doctor`.
  - Track `held_keys[]` bitmask globally and unconditionally emit release + `SYN_REPORT` on lift, cancel, `SYN_DROPPED`, `ENODEV`, sleep, `SIGHUP`, `SIGINT`, and `SIGTERM`.

---

## 3. Audio & Backlight Edge Cases

### 3.1 Bluetooth Burst Packets & Hardware Quantization
- **Trap**: Bluetooth trackpads coalesce HID packets into timing bursts (`dt ~ 1 ms`), artificially spiking raw finite-difference velocity; meanwhile OLED/eDP panels have `max_brightness` up to `65535` while `0..100` integer rounding introduces visible banding at slow speed.
- **Solution**: Apply the adaptive `1€` filter + EMA velocity window (`N=2–3`), clamp `dt`, accumulate state in continuous float `[0.0 .. 1.0]`, and dispatch in **native hardware step resolution** while throttling OSD popups to `1%` / `~60 Hz`.

### 3.2 Audio Sink Switching & Unmute Logic
- **Trap**: Plugging in USB-C/Bluetooth headphones switches default sink and channel count (`2 <-> 1` or `2 <-> 6`). Swiping *down* while muted should NOT unmute audio unexpectedly!
- **Solution**: Refresh channel count on every `fetch()`, cache sink info cleanly, and add `unmute_on = "up_only" | "always" | "never"` (default `"up_only"`).

### 3.3 ALSA Multi-Card Pitfalls (`default` = HDMI with No `Master`)
- **Trap**: On dual-GPU or HDMI-first systems, ALSA card `0` (`default`) may lack `Master`, causing ALSA fallback to fail silently while card `1` (`PCH`) holds the real speakers.
- **Solution**: Support configurable `alsa_card = "auto" | "default" | "hw:1"`, scanning active cards (`snd_card_next`) when `"auto"` finds no usable playback mixer element.

### 3.4 Multi-Backlight Priority, OLED Blackout & D-Bus Animation Lag
- **Trap**:
  - Dual-GPU laptops may expose broken `acpi_video0` (`firmware`) alongside working `intel_backlight` / `amdgpu_bl*` / `nvidia_wmi_ec_backlight` (`raw` / `platform`).
  - Writing `0` brightness turns OLED/eDP screens completely black.
  - Firing `140` D-Bus `setBrightness` calls/sec can outrun PowerDevil/`gsd-power` fade timers.
  - Desktop PCs or docked clamshell laptops lack `/sys/class/backlight` entirely.
- **Solution**:
  - Keep `backlight_device` override and show all discovered backlights in `--probe`.
  - Enforce `min_brightness_pct` floor (default `1` on backlight, `allow_zero_brightness = false` configurable).
  - Rate-limit D-Bus brightness dispatch (`~60 Hz` / `16 ms` min interval) with guaranteed final-value flush on finger lift.
  - Support `libddcutil` external monitors when internal backlight is absent or lid is closed (`v0.4`).

---

## 4. OSD, Boot Race & Portability Edge Cases

### 4.1 Boot Startup Race (`precislided` Starts Before PipeWire / Shell / Notifications)
- **Trap**: If `systemd --user` starts `precislided` before `pipewire-pulse`, `plasmashell`, `gsd-power`, or `mako`/`dunst` finishes launching, one-shot startup probing settles on `none` permanently!
- **Solution**:
  - Add lazy re-probe when an active backend is `none` at gesture start, plus listen to `org.freedesktop.DBus.NameOwnerChanged` to hot-switch seamlessly if `plasmashell` restarts or `pipewire-pulse` comes up late!

### 4.2 D-Bus-Activatable Notification Daemons (`dunst`, `xfce4-notifyd`)
- **Trap**: `NameHasOwner("org.freedesktop.Notifications")` returns `false` if the notification daemon is D-Bus-activated on demand rather than pre-launched!
- **Solution**: Check `ListActivatableNames` alongside `NameHasOwner` in `ps_dbus_is_available()` so activatable OSD daemons are always recognized.

### 4.3 Multi-User `/tmp` Fallback & Distro Paths
- **Trap**: Minimal X11/OpenRC/Alpine sessions without `pam_rundir`/`elogind` leave `XDG_RUNTIME_DIR` unset, risking shared `/tmp/precislide.sock` collisions across users; NixOS/immutable distros forbid `/usr/local/bin` hardcoding.
- **Solution**:
  - Fallback socket path to `/tmp/precislide-<uid>.sock` (`0600` mode, same UID check) and ctl reply sockets to `/tmp/precislide-ctl-<uid>-<pid>.sock`.
  - Template `ExecStart=@BINDIR@/precislided` during `make install` / Meson install (`PREFIX=/usr`, `/usr/local`, `/nix/store/...`, `~/.local`).
