# Ubuntu Deep-Dive & Everyday-User Compatibility Audit, Root Causes & Implementation Guide for `precislide`

**Target audience**: Next `agy` / coding agent working inside the `precislide` repository (e.g., on CachyOS/Arch) to fix Ubuntu (`.deb`), cross-distro packaging, daemon/Studio runtime bugs, and everyday-user lifecycle friction (install, first launch, Studio UX, daily reliability, upgrades, and clean uninstall) while preserving `AGENTS.md` invariants.

**Scope of this PR**: Documentation-only handoff (`docs/UBUNTU_DEEPDIVE_AND_FIX_GUIDE.md`). Zero source files were modified from this Ubuntu test machine.

---

## Table of Contents

1. [Inspected Host Environment & Release Artifacts](#1-inspected-host-environment--release-artifacts)
2. [Ubuntu Observed Crashes, Logs & Packaging Bugs](#2-ubuntu-observed-crashes-logs--packaging-bugs)
3. [Everyday-User Bugs, Ambiguities & Lifecycle Gaps (Repo Audit)](#3-everyday-user-bugs-ambiguities--lifecycle-gaps-repo-audit)
4. [Prioritized Engineering Action Plan (`P0` -> `P2`)](#4-prioritized-engineering-action-plan-p0---p2)
5. [Verification Matrix Before Next Release](#5-verification-matrix-before-next-release)

---

## 1. Inspected Host Environment & Release Artifacts

All runtime findings below were reproduced directly on an Ubuntu desktop host using the `v0.6.4` GitHub Release artifacts and the `main` source tree (`9120ea7` / `v0.6.4` `c2acb84`):

- **Host OS & Kernel**: Ubuntu `26.04.1 LTS` (`Resolute Raccoon`, `ID=ubuntu`), Linux `7.0.0-43-generic x86_64`
- **Desktop Session**: GNOME Shell `50.1` (`XDG_SESSION_TYPE=wayland`, `XDG_CURRENT_DESKTOP=ubuntu:GNOME`, `WAYLAND_DISPLAY=wayland-0`, XWayland `DISPLAY=:0`)
- **Audio & Portal Stack**: `pipewire.service`, `pipewire-pulse.service`, `wireplumber.service`, `xdg-desktop-portal.service`, `xdg-desktop-portal-gnome.service` active (`libpipewire-0.3-0t64` `1.6.2-1ubuntu1.2`, `libpulse0` `17.0`, `libasound2t64` `1.2.15.3`)
- **Hardware**: Lenovo (`83DV/LNVNB161216`), touchpad `ELAN06FA:00 04F3:327E Touchpad` (`/dev/input/event5`, `118x72 mm`, `ID_INPUT_TOUCHPAD=1`, mode `crw-rw---- root:input`), backlight `nvidia_wmi_ec_backlight` (`max=800`), `/dev/i2c-0..18` (`crw------- root:root`)
- **Session Env Quirk Observed**: Host had Conda + MangoHud variables active (`__EGL_VENDOR_LIBRARY_DIRS=/home/sky_ruler/anaconda3/share/glvnd/egl_vendor.d`, `EGL_PLATFORM=wayland`, `MANGOHUD=1`, `LD_LIBRARY_PATH` containing Conda NVIDIA libs)
- **Artifacts Tested**:
  - `precislide_0.6.4_amd64.deb` (`8,303,494` bytes)
  - `precislide-studio-linux-x86_64` (`23,191,216` bytes, mode `0664` on browser download)

---

## 2. Ubuntu Observed Crashes, Logs & Packaging Bugs

### 2.1 `.deb` GUI Install Crash (`gdebi-gtk` + `pkexec` on Ubuntu Wayland)
Double-clicking `precislide_0.6.4_amd64.deb` invoked `/usr/bin/gdebi-gtk` (Ubuntu's default `application/vnd.debian.binary-package` handler via `gdebi.desktop`). When `GDebiGtk.py:638-646` re-executed itself as root via `pkexec`, GTK3 crashed before `dpkg` unpacked anything (`dpkg -l *precislide*` showed no package installed, and `/var/log/dpkg.log` had no `precislide` entry):

```text
Dec 17 15:16:42 Loqxubuntu pkexec[11836]: sky_ruler: Executing command [USER=root] [TTY=unknown] [CWD=/home/sky_ruler] [COMMAND=/usr/bin/gdebi-gtk --non-interactive /home/sky_ruler/Downloads/precislide_0.6.4_amd64.deb]
Dec 17 15:16:42 Loqxubuntu gdebi-gtk[11836]: _gtk_css_lookup_resolve: assertion '...' failed
Dec 17 15:16:42 Loqxubuntu gdebi.desktop[11836]: /usr/share/gdebi/GDebi/SimpleGtkbuilderApp.py:32: Warning: g_object_set_data_full: assertion 'G_IS_OBJECT (object)' failed
Dec 17 15:16:42 Loqxubuntu gdebi.desktop[11836]:   self.builder.add_from_file(path)
Dec 17 15:16:42 Loqxubuntu gdebi-gtk[11836]: Can't create a GtkStyleContext without a display connection
Dec 17 15:16:45 Loqxubuntu update-notifier-crash[12089]: gdebi-gtk
```

This wrote `/var/crash/_usr_share_gdebi_gdebi-gtk.0.crash` (`6,870,233` bytes). While `gdebi-gtk` itself has this Wayland `pkexec` bug on Ubuntu, installing the `.deb` via `dpkg -i` or `apt install` exposes severe bugs in the `.deb` itself (§2.2–§2.4), and `README.md` currently gives **zero instructions** on how to install `.deb` or `.rpm` releases (`sudo apt install ./precislide_<ver>_amd64.deb`).

### 2.2 CRITICAL `.deb` Archive Root Directory Mode `0700` (`drwx------ ./`)
Inspecting the filesystem tar inside `precislide_0.6.4_amd64.deb`:

```text
$ dpkg-deb --fsys-tarfile precislide_0.6.4_amd64.deb | tar -tvf - | head -n 5
drwx------ root/root         0 2026-12-17 09:51 ./
drwxr-xr-x root/root         0 2026-12-17 09:51 ./usr/
```

`scripts/package-deb.sh:15` uses `mktemp -d` (which creates `STAGE` with `0700`) and never `chmod 0755`s `${STAGE}` before `dpkg-deb --build --root-owner-group`. Extracting with `dpkg-deb -R` produced a `0700` (`drwx------`) root staging directory; shipping `./` with mode `0700` owned by `root:root` risks changing `/` permissions to `0700`, locking all non-root users out of `/usr`, `/bin`, `/etc`, and `/home`.

### 2.3 Hard-Linked `libddcutil.so.5` Crash + Broken `Depends:` Alternative
Running the extracted `usr/bin/precislided --version` fails immediately when `libddcutil5` is absent:

```text
./usr/bin/precislided: error while loading shared libraries: libddcutil.so.5: cannot open shared object file: No such file or directory
EXIT=127
```

`readelf -d ./usr/bin/precislided` shows `NEEDED: [libddcutil.so.5]`, whereas `scripts/package-deb.sh:35` (`DEBIAN/control`) specifies:

```text
Depends: libc6 (>= 2.34), libdbus-1-3, libpipewire-0.3-0 | libpipewire-0.3-0t64, libpulse0, libasound2 | libasound2t64, libudev1, libevdev2, libddcutil4 | libddcutil5 | libddcutil3
```

`apt-cache policy` on Ubuntu `26.04` shows `libddcutil4: (none)`, `libddcutil3: Unable to locate package`, and `libddcutil5: 2.2.5-1` (in `universe`, not installed by default). On **Ubuntu 24.04 LTS / Debian 12 / Linux Mint 22**, `libddcutil4` *does* exist and is listed **first**, so `apt` satisfies the dependency with `libddcutil4` (`libddcutil.so.4`), leaving `precislided` permanently unable to start because it hard-links `libddcutil.so.5`.

### 2.4 `GLIBC_2.43` / `GLIBC_2.39` / `GLIBC_2.35` ABI Lock-In
`.github/workflows/release.yml:13` builds on `ubuntu-latest` (Ubuntu `26.04` with `GCC 15.2.0` and `rustc 1.100.1`). `nm -D` shows:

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

Meanwhile `DEBIAN/control` claims `Depends: libc6 (>= 2.34)`, and `scripts/install.sh` downloads `precislide-studio-linux-x86_64` from GitHub Releases onto **any** `x86_64` Linux distro. Both `.deb` binaries and standalone `precislide-studio-linux-x86_64` fail to launch on **Ubuntu 24.04 LTS** (`glibc 2.39`), **Ubuntu 22.04 LTS** (`glibc 2.35`), **Debian 12** (`glibc 2.36`), **Debian 13** (`glibc 2.41`), **Linux Mint 21/22**, and **Pop!_OS 22.04/24.04**. Also `.deb` `Depends:` omits `precislide-studio` shared library requirements (`libfontconfig1`, `libgcc-s1`, `libxkbcommon0`, etc.).

### 2.5 `precislide-studio` Fails Instead of Falling Back to Software Rendering
Testing `precislide-studio` across display/GPU states:
- **Live Ubuntu 26.04 Wayland / XWayland / `SLINT_BACKEND=winit-software`**: runs cleanly.
- **Wayland with broken/unavailable EGL (`__EGL_VENDOR_LIBRARY_DIRS=/nonexistent`, Conda/hybrid-GPU GLVND conflicts, minimal VMs)**: crashes immediately (`EXIT=1`):
  ```text
  Error: Error creating OpenGL display (Ok(DisplayHandle(Wayland(WaylandDisplayHandle { display: 0x5d1dd43df600 })))) with glutin: provided display handle is not supported
  ```
- **Missing display server / blocked Wayland socket**: exits (`EXIT=1`) with:
  ```text
  Error: Could not initialize backend.
  Error from Winit backend: Error initializing winit event loop: os error at .../winit-0.30.13/src/platform_impl/linux/wayland/event_loop/mod.rs:89: Could not find wayland compositor
  No backends configured.
  ```

Even though `studio/Cargo.toml:9` compiles both `renderer-femtovg` and `renderer-software`, `studio/src/main.rs:322` (`PrecislideStudio::new()?`) fails fatally instead of catching a GPU/GL initialization error and falling back to Slint's bundled `software` renderer.

### 2.6 `udev` `uaccess` Priority Failure (`90-*` > `73-seat-late.rules`) & Static Node Gap
Building locally from source (which succeeded without `ddcutil` and passed `make test`) and running `--doctor` on Ubuntu `26.04` produced:

```text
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

*(Note: `audio=none` in that run occurred only when `/run/user/1000` was hidden by the isolated sandbox; `pipewire` / `pulse` active normally in a live user session.)*

`/usr/lib/udev/rules.d/73-seat-late.rules:16` evaluates:

```text
TAG=="uaccess|xaccess-*", ENV{MAJOR}!="", RUN{builtin}+="uaccess"
```

Because `packaging/udev/90-precislide.rules` is numbered **`90`**, it runs **after `73`**, so `TAG+="uaccess"` is silently ignored for `/dev/input/event*` (`ID_INPUT_TOUCHPAD==1`), `/dev/uinput`, and `/dev/i2c-*`.

**Important host nuance (`/dev/uinput`)**: On the Ubuntu test host, `/dev/uinput` only reported `write=ok` because `/usr/lib/udev/rules.d/60-steam-input.rules` (line 5) was already installed with `OPTIONS+="static_node=uinput"`. On a fresh Ubuntu install *without* Steam, `/dev/uinput` also stays denied until the rule is `< 73` **and** includes `OPTIONS+="static_node=uinput"`. In addition, `backlight` and `leds` rules use `ACTION=="add"`, so `udevadm trigger` (which defaults to `change`) does not re-apply them without a reboot or `--action=add`.

### 2.7 GNOME 49 / 50 Brightness D-Bus Removal & `graphical-session.target` Assumptions
- On Ubuntu `26.04` (`GNOME Shell 50.1`), `org.gnome.SettingsDaemon.Power.Screen` no longer exists (only `.Keyboard` remains). Brightness moved to **`org.gnome.Mutter.DisplayConfig`** (`/org/gnome/Mutter/DisplayConfig`): property `Backlight` (`(uaa{sv})`) + method `SetBacklight(in u serial, in s connector, in i value)`. Because `src/backends/bright/bright_gnome.c` only queries `SettingsDaemon.Power.Screen`, GNOME native brightness/OSD fails and falls back to `logind` (`handles_native_osd=0`). *(Verified via `systemd-run --user`: `/org/freedesktop/login1/session/auto` succeeds cleanly inside `user@1000.service` on Ubuntu 26.04, and `kernel.apparmor_restrict_unprivileged_userns = 1` does not block `precislided` or `precislide-studio`.)*
- `packaging/systemd/precislided.service` uses `PartOf=graphical-session.target` and `WantedBy=graphical-session.target`. On Ubuntu flavors and minimal WMs that launch via LightDM / `startx` without activating `graphical-session.target` (XFCE/Xubuntu, LXQt/Lubuntu, i3, minimal Sway), the unit never auto-starts on login.

---

## 3. Everyday-User Bugs, Ambiguities & Lifecycle Gaps (Repo Audit)

Beyond Ubuntu-specific issues, auditing the user-facing lifecycle (`README.md`, `install.sh`, `precislide-setup.sh`, `precislide-cli.sh`, `package-deb.sh`, `package-rpm.sh`, `release.yml`, `meson.build`, `presets/config.toml.example`, `src/`, `studio/`) uncovered concrete everyday-user bugs and confusing ambiguities:

### 3.1 Clean Uninstall & Removal Gaps (System Packages, User State, Autostart, Dangling Processes)
Observed while performing a clean uninstall from Ubuntu and auditing uninstall code paths:

1. **`.deb` and `.rpm` packages have NO `prerm`/`postrm` or `%preun`/`%postun` scripts** (`scripts/package-deb.sh`, `scripts/package-rpm.sh`):
   - `apt remove` / `apt purge precislide` does **not** run `udevadm control --reload-rules` or `udevadm trigger` on removal (the user had to manually run `sudo apt autoremove -y --purge && sudo udevadm control --reload-rules` to clean `libddcutil5` and udev state).
   - Running user-session `precislided` daemons remain alive in RAM after `apt purge` removes `/usr/bin/precislided`, keeping `/dev/uinput` and touchpad evdev fds open until logout/reboot.
   - User-level systemd enable symlinks (`~/.config/systemd/user/graphical-session.target.wants/precislided.service`) and user config (`~/.config/precislide/config.toml`) are not cleanly documented or removed on purge.
2. **Studio & `precislide-setup` break when installed from `.deb` / `.rpm` / `pacman`** (`studio/src/main.rs:275-292, 735-849`, `scripts/precislide-setup.sh`, `scripts/precislide-cli.sh`):
   - `find_setup_bin()` invokes `/usr/bin/precislide-setup` without `PRECISLIDE_PREFIX`. `precislide-setup.sh:19` defaults `PREFIX` to `$HOME/.local`.
   - Clicking **Check for Updates** reports `installed=0.0.0`.
   - Clicking **Uninstall** -> **Confirm Clean Uninstall** or **Uninstall & Purge Everything** in Studio does **not** remove `/usr/bin/precislide*`, `/usr/lib/udev/rules.d/*precislide*`, or the package — yet Studio prints `"Uninstalled precislide cleanly"`!
   - Clicking **Start Engine** runs `/usr/bin/precislide-setup install`, which fails looking for `Makefile` in `~/.local/share/precislide-src` and falls back to `systemctl --user restart precislided.service` (`studio/src/main.rs:837`), which **does not `enable` the service** for next login and fails silently on non-systemd distros!
   - Running `/usr/bin/precislide update` (`scripts/precislide-cli.sh:6, 33-34`) sets `PRECISLIDE_PREFIX=/usr` and tries to `make install` into `/usr` without `sudo`.
   - Note also: `studio/src/main.rs:800, 824, 837, 844` uses `let _ = Command::new("systemctl")...`, completely **discarding exit status and stderr** and always reporting `"Started/Stopped/Disabled precislided systemd user service"` even if `systemctl` failed or does not exist!
3. **`scripts/precislide-setup.sh` (`cmd_uninstall`, lines 482–540) gaps**:
   - **Orphan XDG autostart not cleaned**: On the Ubuntu test host, an orphan `/home/sky_ruler/.config/autostart/precislide-daemon.desktop` existed in `~/.config/autostart/`, and zero files in the `v0.6.4` repo clean `~/.config/autostart/*precislide*` on `uninstall` or `revert` (`grep autostart` hits only `COMPATIBILITY.md:84`).
   - **Non-systemd running processes not stopped**: `cmd_uninstall` only calls `systemctl --user stop`, leaving manually launched `precislided`, OpenRC, `runit`, or autostart instances running.
   - **Hardcoded udev path**: Only checks `/etc/udev/rules.d/90-precislide.rules` (`lines 527-537`), ignoring `60-precislide.rules` and `/usr/lib/udev/rules.d/`.
   - **Deletes `~/...` without package check & leaves cache**: Unconditionally deletes `${DATA_HOME}/precislide-src` and ignores `${XDG_CACHE_HOME:-$HOME/.cache}/precislide*`.

### 3.2 First-Run & Cross-Distro Setup Ambiguities for Normal Users
1. **`~/.local/bin` PATH & `.desktop` Launcher Failure (`install.sh` + `precislide-studio.desktop`)**:
   - `scripts/install.sh` installs binaries to `$HOME/.local/bin` (`PREFIX=$HOME/.local`). On default Ubuntu Desktop and distros where `~/.local/bin` is not in the active shell/systemd user session `PATH`, typing `precislide` immediately after `install.sh` fails with `command not found`, and `packaging/xdg/precislide-studio.desktop:6` (`Exec=precislide-studio`, un-prefixed!) can fail to launch from the GNOME/KDE app grid! (By contrast, `precislide-revert.desktop` in `precislide-setup.sh:213` uses `${BINDIR}/precislide-setup`, and `precislided.service` substitutes `@BINDIR@`.)
2. **Fedora RPM Ships Without `precislide-studio` (`release.yml:37-50` & `scripts/package-rpm.sh`)**:
   - In `.github/workflows/release.yml`, `build-fedora-rpm` does not build or copy `precislide-studio`, so `HAVE_STUDIO=0` in `package-rpm.sh:16-20`. Fedora users installing the official `.rpm` get no GUI app; running `precislide` prints `"Run 'precislide update' or 'make install-studio'"`, neither of which works for an `.rpm` user.
3. **Standalone `precislide-studio-linux-x86_64` Release Confusion**:
   - Users downloading `precislide-studio-linux-x86_64` from GitHub Releases get a `0664` non-executable ELF that has no `precislided` daemon alongside it, so Studio opens as `"Engine Inactive"` and clicking **Start Engine** silently fails. Release notes / `README.md` need a clear **"How to Install on Your Distro"** table (`.deb` via `sudo apt install ./precislide_*.deb`, `.rpm` via `sudo dnf install ./precislide-*.rpm`, Arch `PKGBUILD`, vs `install.sh`, vs standalone Studio binary).
4. **`.deb` / `.rpm` Post-Install Service Activation Ambiguity**:
   - Installing a `.deb`/`.rpm` places `/usr/lib/systemd/user/precislided.service` on disk **without** enabling/starting it in the user's session. A normal user who installs the `.deb`, optionally reboots, and tries 4-finger swipe sees zero response unless they run `systemctl --user enable --now precislided.service` (or open Studio and click a fixed **Start Engine**).
5. **`meson.build` Udev Prefix Bug (`meson.build:164-168`)**:
   - `meson.build` installs udev rules to `join_paths(get_option('prefix'), 'lib/udev/rules.d')`, which with Meson's default `prefix=/usr/local` places them in `/usr/local/lib/udev/rules.d` — a directory systemd-udevd **ignores**. Should follow `Makefile`'s `/etc/udev/rules.d` or accept a `-Dudevrulesdir=...` option defaulting to `/usr/lib/udev/rules.d` / `/etc/udev/rules.d`.
6. **Non-systemd Distro Packaging Templates Left Unwired**:
   - `packaging/openrc/precislided.initd` and `packaging/runit/precislided/run` exist in git (`COMPATIBILITY.md:84`), but neither `Makefile`, `scripts/install.sh`, nor `scripts/precislide-setup.sh` installs or enables them, nor detects OpenRC/runit/s6/dinit cleanly in **Start Engine** / `--doctor`.

### 3.3 Studio & Engine Behavioral Bugs / UX Traps
1. **BUG — Studio Shortcut Recorder Emits Key Names That `precislided` Silently Drops!**
   - `studio/src/main.rs:156-165` (`normalize_recorded_key`) encodes punctuation keys into **`COMMA`**, **`DOT`**, **`SLASH`**, **`SEMICOLON`**, **`LEFTBRACE`**, **`RIGHTBRACE`**, **`BACKSLASH`**, **`GRAVE`** (and `studio/src/main.rs:1066` literally unit-tests `CTRL+DOT`!).
   - **HOWEVER**, `src/actions/uinput_device.c:152-191` (`ps_actions_parse_key`) **does not recognize ANY of those 8 key names** (nor `APOSTROPHE`, `CAPSLOCK`, `INSERT`, `NUMLOCK`, `SCROLLLOCK`, `SYSRQ` aliases)!
   - Result: Any normal user recording `CTRL+.` (VS Code quick fix / emoji), `CTRL+,` (Settings), `CTRL+/` (comment toggle), `CTRL+\`` (terminal), etc. in Studio writes `keys = ["CTRL", "DOT"]` to `config.toml`, and `precislided` receives `0` from `ps_actions_parse_key("DOT")`, firing only `CTRL` with no error shown!
   - Also in `studio/ui/main.slint:770-791`:
     - Pure modifier keys like `SUPER` (GNOME Overview) cannot be recorded because `ev.text == ""` when pressing Super/Ctrl/Alt alone, and shifted punctuation (`!`, `?`, `:`, `<`, `>`, `_`) hits `_ => String::new()` in `normalize_recorded_key`, producing an incomplete modifier-only shortcut like `"SHIFT"`.
2. **"Natural Scroll" Toggle Ambiguity in Studio (`main.slint:401-405` vs `classifier.c:672`)**:
   - Studio places **"Natural Scroll"** prominently in the top strip of the `Gestures` tab, leading normal users to assume it reverses volume/brightness swipe direction or workspace left/right.
   - In reality (`src/gesture/classifier.c:672`), `cfg->natural_scroll` **only** inverts `action = "rel_scroll"` (`PS_ACTION_REL_SCROLL`), which Studio cannot even create (`main.slint:730` only exposes `slider`, `key`, `mpris`, `mouse_btn`, `exec`)! Meanwhile `invert_vol` / `invert_bright` exist in `config.c:590-591` but aren't exposed in Studio Globals at all.
3. **Default Config & `allow_two_finger` Divergence Between Daemon, Studio, and Example Config**:
   - `src/config/config.c:325-356` (`populate_default_gestures`) loads only **3 rules** (`vol_4f_default`, `bright_4f_default`, `media_4f_tap_default`) with `allow_two_finger = 0` (`config.c:286`).
   - `studio/src/config_mgr.rs:44-63` (`StudioConfig::default()`) opens with **9 rules** (`Essentials` preset: 3F swipes, 3F tap, 2F pinch zoom, 1F right-edge brightness + 4F rules) and `allow_two_finger: true`. Normal users see 9 gestures in Studio and think they are active before clicking **Apply Changes**; even if they copy `/usr/share/precislide/config.toml.example`, they still only get 3 gestures because `presets/config.toml.example` defines **no `[[gesture]]` rules** and **omits `[general]` header**!
   - Furthermore, `studio/src/config_mgr.rs:277` (`load_config`) defaults `allow_two_finger` to `false` when absent from TOML, contradicting `StudioConfig::default()` line `50` (`true`).
4. **15s Auto-Revert Guard Can Delete a User's Brand-New Config (`studio/src/main.rs:640-658, 1001-1017`)**:
   - When a first-time user has no `config.toml` yet (`s.backup_raw` is `None`), clicks presets/adds rules, hits **Apply Changes**, and tests a gesture for 15 seconds without clicking **Keep (15s)**, `restore_raw_config(None)` **deletes `config.toml` completely**, wiping all of the user's changes silently!
5. **1-Finger Right Edge vs Corner Zone Overlap (`src/gesture/matcher.c:24-43`)**:
   - Default `Essentials` preset binds `bright_edge_1f` (`1F Swipe Up/Down -> Brightness`) to `zone = "right_edge"`. With `corner_size_mm = 16.0` and `edge_width_mm = 10.0`, `ps_gesture_classify_zone()` checks corners **before** edges. On a standard `72 mm` tall laptop touchpad, `top_right_corner` (`16 mm`) + `bottom_right_corner` (`16 mm`) consume **`44%`** of the right edge! Starting a 1F edge slide near the top-right or bottom-right gets classified as a corner (`has_1f_edge_rule` returns `0`), so the edge brightness slider intermittently "just moves the cursor".
6. **`precislided --doctor` Visibility Gaps for Everyday Debugging (`src/daemon/main.c:687-715`)**:
   - Hardcodes old filename: `DENIED (install 90-precislide.rules)` (`line 704`).
   - Does **not** check or report keyboard DWT / modifier-chord readiness (`im.kbd_count`), external monitor (`bright_ext`), or window focus backend status (`org.gnome.Shell.Extensions.FocusedWindow` absent on stock GNOME Wayland). Users with `typing_guard_ms` or `Per-App Rules` silently get no effect with no hint why.
   - Studio's Health badges (`main.slint:1126-1143`) show `0 Touchpad(s)` / `uinput blocked` with **no remediation command or copyable fix** for GUI users.
7. **GNOME 3-Finger Gesture Double-Trigger & Per-App Empty Focus**:
   - Stock Ubuntu GNOME Wayland handles 3-finger swipe up/down/left/right natively in `mutter`. Because `precislided` reads `evdev` passively, `Essentials` / `macOS Feel` 3F swipes double-fire alongside GNOME Shell.
   - On GNOME Wayland without the `Focused Window D-Bus` extension, `focus_app` stays empty; Per-App Rules and `app_vol:focused` quietly match nothing unless user knows to install that extension (or check X11 / KDE / Hyprland / Sway / Niri).
8. **`Studio` Editing Advanced Rule Types (`key_hold`, `rel_scroll`, corners)**:
   - `config_mgr.rs` parses `rel_scroll` and `key_hold` and `*_corner` zones, and `config_mgr.rs:488-507` checks `g.action == "key"` (missing `key_hold`). Because `main.slint:730` excludes `rel_scroll` and `key_hold` and `704-718` excludes corner zones, everyday users cannot bind scroll gestures, interactive Alt-Tab (`key_hold`), or corner taps in Studio at all without hand-editing TOML.

---

## 4. Prioritized Engineering Action Plan (`P0` -> `P2`)

Work through these in priority order (`P0` -> `P2`) inside the repo, keeping `AGENTS.md` invariants intact (zero `fork()`/`exec()` in hot paths, zero circular module dependencies, strict `-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Werror`, and ASan/UBSan clean).

### P0-1: Fix `.deb` / `.rpm` Packaging Safety, Scripts, Dependencies & CI Gates
**Files**: `scripts/package-deb.sh`, `scripts/package-rpm.sh`, `.github/workflows/release.yml`, `.github/workflows/ci.yml`, `meson.build`, `README.md`

1. **Fix `.deb` staging root permissions (`0755`)** in `scripts/package-deb.sh`:
   - Immediately after `STAGE="$(mktemp -d ...)"`, set `chmod 0755 "${STAGE}"`, and before `dpkg-deb --build`:
     ```bash
     find "${STAGE}" -type d -exec chmod 0755 {} +
     ```
2. **Require `precislide-studio` in release packages (or fail loudly)** in `scripts/package-deb.sh` and `.github/workflows/release.yml`:
   - In `package-deb.sh`, fail (unless `--no-studio` is explicitly passed) if `studio/target/release/precislide-studio` is missing so releases never silently omit Studio.
   - In `.github/workflows/release.yml` (`build-fedora-rpm`), install `rust`/`cargo` + Wayland/GL/XKB/fontconfig devel packages (or consume the `glibc 2.35`-built `precislide-studio` artifact!) so the `.rpm` actually ships `precislide-studio` and `/usr/share/applications/precislide-studio.desktop`.
3. **Fix `.deb` `Depends:`, `prerm`, `postinst`, `postrm` & RPM `%post`/`%preun`/`%postun`**:
   - Once `libddcutil` is loaded dynamically (P0-2), move `libddcutil5 | libddcutil4 | libddcutil3` to `Recommends:` / `Suggests:`.
   - Declare `precislide-studio` shared-library runtime deps (`libfontconfig1`, `libgcc-s1`, `libxkbcommon0` in `Depends:`, plus `Recommends: libwayland-client0, libegl1, libx11-6, libxkbcommon-x11-0, systemd`) — ideally generated/checked via `dpkg-shlibdeps`.
   - In `DEBIAN/postinst`: remove legacy `/usr/lib/udev/rules.d/90-precislide.rules` on upgrade, reload & trigger udev (`--action=change` for `input`/`misc`/`i2c-dev` and `--action=add` for `backlight`/`leds`), refresh icon/desktop caches, and print concise user activation instructions (`systemctl --user enable --now precislided.service`).
   - Add `DEBIAN/prerm` and `DEBIAN/postrm` (and RPM `%preun`/`%postun`): on `remove`/`purge`, run `udevadm control --reload-rules` + `udevadm trigger`, and print clear per-user cleanup note (stop user service / remove `~/.config/precislide` if purging). Consider `pkill -TERM -x precislided` only safely/never failing package removal, or document `systemctl --user disable --now precislided.service`.
4. **Fix `meson.build:164-168` udev install dir**:
   - Add `udev_rules_dir` option (default `/etc/udev/rules.d` or `/usr/lib/udev/rules.d` when `prefix=/usr`) instead of writing to `/usr/local/lib/udev/rules.d` where udev never reads it.
5. **Add `lintian` gate to CI** (`.github/workflows/ci.yml`):
   - Run `lintian --no-tag-display-limit dist/*.deb` (catches `non-standard-dir-perm ./ 0700 != 0755`, missing shlib deps, maintainer-script bugs).

### P0-2: Eliminate Hard-Linked `libddcutil.so.5` (`dlopen` at Runtime)
**Files**: `src/backends/bright/bright_ddc.c`, `Makefile`, `meson.build`, `scripts/package-deb.sh`

1. Refactor `src/backends/bright/bright_ddc.c` to `dlopen()` `libddcutil` at runtime (matching `src/backends/ctx/ctx.c`'s `libX11.so.6` pattern) instead of linking `-lddcutil` in `BACKEND_LIBS`:
   - Prefer `dlopen("libddcutil.so.5", RTLD_LAZY | RTLD_LOCAL)`.
   - Before adding fallback to `.so.4`/`.so.3`, **explicitly verify `DDCA_Display_Info_List`, `DDCA_Display_Info`, and `DDCA_Non_Table_Vcp_Value` ABI field offsets** between `ddcutil` 1.x (Ubuntu 22.04/24.04) and `2.x` (Ubuntu 26.04/Arch) headers; if structs differ across SONAMEs, restrict `dlopen` to `libddcutil.so.5` (and optionally fall back to `ddcutil` CLI on `WORKER_JOB_DDC_BRIGHT` only) so absence cleanly disables `bright_ext` instead of crashing `precislided`!
2. In `Makefile` & `meson.build`, detect headers for compile-time structs/constants without forcing `DT_NEEDED: libddcutil.so.*` onto `precislided`.

### P0-3: Fix `GLIBC_2.43` Baseline Lock-In in Release CI
**Files**: `.github/workflows/release.yml`, `.github/workflows/ci.yml`

1. Build `build-ubuntu-deb-studio` inside an **`ubuntu:22.04` container** (`glibc 2.35` baseline) with `rustup` + `-dev` packages so `.deb` and `precislide-studio-linux-x86_64` work on Ubuntu `22.04 LTS`, `24.04 LTS`, `26.04 LTS`, Debian `12`/`13`, Mint `21`/`22`, Pop!_OS `22.04`+, and Arch/Fedora.
2. Add a release/CI gate verifying max GLIBC symbol version in `precislided`, `precislide-ctl`, and `precislide-studio`:
   ```bash
   ! nm -D build/precislided build/precislide-ctl studio/target/release/precislide-studio | grep -E 'GLIBC_2\.(3[6-9]|4[0-9])'
   ```
3. Fix `README.md` and release body notes to clearly document `.deb` (`sudo apt install ./precislide_<ver>_amd64.deb`, warning against `gdebi-gtk` on Wayland), `.rpm` (`sudo dnf install ./precislide-*.rpm`), `install.sh` (including `export PATH="$HOME/.local/bin:$PATH"` / re-login hint), and that `precislide-studio-linux-x86_64` needs `chmod +x` and `precislided`.

### P0-4: Rename & Fix `udev` Rules (`90-precislide.rules` -> `60-precislide.rules`)
**Files**: `packaging/udev/90-precislide.rules` -> `packaging/udev/60-precislide.rules`, `Makefile`, `meson.build`, `scripts/package-deb.sh`, `scripts/package-rpm.sh`, `scripts/install.sh`, `scripts/precislide-setup.sh`, `src/daemon/main.c`, `README.md`, `COMPATIBILITY.md`

1. Rename `90-precislide.rules` -> **`60-precislide.rules`** so it runs **before** `/usr/lib/udev/rules.d/73-seat-late.rules` and `TAG+="uaccess"` grants `/dev/input/event*` (`ID_INPUT_TOUCHPAD==1`), `/dev/uinput`, and `/dev/i2c-*` ACLs.
2. Add `OPTIONS+="static_node=uinput"` to the `/dev/uinput` rule:
   ```udev
   KERNEL=="uinput", SUBSYSTEM=="misc", TAG+="uaccess", GROUP="input", MODE="0660", OPTIONS+="static_node=uinput"
   ```
3. Change `ACTION=="add"` on `backlight` and `leds` rules to `ACTION=="add|change"` so `udevadm trigger` applies permissions immediately without rebooting.
4. Update every reference (`Makefile`, `meson.build`, `package-rpm.sh`, `install.sh`, `precislide-setup.sh`, `src/daemon/main.c` line 704, docs).
5. In `src/daemon/main.c` (`run_doctor`), add explicit diagnostics for:
   - `[keyboard]` (`kbd_count=%d`: report whether `typing_guard_ms` DWT & `when.modifiers` are active vs needing `input` group so raw keystrokes stay opt-in)
   - `[focus]` (report active watcher/status, noting GNOME Wayland requires `Focused Window D-Bus` extension for per-app rules).

### P1-1: Make `precislide-setup` & Studio Lifecycle Work Cleanly for Package Installs AND Everyday Clean Uninstall
**Files**: `scripts/precislide-setup.sh`, `scripts/precislide-cli.sh`, `studio/src/main.rs`, `studio/ui/main.slint`, `packaging/xdg/precislide-studio.desktop`

1. **Detect system-package mode** in `scripts/precislide-setup.sh` and `studio/src/main.rs`:
   - Detect when `SCRIPT_DIR` (or `current_exe()`) is `/usr/bin` / `/usr/local/bin` or owned by `dpkg -S` / `rpm -qf` / `pacman -Qo`.
   - In system-package mode:
     - `current_installed_version` queries `${SCRIPT_DIR}/precislided --version` (not `$HOME/.local/bin`).
     - **Start Engine** runs `systemctl --user enable --now precislided.service` (not `setup install` -> restart) and **checks the command exit status/stderr**, showing an actionable message (or OpenRC/runit command when systemd is absent) instead of discarding errors with `let _ =`.
     - `update` (without `--check`) and `uninstall` cleanly refuse destructive `/usr` writes and instruct the user to use `sudo apt upgrade` / `sudo apt purge precislide && sudo apt autoremove --purge` (or `dnf`/`pacman`); **in `--purge` mode**, offer/perform cleaning user-level `precislided.service` disablement, `~/.config/autostart/*precislide*`, `~/.config/precislide`, and `~/.local/state/precislide`, while displaying the exact `sudo apt purge` / `dnf` / `pacman` command for system files!
2. **Fix `cmd_uninstall` & `cmd_revert` (`scripts/precislide-setup.sh`)**:
   - Stop any running `precislided` instance cleanly via `${BINDIR}/precislide-ctl stop` / `SIGTERM` on the runtime lock PID / `pkill -u "$(id -u)" -x precislided` (not only `systemctl --user stop`, which misses manually run, OpenRC, `runit`, or autostart instances!).
   - Clean any `~/.config/autostart/precislide-daemon.desktop` (and `precislided.desktop`) and `${XDG_CACHE_HOME:-$HOME/.cache}/precislide*` on `uninstall --purge`.
   - Check both `60-precislide.rules` and legacy `90-precislide.rules` in `/etc/udev/rules.d/` and `/usr/lib/udev/rules.d/`, and run `udevadm control --reload-rules && udevadm trigger` when removable.
   - If invoked from inside a running `precislide-studio`, clearly inform the user that user files are removed and they can close the Studio window.
3. **Fix `.desktop` launcher path (`packaging/xdg/precislide-studio.desktop` + `precislide-setup.sh`)**:
   - Use template substitution (e.g., `Exec=@BINDIR@/precislide-studio`, substituted by `Makefile` and `precislide-setup.sh`) or check `${BINDIR}` in `precislide-setup.sh` when installing `APP_DESKTOP` so app-menu launches work cleanly for `~/.local/bin` installs even when `~/.local/bin` is not in systemd's desktop `PATH`.

### P1-2: Fix Studio Key Recorder <-> `uinput` Key Map & Daily Config UX Bugs
**Files**: `src/actions/uinput_device.c`, `studio/src/main.rs`, `studio/src/config_mgr.rs`, `studio/ui/main.slint`, `src/config/config.c`, `src/gesture/matcher.c`, `presets/config.toml.example`

1. **Fix dropped recorded keys in `src/actions/uinput_device.c:152-191`**:
   - Add all punctuation and common keys emitted by Studio (`normalize_recorded_key`) and `<linux/input-event-codes.h>`: `COMMA` (`KEY_COMMA`), `DOT` (`KEY_DOT`), `SLASH` (`KEY_SLASH`), `SEMICOLON` (`KEY_SEMICOLON`), `APOSTROPHE` (`KEY_APOSTROPHE`), `LEFTBRACE` (`KEY_LEFTBRACE`), `RIGHTBRACE` (`KEY_RIGHTBRACE`), `BACKSLASH` (`KEY_BACKSLASH`), `GRAVE` (`KEY_GRAVE`), `CAPSLOCK` (`KEY_CAPSLOCK`), `INSERT` (`KEY_INSERT`), `NUMLOCK` (`KEY_NUMLOCK`), `SCROLLLOCK` (`KEY_SCROLLLOCK`), `PAUSE` (`KEY_PAUSE`).
   - Fix `studio/src/main.rs:124-178` & `studio/ui/main.slint:770-791` to handle shifted punctuation (`!`/`1`, `?`/`/`, `:`/`:`, `<`/`,`, `>`/`.`, etc.) and let users pick/record `SUPER`, `TAB`, `ESC` cleanly.
2. **Fix `Natural Scroll`, first-run config divergence & 15s Guard Data Loss**:
   - Fix `studio/src/config_mgr.rs`: make `StudioConfig::default()` and `load_config()` agree on `allow_two_finger` (`false` when unused or clearly synced; remember `save_config_atomic` already auto-enables `allow_two_finger` when 2F rules exist), align `src/config/config.c` (`populate_default_gestures`) vs Studio `Essentials` (or explicitly label unapplied preset preview in Studio until applied), and ship a complete `presets/config.toml.example` with `[general]` section and commented starter `[[gesture]]` rules.
   - Fix `studio/ui/main.slint`: clarify `"Natural Scroll"` (`"Natural Scroll (Rel-Scroll Actions)"` and expose `"Invert Volume Swipe"` / `"Invert Brightness Swipe"` or make clear where per-rule Reverse applies).
   - Fix **15s Auto-Revert Guard** (`studio/src/main.rs:640-658, 1001-1017`): when creating a **brand-new** `config.toml` (`backup_raw` was `None`), do **not** silently delete the user's first saved config on timeout (or warn prominently and pause/skip auto-delete on initial creation, reserving destructive revert for edits over an existing config).
   - Add a **remediation hint + copyable command** on Studio's System tab whenever `touchpads == 0` or `uinput_ready == 0`.
3. **Fix `right_edge` / corner zone overlap (`src/gesture/matcher.c:24-43`)**:
   - Do not classify edge strips inside corner boxes as `*_corner` (making `right_edge` fail on the top/bottom 16 mm of the pad!) unless an enabled rule actually targets corners (or check corner zone only for matching corner rules / tap-click gestures).

### P1-3: Auto-Fallback to Software Rendering in `precislide-studio`
**Files**: `studio/src/main.rs`, `packaging/xdg/precislide-studio.desktop`

1. In `studio/src/main.rs` (`main()`): attempt default `PrecislideStudio::new()`. If FemtoVG/OpenGL/EGL initialization fails (`Err`), log cleanly to `stderr`, select Slint's bundled `software` renderer via `slint::BackendSelector::new().renderer_name("software".into()).select()`, and retry `PrecislideStudio::new()`.
2. Verify Wayland `app_id` / X11 `WM_CLASS` emitted by Slint `1.19` matches `StartupWMClass=precislide-studio` in `packaging/xdg/precislide-studio.desktop`.

### P1-4: Support GNOME 49 / 50+ Display Brightness (`org.gnome.Mutter.DisplayConfig`)
**Files**: `src/backends/bright/bright_gnome.c`

1. Keep `org.gnome.SettingsDaemon.Power.Screen` for GNOME 42–48 (Ubuntu `22.04` / `24.04`).
2. Add support for **`org.gnome.Mutter.DisplayConfig`** (`/org/gnome/Mutter/DisplayConfig`): read property `Backlight` (`(uaa{sv})`), extract `serial`, active `connector`, `min`, `max`, `value`, apply via `SetBacklight(uint32 serial, string connector, int32 value)`, and test on GNOME 49/50 whether `SetBacklight` triggers GNOME's native OSD (to set `handles_native_osd` accurately).

### P1-5: Fix `WORKER_JOB_INIT_DDC` Singleton Clobber / UAF on Reload
**Files**: `src/daemon/main.c`, `src/backends/bright/bright_ddc.c`

1. In `src/daemon/main.c:121-129` (`async_worker_cb`), `ps_bright_select_ext()` returns `&ps_bright_ddc` (a global static struct) and overwrites `ps_bright_ddc.ctx` **before** `if (old) old->destroy(old);` runs. On `SIGHUP` / Studio `Reload`, `old == next == &ps_bright_ddc`, so `old->destroy(old)` immediately frees and NULLs the newly initialized `ctx`.
2. **Fix**: Under `ext_mu`, destroy and clear `st->bright_ext` *before* calling `ps_bright_select_ext(st->cfg)` (or heap-allocate per-instance `PsBrightBackend`).

### P2-1: Cross-WM, GNOME 3F Overlap & Non-`systemd` / Non-`graphical-session` Autostart Hardening
**Files**: `src/backends/ctx/ctx.c`, `packaging/systemd/precislided.service`, `studio/src/config_mgr.rs`, `presets/`, `docs/`

1. **`ctx.c` X11 watcher (`run_x11_watcher`)**: register `XSetIOErrorHandler` + `XSetErrorHandler` so X server disconnect/BadWindow never calls `exit(1)` inside `precislided`; parse `WM_CLASS` (`instance\0class\0`) preferring class; read `format=32` `_NET_WM_PID` as `unsigned long`.
2. **GNOME Wayland 3F Swipe Overlap & Focus Extensions**: warn GNOME users (or provide a `GNOME / Stock Wayland` preset) when 3F swipes overlap `mutter` native Overview/Workspace swipes, and clearly surface `Focused Window D-Bus` extension requirement in `COMPATIBILITY.md`, Studio's Per-App tab (when `focus_app == ""` on GNOME Wayland), and `--doctor`. Consider `ext_foreign_toplevel_list` / `zwlr_foreign_toplevel_manager_v1` for wlroots/COSMIC compositors.
3. **Desktop Flavors & Alternative Inits**:
   - Evaluate `WantedBy=default.target` + `After=graphical-session-pre.target pipewire.service pipewire-pulse.service pulseaudio.service` (or ship an XDG autostart fallback for XFCE/LXQt/i3/minimal Sway where `graphical-session.target` never starts).
   - Wire `packaging/openrc/precislided.initd` and `packaging/runit/precislided/run` properly into install/uninstall/Studio guidance when `systemd --user` is absent.
4. **Expose `key_hold` & `rel_scroll` (or guard cleanly) in Studio**: ensure `save_config_atomic` handles `key_hold` without polluting `target`, and add UI controls or an explicit "Advanced TOML Rule (read-only/preserved)" badge when viewing TOML-only `key_hold`/`rel_scroll`/`corner` rules in Studio.

---

## 5. Verification Matrix Before Next Release

1. **Multi-Ubuntu Container Matrix in CI (`.github/workflows/ci.yml`)**:
   - Build `.deb` + `precislide-studio` in `ubuntu:22.04` (`glibc 2.35` baseline).
   - Run `lintian dist/*.deb` (zero `E:` errors).
   - Verify `.deb` root tar entry `./` is `drwxr-xr-x` (`0755`):
     ```bash
     dpkg-deb --fsys-tarfile dist/*.deb | tar -tvf - | head -n 5
     ```
   - Verify max GLIBC symbol version in `precislided`, `precislide-ctl`, and `precislide-studio` is `<= GLIBC_2.35`.
   - Test `apt-get install -y ./dist/*.deb` and `apt-get purge -y precislide && apt-get autoremove -y --purge` in `ubuntu:22.04`, `ubuntu:24.04`, and `ubuntu:26.04` containers (`ldd` zero missing libs, `--version`/`--validate`/`--probe` exit `0`, `/usr/lib/udev/rules.d/60-precislide.rules` installed).
   - Verify Fedora `.rpm` contains `precislide-studio` and `.desktop`.
2. **Unit, Sanitizer & Reload Gates**:
   - `make test`, `make e2e`, `cargo test --manifest-path studio/Cargo.toml`, ASan+UBSan, `shellcheck`, `desktop-file-validate`, `appstreamcli validate`, `SIGHUP` reload under `LSan` (`WORKER_JOB_INIT_DDC`), and a key-recorder -> `ps_actions_parse_key` roundtrip test covering `COMMA`, `DOT`, `SLASH`, `SEMICOLON`, `GRAVE`, `LEFTBRACE`, `RIGHTBRACE`, `BACKSLASH`.
3. **Live Desktop Smoke Check**:
   - Install with `sudo apt install ./precislide_<ver>_amd64.deb` -> `precislide doctor` reports `[input] touchpads=1 (ok)` and `[uinput] write=ok` without manually joining `input` group.
   - Verify `precislide-studio` launches in both FemtoVG and software fallback modes, records `CTRL+.`, keeps a brand-new config safely, triggers 1F right-edge brightness even near corners, starts/stops via Studio cleanly, and cleanly uninstalls with zero leftovers.
