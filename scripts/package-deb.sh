#!/usr/bin/env bash
set -euo pipefail

# Build a Debian/Ubuntu (.deb) binary package from a built source tree into dist/.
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
trap 'rm -rf "${STAGE}"' EXIT

mkdir -p "${OUT_DIR}" "${STAGE}/DEBIAN"
make -C "${ROOT}" all
make -C "${ROOT}" PREFIX=/usr SYSTEMD_USER_DIR=/usr/lib/systemd/user UDEV_RULES_DIR=/usr/lib/udev/rules.d DESTDIR="${STAGE}" install install-udev

if [[ -x "${ROOT}/studio/target/release/precislide-studio" ]]; then
    install -d "${STAGE}/usr/bin" "${STAGE}/usr/share/applications"
    install -m 0755 "${ROOT}/studio/target/release/precislide-studio" "${STAGE}/usr/bin/precislide-studio"
    install -m 0644 "${ROOT}/packaging/xdg/precislide-studio.desktop" "${STAGE}/usr/share/applications/precislide-studio.desktop"
fi

cat > "${STAGE}/DEBIAN/control" <<EOF
Package: precislide
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${DEB_ARCH}
Maintainer: sky-ruler <skyruler3281@gmail.com>
Depends: libc6 (>= 2.34), libdbus-1-3, libpipewire-0.3-0 | libpipewire-0.3-0t64, libpulse0, libasound2 | libasound2t64, libudev1, libevdev2, libddcutil4 | libddcutil5 | libddcutil3
Recommends: systemd
Homepage: https://github.com/sky-ruler/precislide
Description: Universal Linux precision touchpad gesture daemon & studio
 Configure 1-to-5 finger swipes, taps, holds, pinches, rotations, and pad
 edge controls to drive volume, brightness, shortcuts, and media on any desktop.
EOF

cat > "${STAGE}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ] && command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules >/dev/null 2>&1 || true
    udevadm trigger >/dev/null 2>&1 || true
fi
exit 0
EOF
chmod 0755 "${STAGE}/DEBIAN/postinst"

PKG_OUT="${OUT_DIR}/precislide_${VERSION}_${DEB_ARCH}.deb"
dpkg-deb --build --root-owner-group "${STAGE}" "${PKG_OUT}"
echo "Built Debian package: ${PKG_OUT}"
