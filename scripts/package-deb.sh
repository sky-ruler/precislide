#!/usr/bin/env bash
set -euo pipefail

# Build a Debian/Ubuntu (.deb) binary package cleanly into dist/.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${1:-$(grep -E '^#define PRECISLIDE_VERSION' "${ROOT}/include/precislide/types.h" | cut -d'"' -f2)}"
ARCH_RAW="$(uname -m)"
case "${ARCH_RAW}" in
    x86_64) DEB_ARCH="amd64" ;;
    aarch64) DEB_ARCH="arm64" ;;
    *) DEB_ARCH="${ARCH_RAW}" ;;
esac

OUT_DIR="${ROOT}/dist"
STAGE="$(mktemp -d /tmp/ps-deb-XXXXXX)"
chmod 0755 "${STAGE}"
trap 'rm -rf "${STAGE}"' EXIT

mkdir -p "${OUT_DIR}" "${STAGE}/DEBIAN"
make -C "${ROOT}" all
make -C "${ROOT}" PREFIX=/usr SYSTEMD_USER_DIR=/usr/lib/systemd/user AUTOSTART_DIR=/etc/xdg/autostart UDEV_RULES_DIR=/usr/lib/udev/rules.d DESTDIR="${STAGE}" install install-udev

HAVE_STUDIO=0
if [[ -x "${ROOT}/studio/target/release/precislide-studio" ]]; then
    install -d "${STAGE}/usr/bin" "${STAGE}/usr/share/applications"
    install -m 0755 "${ROOT}/studio/target/release/precislide-studio" "${STAGE}/usr/bin/precislide-studio"
    install -m 0644 "${ROOT}/packaging/xdg/precislide-studio.desktop" "${STAGE}/usr/share/applications/precislide-studio.desktop"
    HAVE_STUDIO=1
fi

# Debian policy / lintian compliance: doc copyright, Debian changelog, manpage symlinks, stripped ELFs
install -d "${STAGE}/usr/share/doc/precislide"
install -m 0644 "${ROOT}/LICENSE" "${STAGE}/usr/share/doc/precislide/copyright"
DEB_DATE="$(LC_ALL=C date -R)"
cat > "${STAGE}/usr/share/doc/precislide/changelog" <<EOF
precislide (${VERSION}) unstable; urgency=medium

  * Release ${VERSION}. See /usr/share/doc/precislide/CHANGELOG.md.gz for details.

 -- sky-ruler <skyruler3281@gmail.com>  ${DEB_DATE}
EOF
gzip -n -9 -f "${STAGE}/usr/share/doc/precislide/changelog"
install -m 0644 "${ROOT}/CHANGELOG.md" "${STAGE}/usr/share/doc/precislide/CHANGELOG.md"
gzip -n -9 -f "${STAGE}/usr/share/doc/precislide/CHANGELOG.md"
chmod 0644 "${STAGE}/usr/share/doc/precislide/changelog.gz" "${STAGE}/usr/share/doc/precislide/CHANGELOG.md.gz"
find "${STAGE}/usr/share/man" -type f -name '*.[158]' -exec gzip -n -9 -f {} + 2>/dev/null || true
if [[ -f "${STAGE}/usr/share/man/man1/precislide.1.gz" ]]; then
    for link_bin in precislide-ctl precislide-setup precislide-studio; do
        ln -sf precislide.1.gz "${STAGE}/usr/share/man/man1/${link_bin}.1.gz"
    done
fi
if command -v strip >/dev/null 2>&1; then
    for bin in "${STAGE}/usr/bin/precislided" "${STAGE}/usr/bin/precislide-ctl" "${STAGE}/usr/bin/precislide-studio"; do
        [[ -f "$bin" ]] && strip --strip-unneeded "$bin" 2>/dev/null || true
    done
fi

DEPENDS="libc6 (>= 2.35), libdbus-1-3, libpipewire-0.3-0 | libpipewire-0.3-0t64, libpulse0, libasound2 | libasound2t64, libudev1, libevdev2"
if [[ "${HAVE_STUDIO}" == "1" ]]; then
    DEPENDS="${DEPENDS}, libfontconfig1, libgcc-s1, libxkbcommon0"
fi
INSTALLED_SIZE="$(du -sk "${STAGE}" | awk '{print $1}')"

cat > "${STAGE}/DEBIAN/control" <<EOF
Package: precislide
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${DEB_ARCH}
Installed-Size: ${INSTALLED_SIZE}
Maintainer: sky-ruler <skyruler3281@gmail.com>
Depends: ${DEPENDS}
Recommends: systemd, libwayland-client0, libwayland-egl1, libegl1, libgl1, libx11-6, libx11-xcb1, libxi6, libxrender1, libxcursor1, libxkbcommon-x11-0
Suggests: libddcutil5 | libddcutil4 | libddcutil3
Homepage: https://github.com/sky-ruler/precislide
Description: Universal Linux precision touchpad gesture daemon and studio
 Configure 1-to-5 finger swipes, taps, holds, pinches, rotations, and pad
 edge controls to drive volume, brightness, shortcuts, and media on Linux.
EOF

cat > "${STAGE}/DEBIAN/conffiles" <<'EOF'
/etc/xdg/autostart/precislide-daemon.desktop
EOF

cat > "${STAGE}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    rm -f /usr/lib/udev/rules.d/90-precislide.rules /lib/udev/rules.d/90-precislide.rules 2>/dev/null || true
    if command -v udevadm >/dev/null 2>&1; then
        udevadm control --reload-rules >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=input --action=change >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=misc --action=change >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=i2c-dev --action=change >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=backlight --action=add >/dev/null 2>&1 || true
        udevadm trigger --subsystem-match=leds --action=add >/dev/null 2>&1 || true
    fi
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
        gtk-update-icon-cache -f -t /usr/share/icons/hicolor >/dev/null 2>&1 || true
    fi
    echo "precislide installed. Run as your normal user (not root):"
    echo "  systemctl --user daemon-reload && systemctl --user enable --now precislided.service"
    echo "  precislide doctor"
fi
exit 0
EOF

cat > "${STAGE}/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    if command -v udevadm >/dev/null 2>&1; then
        udevadm control --reload-rules >/dev/null 2>&1 || true
    fi
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
        gtk-update-icon-cache -f -t /usr/share/icons/hicolor >/dev/null 2>&1 || true
    fi
fi
exit 0
EOF

find "${STAGE}" -type d -exec chmod 0755 {} +
chmod 0755 "${STAGE}/DEBIAN/postinst" "${STAGE}/DEBIAN/postrm"

PKG_OUT="${OUT_DIR}/precislide_${VERSION}_${DEB_ARCH}.deb"
dpkg-deb --build --root-owner-group "${STAGE}" "${PKG_OUT}"
echo "Built Debian package: ${PKG_OUT}"
