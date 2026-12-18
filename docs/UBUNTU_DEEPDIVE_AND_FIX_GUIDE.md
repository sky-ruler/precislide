# Ubuntu Deep-Dive Crash Report, Root Causes & Implementation Guide for `precislide`

**Target audience**: Next `agy` / coding agent working inside the `precislide` repository (e.g., on CachyOS/Arch) to make `.deb` packaging, `precislided`, and `precislide-studio` reliable across Ubuntu (`22.04`, `24.04`, `26.04`) and Debian derivatives while preserving `AGENTS.md` invariants and cross-distro portability.

**Scope of this PR**: Documentation-only handoff (`docs/UBUNTU_DEEPDIVE_AND_FIX_GUIDE.md`). Zero source files were altered on this Ubuntu host.

---

## 1. Inspected Host Environment & Release Artifacts

All findings below were reproduced and verified directly on an Ubuntu desktop host using the downloaded `v0.6.4` GitHub Release artifacts:

- **Host OS & Kernel**: Ubuntu `26.04.1 LTS` (`Resolute Raccoon`, `ID=ubuntu`), Linux `7.0.0-43-generic x86_64`
- **Desktop Session**: GNOME Shell `50.1` (`XDG_SESSION_TYPE=wayland`, `XDG_CURRENT_DESKTOP=ubuntu:GNOME`, `WAYLAND_DISPLAY=wayland-0`, XWayland `DISPLAY=:0`)
- **Audio & Portal Stack**: `pipewire.service`, `pipewire-pulse.service`, `wireplumber.service`, `xdg-desktop-portal.service`, `xdg-desktop-portal-gnome.service` active (`libpipewire-0.3-0t64` `1.6.2-1ubuntu1.2`, `libpulse0` `17.0`, `libasound2t64` `1.2.15.3`)
- **Hardware**: Lenovo (`83DV/LNVNB161216`), touchpad `ELAN06FA:00 04F3:327E Touchpad` (`/dev/input/event5`, `118x72 mm`, `ID_INPUT_TOUCHPAD=1`, mode `crw-rw---- root:input`), backlight `nvidia_wmi_ec_backlight` (`max=800`), `/dev/i2c-0..18` (`crw------- root:root`)
- **Session Env Quirk Observed**: Host had Conda + MangoHud variables active (`__EGL_VENDOR_LIBRARY_DIRS=/home/sky_ruler/anaconda3/share/glvnd/egl_vendor.d`, `EGL_PLATFORM=wayland`, `MANGOHUD=1`, `LD_LIBRARY_PATH` containing Conda NVIDIA libs)
- **Artifacts Tested**:
  - `precislide_0.6.4_amd64.deb` (`8,303,494` bytes)
  - `precislide-studio-linux-x86_64` (`23,191,216` bytes, mode `0664` on download)

---

## 2. Exact Observed Crashes, Logs & Diagnostic Transcripts

