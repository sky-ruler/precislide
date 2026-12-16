# CI/CD, Testing & Multi-Distro Packaging Blueprint

To maintain `precislide` as a rock-solid open-source Linux system daemon across distributions, architectures, and desktop environments, CI/CD and packaging must enforce strict correctness and zero-regression guarantees on every commit.

---

## 1. Automated Verification Pyramid

1. **Strict Compiler Matrix (Every Push & PR)**:
   - Compilers: **GCC** & **Clang** (`-std=c11 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion`)
   - Feature permutations:
     - **Full Desktop Build** (`dbus-1`, `libpulse`, `alsa`, future `libpipewire-0.3`, `libudev`, `libevdev`, `libddcutil`)
     - **Minimal Zero-Dep Build** (`WITH_DBUS=0 WITH_PULSE=0 WITH_ALSA=0` — guarantees embedded/Alpine/non-systemd portability never rots)
2. **Sanitizer Gate (Every Push & PR)**:
   - **AddressSanitizer + UndefinedBehaviorSanitizer (`-fsanitize=address,undefined -fno-omit-frame-pointer`)** running the full unit test + synthetic trace replay suite (`make test`) to catch any memory leaks, out-of-bounds slot accesses, or UB immediately.
3. **Multi-Distro Container Matrix**:
   - Build & test cleanly inside real distro environments:
     - **Ubuntu LTS** (glibc + Debian toolchain + Meson/Make)
     - **Arch Linux** (latest GCC/Clang/PipeWire/libinput headers + `makepkg` PKGBUILD lint)
     - **Fedora** (RPM build dependencies + SELinux/systemd paths)
     - **Alpine Linux** (`musl` libc compatibility check — catches accidental glibc-isms!)
4. **Deterministic `evdev` Trace Replay & Golden Output Tests**:
   - Binary/CSV `evdev` frame recordings covering:
     - Staggered 4-finger touchdown (`1 -> 2 -> 3 -> 4` over `25 ms`)
     - Slow glide (`~1%` precision accumulation) vs fast single flick (`0–100%`)
     - Bluetooth coalesced burst timestamps (verifying One-Euro + velocity filter stability)
     - 2/3/4/5-finger tap vs swipe vs pinch disambiguation
     - `uinput` key-press / hold / release ordering invariants (`LEFTALT` always released even on cancel/disconnect!)
5. **Static Analysis & Formatting**:
   - `clang-format --dry-run --Werror`
   - `cppcheck --enable=warning,performance,portability`

---

## 2. Automated Release Pipeline (On Tag `v*`)

1. Verify all CI matrix + sanitizer + container jobs pass on the tagged commit.
2. Package & publish release assets to GitHub Releases:
   - Reproducible source tarball (`precislide-vX.Y.Z.tar.gz`) + `SHA256SUMS`
   - Pre-built packages / recipes:
     - Arch AUR `.SRCINFO` + `PKGBUILD` auto-sync
     - Debian/Ubuntu `.deb` (`x86_64`, `aarch64`)
     - Fedora `.rpm` (`x86_64`, `aarch64`)
     - Nix `flake.nix` check & update
     - Alpine `APKBUILD` / Void `xbps-src` template
   - Auto-generated release changelog grouped by subsystem (`input`, `smoothness`, `backends`, `packaging`).