### 2.1 `.deb` GUI Install Crash (`gdebi-gtk` + `pkexec` on Ubuntu Wayland)
Double-clicking `precislide_0.6.4_amd64.deb` invoked `/usr/bin/gdebi-gtk` (Ubuntu's default `application/vnd.debian.binary-package` handler on this machine via `gdebi.desktop`). When `GDebiGtk.py:638-646` re-executed itself as root via `pkexec`, GTK3 crashed before `dpkg` unpacked anything (`dpkg -l *precislide*` showed no package installed, and `/var/log/dpkg.log` had no `precislide` entry):

```text
Dec 17 15:16:42 Loqxubuntu pkexec[11836]: sky_ruler: Executing command [USER=root] [TTY=unknown] [CWD=/home/sky_ruler] [COMMAND=/usr/bin/gdebi-gtk --non-interactive /home/sky_ruler/Downloads/precislide_0.6.4_amd64.deb]
Dec 17 15:16:42 Loqxubuntu gdebi-gtk[11836]: _gtk_css_lookup_resolve: assertion '...' failed
Dec 17 15:16:42 Loqxubuntu gdebi.desktop[11836]: /usr/share/gdebi/GDebi/SimpleGtkbuilderApp.py:32: Warning: g_object_set_data_full: assertion 'G_IS_OBJECT (object)' failed
Dec 17 15:16:42 Loqxubuntu gdebi.desktop[11836]:   self.builder.add_from_file(path)
Dec 17 15:16:42 Loqxubuntu gdebi-gtk[11836]: Can't create a GtkStyleContext without a display connection
Dec 17 15:16:45 Loqxubuntu update-notifier-crash[12089]: gdebi-gtk
```

This wrote `/var/crash/_usr_share_gdebi_gdebi-gtk.0.crash` (`6,870,233` bytes). While `gdebi-gtk` itself has this Wayland `pkexec` bug on Ubuntu, installing the `.deb` via `dpkg -i` or `apt install` exposes severe bugs in the `.deb` itself (see §2.2–§2.4).

### 2.2 CRITICAL `.deb` Archive Root Directory Mode `0700` (`drwx------ ./`)
Inspecting the filesystem tar inside `precislide_0.6.4_amd64.deb`:

```text
$ dpkg-deb --fsys-tarfile precislide_0.6.4_amd64.deb | tar -tvf - | head -n 5
drwx------ root/root         0 2026-12-17 09:51 ./
drwxr-xr-x root/root         0 2026-12-17 09:51 ./usr/
```

Extracting with `dpkg-deb -R` produced a `0700` (`drwx------`) staging root directory. Installing a `.deb` whose `./` tar entry is `0700` owned by `root:root` risks setting `/` permissions to `0700`, locking all non-root users out of `/usr`, `/bin`, `/etc`, and `/home`.

### 2.3 Hard-Linked `libddcutil.so.5` Crash + Broken `Depends:` Alternative
Running the extracted `usr/bin/precislided --version` immediately fails:

```text
./usr/bin/precislided: error while loading shared libraries: libddcutil.so.5: cannot open shared object file: No such file or directory
EXIT=127
```

`readelf -d ./usr/bin/precislided` shows `NEEDED: [libddcutil.so.5]`, whereas `DEBIAN/control` specifies:

```text
Depends: libc6 (>= 2.34), libdbus-1-3, libpipewire-0.3-0 | libpipewire-0.3-0t64, libpulse0, libasound2 | libasound2t64, libudev1, libevdev2, libddcutil4 | libddcutil5 | libddcutil3
```

`apt-cache policy` on Ubuntu `26.04` shows:
- `libddcutil4`: `(none)`
- `libddcutil3`: `Unable to locate package libddcutil3`
- `libddcutil5`: `Candidate: 2.2.5-1` (in `universe`, **not installed by default**)

Crucially, on **Ubuntu 24.04 LTS / Debian 12 / Mint 22**, `libddcutil4` *does* exist and is listed **first**, so `apt` installs `libddcutil4` (`libddcutil.so.4`), leaving `precislided` permanently broken looking for `libddcutil.so.5`.

### 2.4 `GLIBC_2.43` / `GLIBC_2.39` / `GLIBC_2.35` ABI Lock-In
`readelf -p .comment` shows the release binaries were built on GitHub Actions `ubuntu-latest` (Ubuntu `26.04` with `GCC 15.2.0` and `rustc 1.100.1`). `nm -D` shows:

```text
precislide-studio:
  U acosf@GLIBC_2.43
  U atan2f@GLIBC_2.43
  U hypotf@GLIBC_2.35
  w pidfd_getpid@GLIBC_2.39
  w pidfd_spawnp@GLIBC_2.39
precislided:
  U hypot@GLIBC_2.35
```

Meanwhile `DEBIAN/control` claims `Depends: libc6 (>= 2.34)`. Both the `.deb`'s `precislide-studio` and the standalone `precislide-studio-linux-x86_64` downloaded by `scripts/install.sh` will fail to start on **Ubuntu 24.04 LTS** (`glibc 2.39`), **Ubuntu 22.04 LTS** (`glibc 2.35`), **Debian 12** (`glibc 2.36`), **Debian 13** (`glibc 2.41`), **Linux Mint 22**, and **Pop!_OS 22.04/24.04**.

### 2.5 `precislide-studio` Fails Instead of Falling Back to Software Rendering
Testing `precislide-studio` across environments:
- **Live Ubuntu 26.04 Wayland / XWayland / `SLINT_BACKEND=winit-software`**: stays alive cleanly.
- **Wayland with broken/unavailable EGL (`__EGL_VENDOR_LIBRARY_DIRS=/nonexistent`)**: crashes immediately (`EXIT=1`):
  ```text
  Error: Error creating OpenGL display (Ok(DisplayHandle(Wayland(WaylandDisplayHandle { display: 0x5d1dd43df600 })))) with glutin: provided display handle is not supported
  ```
- **Missing display server / blocked Wayland socket**: exits (`EXIT=1`) with:
  ```text
  Error: Could not initialize backend.
  Error from Winit backend: Error initializing winit event loop: os error at .../winit-0.30.13/src/platform_impl/linux/wayland/event_loop/mod.rs:89: Could not find wayland compositor
  No backends configured.
  ```
  (or `neither WAYLAND_DISPLAY nor WAYLAND_SOCKET nor DISPLAY is set`).

Even though `studio/Cargo.toml` compiles both `renderer-femtovg` and `renderer-software`, `PrecislideStudio::new()` does not automatically catch a FemtoVG/GL failure and retry with Slint's `software` renderer.

### 2.6 Local `precislided --doctor` & `udev` `uaccess` Priority Failure
Building `precislided` locally from source (which succeeded without `ddcutil` and passed `test_curve`, `test_config`, `test_input`, `test_ipc_v2`) and running `--doctor` on Ubuntu `26.04` produced:

```text
[precislide][WARN] No working audio backend available yet; will retry lazily
[precislide][INFO] Brightness backend selected: logind (native_max=800, native_osd=0)
[precislide][INFO] OSD backend selected: gnome
precislide v0.6.4 doctor:
  [input]      touchpads=0 (MISSING permissions or device)
  [uinput]     /dev/uinput write=ok
  [backends]   audio=none bright=logind osd=gnome
  [peers]      competing_daemons=0 (none)
  [config]     rules=3 errors=0 warnings=0
EXIT=1
```

Inspection of `/usr/lib/udev/rules.d/73-seat-late.rules` explains why `90-precislide.rules` cannot grant `uaccess` even when installed:

```text
# /usr/lib/udev/rules.d/73-seat-late.rules:16
TAG=="uaccess|xaccess-*", ENV{MAJOR}!="", RUN{builtin}+="uaccess"
```

Systemd evaluates `TAG=="uaccess"` at priority **`73`**. Rules numbered **`90-*`** execute *after* `73-seat-late.rules`, so `TAG+="uaccess"` in `90-precislide.rules` is silently ignored for `/dev/input/event*` (`ID_INPUT_TOUCHPAD==1`), `/dev/uinput`, and `/dev/i2c-*`.

**Important host nuance (`uinput`)**: On this specific Ubuntu machine, `/dev/uinput` only had a `user:sky_ruler:rw-` ACL because `/usr/lib/udev/rules.d/60-steam-input.rules` (line 5) was already installed (`KERNEL=="uinput", SUBSYSTEM=="misc", TAG+="uaccess", OPTIONS+="static_node=uinput"`). On a clean Ubuntu install *without* Steam, `/dev/uinput` will also stay `DENIED` because `90-precislide.rules` runs after `73`!

### 2.7 GNOME 49 / 50 Brightness D-Bus Removal & `systemd --user` `logind` Check
Introspecting `org.gnome.SettingsDaemon.Power` on GNOME Shell `50.1` (Ubuntu `26.04`) confirms `org.gnome.SettingsDaemon.Power.Screen` no longer exists (only `org.gnome.SettingsDaemon.Power.Keyboard` remains). Display brightness moved to:
- `org.gnome.Mutter.DisplayConfig` (`/org/gnome/Mutter/DisplayConfig`):
  - Property `Backlight` (`(uaa{sv})`: `(serial, [{'connector': 'eDP-1', 'active': true, 'min': 8, 'max': 800, 'value': 800}])`)
  - Method `SetBacklight(in u serial, in s connector, in i value)`
- `org.gnome.Shell.Brightness` (`/org/gnome/Shell/Brightness`)

Because `bright_gnome.c` only checks `org.gnome.SettingsDaemon.Power.Screen`, it fails on Ubuntu 25.10/26.04+ and falls back to `logind` (`handles_native_osd=0`).

*(Verified via `systemd-run --user --wait --pipe`: on Ubuntu 26.04 GNOME, `/org/freedesktop/login1/session/auto` **does** succeed from inside a `user@1000.service` systemd unit and `precislided --probe` selects `bright=logind` (`native_max=800`). Also verified `kernel.apparmor_restrict_unprivileged_userns = 1` on Ubuntu 26.04 does not block `precislided` or `precislide-studio`, as neither uses user namespaces.)*

### 2.8 `graphical-session.target` vs Non-GNOME/KDE Ubuntu Flavors
On Ubuntu GNOME (`gnome-session@ubuntu.target`), `graphical-session.target` becomes active on login. However, on Ubuntu flavors or minimal WMs that launch via LightDM / `startx` without binding `graphical-session.target` (e.g., Xubuntu/XFCE, Lubuntu/LXQt, i3, Sway without `systemd-session` wiring), a user unit with `PartOf=graphical-session.target` / `WantedBy=graphical-session.target` (`packaging/systemd/precislided.service`) will **never auto-start on login**.

---

## 3. Prioritized Engineering Action Plan (For Next Agent)

Work through these in priority order (`P0` -> `P2`) inside the repo, keeping `AGENTS.md` invariants intact (zero `fork()`/`exec()` in hot paths, zero circular module dependencies, strict `-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Werror`, and ASan/UBSan clean).

### P0-1: Fix `.deb` Packaging Safety & Runtime Dependencies
**Files**: `scripts/package-deb.sh`, `.github/workflows/ci.yml`

1. **Fix staging root directory permissions** in `scripts/package-deb.sh`:
   - `mktemp -d` creates `STAGE` with `0700`. Immediately set `chmod 0755 "${STAGE}"`.
   - Before `dpkg-deb --build --root-owner-group`, normalize all directories in `${STAGE}` (except `DEBIAN` if needed, though `0755` for `DEBIAN` is standard):
     ```bash
     find "${STAGE}" -type d -exec chmod 0755 {} +
     chmod 0755 "${STAGE}/DEBIAN/postinst"
     ```
2. **Fix `Depends:` for both `precislided` and `precislide-studio`** in `scripts/package-deb.sh`:
   - Currently `precislide-studio` links `libfontconfig.so.1` and `libgcc_s.so.1` (`DT_NEEDED`) and `dlopen()`s `libEGL.so.1`, `libGL.so.1`, `libwayland-client.so.0`, `libwayland-egl.so.1`, `libX11.so.6`, `libX11-xcb.so.1`, `libXi.so.6`, `libXrender.so.1`, `libXcursor.so.1`, `libxkbcommon.so.0`, `libxkbcommon-x11.so.0`, none of which are declared in `Depends:`.
   - Once `libddcutil` is `dlopen()`ed (see P0-2), move `libddcutil5 | libddcutil4 | libddcutil3` to `Suggests:` (or `Recommends:`) so minimal Ubuntu installs don't pull extra X11/USB deps unnecessarily, and include `libfontconfig1`, `libgcc-s1`, `libxkbcommon0` in `Depends:` (plus `Recommends: libwayland-client0, libegl1, libx11-6, libxkbcommon-x11-0, systemd`). Better yet: generate/verify `Depends` with `dpkg-shlibdeps` or test installation inside minimal `ubuntu:22.04`, `ubuntu:24.04`, and `ubuntu:26.04` Docker containers.
3. **Improve `DEBIAN/postinst` and add `DEBIAN/prerm` / `DEBIAN/postrm`**:
   - Clean up legacy `/usr/lib/udev/rules.d/90-precislide.rules` if upgrading from `<= 0.6.4` after renaming to `60-precislide.rules`.
   - Run `udevadm control --reload-rules` and `udevadm trigger --action=change --subsystem-match=input --subsystem-match=misc --subsystem-match=i2c-dev` plus `--action=add --subsystem-match=backlight --subsystem-match=leds` (or change the rule's `ACTION` filter; see P0-4).
   - Print a post-install notice telling desktop users to enable the user daemon: `systemctl --user enable --now precislided.service` (note: do not run `systemctl --user` as `root` inside `postinst`, because `DBUS_SESSION_BUS_ADDRESS` belongs to the user session; optionally consider `systemctl --global enable` only if desired, or keep user opt-in documented clearly).
   - Document in `README.md` and release notes: **Install on Ubuntu with `sudo apt install ./precislide_<ver>_amd64.deb`** (avoid `gdebi-gtk` on Wayland).
4. **Add `lintian` gate to CI** (`.github/workflows/ci.yml` `lint-and-packaging-gates`):
   - Run `lintian --no-tag-display-limit dist/*.deb` (would have caught `non-standard-dir-perm ./ 0700 != 0755` and missing shlib dependencies immediately).

### P0-2: Eliminate Hard-Linked `libddcutil.so.5` (`dlopen` at Runtime)
**Files**: `src/backends/bright/bright_ddc.c`, `Makefile`, `meson.build`, `scripts/package-deb.sh`

1. Refactor `src/backends/bright/bright_ddc.c` to load `libddcutil` dynamically via `dlopen()` / `dlsym()` (matching `src/backends/ctx/ctx.c`'s `libX11.so.6` pattern) instead of linking `-lddcutil` at build time:
   - Try `dlopen("libddcutil.so.5", RTLD_LAZY | RTLD_LOCAL)`, then `libddcutil.so.4`, then `libddcutil.so.3` (ONLY if ABI-compatible — **verify `DDCA_Display_Info_List`, `DDCA_Display_Info`, and `DDCA_Non_Table_Vcp_Value` struct layouts between `ddcutil` 1.x `.so.3`/`.so.4` and 2.x `.so.5` in Ubuntu 22.04/24.04/26.04 headers before enabling `.so.3`/`.so.4`!** Look closely at `DDCA_Display_Info` fields like `model_name`, `dref`, `dispno` across `ddcutil` 1.2/1.4/2.x — if struct sizes/offsets changed between SONAME 4 and 5, restricting `dlopen` to `libddcutil.so.5` or compiling minimal ABI shims/feature guards prevents silent struct corruption/segfaults!).
   - Alternatively, if `ddcutil` 1.x vs 2.x ABI differs, `dlopen("libddcutil.so.5", ...)` safely and cleanly returns `-1` when absent (disabling only `bright_ext` instead of crashing the whole `precislided` binary!), and optionally support `ddcutil` CLI fallback strictly on the async worker thread (`WORKER_JOB_DDC_BRIGHT`) if no `.so.5` is present.
2. In `Makefile` (`LDFLAGS`/`BACKEND_LIBS`) and `meson.build`, keep `ddcutil_c_api.h` compile-time detection (or vendor the tiny ABI subset) without adding `-lddcutil` to `BACKEND_LIBS` (add `-ldl` only if needed on glibc `< 2.34`, though `dlopen` is already in `libc.so.6` for glibc `>= 2.34`, and `ctx.c` already calls `dlopen()`).

### P0-3: Fix `GLIBC_2.43` Baseline Lock-In in Release CI
**Files**: `.github/workflows/release.yml`, `.github/workflows/ci.yml`

1. Update `.github/workflows/release.yml`:
   - Do **not** build `precislide-studio-linux-x86_64` or the `.deb` directly on `ubuntu-latest` (`26.04`, glibc `2.43`).
   - Build `build-ubuntu-deb-studio` inside an **`ubuntu:22.04` container** (glibc `2.35`, supporting Ubuntu `22.04 LTS`, `24.04 LTS`, `26.04 LTS`, Debian `12`/`13`, Mint `21`/`22`, Pop!_OS `22.04`+), installing Rust via `rustup` + the C/Slint `-dev` dependencies.
   - Note Ubuntu `22.04` ships `libpipewire-0.3-dev` `0.3.48`, `libpulse-dev`, `libasound2-dev`, `libudev-dev`, `libevdev-dev`, `libdbus-1-dev` — all verified symbols in `precislided` (`pw_thread_loop_*`, `pw_context_*`, etc.) are standard 0.3 APIs compatible with PipeWire `0.3.48+` and `1.x`.
   - Set `Depends: libc6 (>= 2.35), ...` (or derive via `dpkg-shlibdeps`), and add a release/CI gate verifying:
     ```bash
     ! nm -D build/precislided build/precislide-ctl studio/target/release/precislide-studio | grep -E 'GLIBC_2\.(3[6-9]|4[0-9])'
     ```
2. Also fix `build-fedora-rpm` in `.github/workflows/release.yml` so it builds `precislide-studio` (or downloads/builds it in Fedora) before running `scripts/package-rpm.sh`, instead of silently shipping an RPM without `precislide-studio`.

### P0-4: Rename & Fix `udev` Rules (`90-precislide.rules` -> `60-precislide.rules`)
**Files**: `packaging/udev/90-precislide.rules` -> `packaging/udev/60-precislide.rules`, `Makefile`, `meson.build`, `scripts/package-deb.sh`, `scripts/package-rpm.sh`, `scripts/install.sh`, `scripts/precislide-setup.sh`, `src/daemon/main.c`, `README.md`, `COMPATIBILITY.md`

1. Rename `packaging/udev/90-precislide.rules` to **`packaging/udev/60-precislide.rules`** so it runs **before** `/usr/lib/udev/rules.d/73-seat-late.rules` and `TAG+="uaccess"` actually grants seat ACL access to `/dev/input/event*` (`ID_INPUT_TOUCHPAD==1`), `/dev/uinput`, and `/dev/i2c-*`.
2. Add `OPTIONS+="static_node=uinput"` to the `/dev/uinput` rule (matching `60-steam-input.rules`):
   ```udev
   KERNEL=="uinput", SUBSYSTEM=="misc", TAG+="uaccess", GROUP="input", MODE="0660", OPTIONS+="static_node=uinput"
   ```
   so `uaccess` applies cleanly to `/dev/uinput` even before the `uinput` kernel module is dynamically loaded.
3. Change `ACTION=="add"` on the `backlight` and `leds` rules to `ACTION=="add|change"` so `udevadm trigger` applies group/mode immediately without a reboot.
4. Update all references in `Makefile`, `meson.build`, `scripts/package-rpm.sh`, `scripts/install.sh`, `scripts/precislide-setup.sh`, `src/daemon/main.c` (`--doctor` message), and docs.
5. **Keyboard DWT / Modifier Chords (`typing_guard_ms`, `when.modifiers`)**:
   - Note that `90-precislide.rules` intentionally omits `ID_INPUT_KEYBOARD` to avoid exposing raw keystrokes to every desktop process via `uaccess`.
   - Update `precislided --doctor` (`src/daemon/main.c`) and `COMPATIBILITY.md` to explicitly distinguish `[touchpad]` access vs `[keyboard_dwt]` access (reporting `disabled (user not in 'input' group; DWT & modifier chords inactive)` instead of silently hiding `EACCES` on keyboard nodes).

### P1-1: Auto-Fallback to Software Rendering in `precislide-studio`
**Files**: `studio/src/main.rs`, `packaging/xdg/precislide-studio.desktop`

1. In `studio/src/main.rs` (`main()`):
   - Do not fail fatally on `PrecislideStudio::new()?` when FemtoVG/OpenGL/EGL initialization fails (`provided display handle is not supported`, broken Conda/hybrid-GPU GLVND, VMs, or minimal WMs).
   - Attempt default initialization first; if it returns `Err`, log the FemtoVG error cleanly to `stderr`, select the bundled `software` renderer via `slint::BackendSelector::new().renderer_name("software".into()).select()`, and retry `PrecislideStudio::new()`.
2. Verify Wayland `app_id` / X11 `WM_CLASS` emitted by Slint `1.19` matches `StartupWMClass=precislide-studio` in `packaging/xdg/precislide-studio.desktop` (set `app_id` explicitly if needed so GNOME Dock associates the icon and window properly).

### P1-2: Fix `.deb`/System-Package Mode in `precislide-setup.sh` & `precislide-studio`
**Files**: `scripts/precislide-setup.sh`, `scripts/precislide-cli.sh`, `studio/src/main.rs`

1. Currently, when installed to `/usr/bin` via `.deb` or `.rpm`, `studio/src/main.rs` (`find_setup_bin()`) invokes `/usr/bin/precislide-setup` without `PRECISLIDE_PREFIX`, causing `precislide-setup` to inspect `$HOME/.local`:
   - `update --check` reports `installed=0.0.0`
   - `activate` (`Start Engine`) fails and falls back to `systemctl --user restart precislided.service` (which does not `enable` the service for next login and fails on non-systemd distros)
   - `uninstall` deletes `~/.local` instead of package files
   - Running `/usr/bin/precislide update` sets `PRECISLIDE_PREFIX=/usr` and fails trying to `make install` into `/usr` without `sudo`.
2. **Fix**:
   - In `scripts/precislide-setup.sh` (and `studio/src/main.rs`), detect system package ownership (`[[ "${SCRIPT_DIR}" == "/usr/bin" ]]` or `dpkg -S "${SCRIPT_DIR}/precislided"`, `rpm -qf`, `pacman -Qo`).
   - In system-package mode:
     - `current_installed_version` must query `${SCRIPT_DIR}/precislided --version`.
     - Studio's **Start Engine** should run `systemctl --user enable --now precislided.service` (when `systemd_user_available`), or show init-specific instructions when systemd is absent.
     - `update` and `uninstall` should refuse destructive `/usr` overwrites cleanly and instruct the user to upgrade/remove via `apt` / `dnf` / `pacman` (while `update --check` can still query GitHub Releases read-only against the `/usr/bin/precislided` version).

### P1-3: Support GNOME 49 / 50+ Display Brightness (`org.gnome.Mutter.DisplayConfig`)
**Files**: `src/backends/bright/bright_gnome.c`

1. Keep `org.gnome.SettingsDaemon.Power.Screen` for Ubuntu `22.04` (GNOME 42) and `24.04` (GNOME 46).
2. Add support for **`org.gnome.Mutter.DisplayConfig`** (`/org/gnome/Mutter/DisplayConfig`):
   - Read property `org.gnome.Mutter.DisplayConfig` -> `Backlight` (`(uaa{sv})`), extracting `serial`, active `connector` (e.g. `eDP-1`), `min`, `max`, and `value`.
   - Apply via `SetBacklight(uint32 serial, string connector, int32 value)` (refreshing `serial` if needed).
   - Verify whether `org.gnome.Shell.ShowOSD` (`osd_gnome.c`) triggers properly on Ubuntu GNOME `50.1` alongside `Mutter.DisplayConfig` (since `Mutter` itself may or may not emit OSD on `SetBacklight` — test on real GNOME 49/50 and set `handles_native_osd` accordingly!).

### P1-4: Fix `WORKER_JOB_INIT_DDC` Singleton Clobber / UAF on Reload
**Files**: `src/daemon/main.c`, `src/backends/bright/bright_ddc.c`

In `src/daemon/main.c:121-129` (`async_worker_cb`), `ps_bright_select_ext()` returns `&ps_bright_ddc` (a global static struct) and calls `ddc_init(&ps_bright_ddc, cfg)`, overwriting `ps_bright_ddc.ctx` **before** `if (old) old->destroy(old);` runs. On `SIGHUP` or Studio `reload`, `old == next == &ps_bright_ddc`, so `old->destroy(old)` immediately destroys and NULLs the newly initialized `ctx`.
- **Fix**: Under `ext_mu`, destroy and clear `st->bright_ext` *before* calling `ps_bright_select_ext(st->cfg)` (or heap-allocate per-instance `PsBrightBackend` in `ps_bright_select_ext`).

### P2-1: Ubuntu GNOME & Cross-WM Hardening (`ctx.c` + Default Preset)
**Files**: `src/backends/ctx/ctx.c`, `studio/src/config_mgr.rs`, `presets/`, `docs/`

1. **`ctx.c` X11 watcher hardening (`run_x11_watcher`)**:
   - Register `XSetIOErrorHandler` and `XSetErrorHandler` so an X11/XWayland server disconnect or BadWindow race never `exit(1)`s `precislided`.
   - Parse `WM_CLASS` properly (`instance\0class\0` — prefer the second NUL-delimited class string or fall back to instance).
   - Read `format=32` `_NET_WM_PID` property as `unsigned long` (`XGetWindowProperty` returns `long` array on 64-bit platforms, not `int`).
2. **GNOME Wayland & Other Wayland WMs**:
   - Document clearly in `COMPATIBILITY.md` that stock Ubuntu GNOME Wayland does not expose focused window app/title over D-Bus without the `Focused Window D-Bus` GNOME extension (`org.gnome.Shell.Extensions.FocusedWindow`), and Wayland compositors other than Hyprland/Sway/Niri (e.g., River, Labwc, Wayfire, COSMIC) lack focus tracking until `ext_foreign_toplevel_list` / `zwlr_foreign_toplevel_manager_v1` support is added.
   - If `WAYLAND_DISPLAY` is set and no native Wayland focus watcher succeeds, consider whether optional XWayland fallback is wanted or strictly avoid misreporting XWayland-only apps as the active Wayland window.
3. **GNOME 3-Finger Gesture Overlap**:
   - In Ubuntu GNOME Wayland (`mutter`), 3-finger swipes are handled natively by GNOME Shell (Overview / Workspaces). Because `precislided` reads `/dev/input/event*` passively (`O_RDONLY`), the default `Essentials` preset (`3F swipe left/right/up -> CTRL+ALT+RIGHT/LEFT/SUPER`) double-fires alongside GNOME Shell's own gestures. Add an Ubuntu/GNOME preset or UI hint warning GNOME users when 3F swipe rules overlap native GNOME gestures.
4. **Service Auto-Start on Non-`graphical-session.target` Ubuntu Flavors / WMs**:
   - Evaluate changing `packaging/systemd/precislided.service` from `WantedBy=graphical-session.target` (or `PartOf=graphical-session.target`) to `WantedBy=default.target` with `After=graphical-session-pre.target pipewire.service pipewire-pulse.service pulseaudio.service` (or ship an XDG autostart fallback for XFCE/i3/Sway setups where `graphical-session.target` is never started). Keep `NoNewPrivileges=yes` caveat documented if users bind `exec` rules invoking `pkexec`/`sudo`.

---

## 4. Verification Matrix for the Next Agent

Before tagging the next release after applying fixes on CachyOS:

1. **Multi-Ubuntu Container Matrix in CI (`.github/workflows/ci.yml`)**:
   Add container tests for `ubuntu:22.04`, `ubuntu:24.04`, and `ubuntu:26.04`:
   - Build `.deb` on `ubuntu:22.04` (glibc `2.35` baseline).
   - Run `lintian dist/*.deb` (must pass with zero `E:` errors).
   - Verify tar entry `./` is `drwxr-xr-x` (`0755`):
     ```bash
     dpkg-deb --fsys-tarfile dist/*.deb | tar -tvf - | head -n 5
     ```
   - Verify max GLIBC symbol version in both `precislided` and `precislide-studio` is `<= GLIBC_2.35`.
   - Install `dist/*.deb` cleanly via `apt-get update && apt-get install -y ./dist/*.deb` in fresh `ubuntu:22.04`, `ubuntu:24.04`, and `ubuntu:26.04` containers:
     - `ldd /usr/bin/precislided /usr/bin/precislide-studio | grep "not found"` must be empty.
     - `/usr/bin/precislided --version`, `--validate`, and `--probe` must exit `0` without missing `libddcutil.so.*`.
     - Verify `/usr/lib/udev/rules.d/60-precislide.rules` is installed and `< 73`.
2. **Existing Gates**:
   - `make test`, `make e2e`, `cargo test --manifest-path studio/Cargo.toml`, ASan+UBSan, `shellcheck`, `desktop-file-validate`, `appstreamcli validate`, and `SIGHUP` reload under `LSan` (specifically covering `WORKER_JOB_INIT_DDC`).
3. **Live Ubuntu Desktop Smoke Check** (after switching back or in VM):
   - Install with `sudo apt install ./precislide_<ver>_amd64.deb`
   - Run `precislide doctor` -> verify `[input] touchpads=1 (ok)` without manually joining `input` group
   - Verify `systemctl --user enable --now precislided.service` runs cleanly with `PipeWire`/`PulseAudio`, brightness (`Mutter.DisplayConfig` on GNOME 49/50+), and `precislide-studio` launches in both FemtoVG and software fallback modes (`SLINT_BACKEND=winit-software` / broken EGL).
