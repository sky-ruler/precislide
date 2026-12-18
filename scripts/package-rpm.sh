#!/usr/bin/env bash
set -euo pipefail

# Build a Fedora/RHEL (.rpm) binary package cleanly using rpmbuild into dist/.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${1:-$(grep -E '^#define PRECISLIDE_VERSION' "${ROOT}/include/precislide/types.h" | cut -d'"' -f2)}"
OUT_DIR="${ROOT}/dist"
RPMTOP="$(mktemp -d /tmp/ps-rpm-XXXXXX)"
trap 'rm -rf "${RPMTOP}"' EXIT

mkdir -p "${OUT_DIR}" "${RPMTOP}"/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
tar --exclude='./build' --exclude='./studio/target' --exclude='./dist' --exclude='./.git' \
    --transform 's,^\.,precislide,' -czf "${RPMTOP}/SOURCES/precislide-${VERSION}.tar.gz" -C "${ROOT}" .

STUDIO_BIN="${ROOT}/studio/target/release/precislide-studio"
HAVE_STUDIO=0
if [[ -x "${STUDIO_BIN}" ]]; then
    cp "${STUDIO_BIN}" "${RPMTOP}/SOURCES/precislide-studio"
    HAVE_STUDIO=1
fi
RPM_DATE="$(LC_ALL=C date '+%a %b %d %Y')"

cat > "${RPMTOP}/SPECS/precislide.spec" <<EOF
Name:           precislide
Version:        ${VERSION}
Release:        1%{?dist}
Summary:        Universal Linux precision touchpad gesture daemon & studio
License:        MIT
URL:            https://github.com/sky-ruler/precislide
Source0:        precislide-%{version}.tar.gz

%description
Sub-millisecond evdev multi-finger touchpad gesture engine and desktop
configuration studio supporting 1-to-5 finger slides, taps, holds, pinches,
rotations, edge zones, and per-app rules across Linux desktops.

%prep
%setup -q -n precislide

%build
make PREFIX=%{_prefix} all

%install
make PREFIX=%{_prefix} MANDIR=%{_mandir} SYSTEMD_USER_DIR=%{_userunitdir} AUTOSTART_DIR=/etc/xdg/autostart UDEV_RULES_DIR=%{_udevrulesdir} DESTDIR=%{buildroot} install install-udev
if [ "${HAVE_STUDIO}" = "1" ] && [ -f "%{_sourcedir}/precislide-studio" ]; then
  install -d %{buildroot}%{_bindir} %{buildroot}%{_datadir}/applications
  install -m 0755 %{_sourcedir}/precislide-studio %{buildroot}%{_bindir}/precislide-studio
  install -m 0644 packaging/xdg/precislide-studio.desktop %{buildroot}%{_datadir}/applications/precislide-studio.desktop
fi

%post
rm -f %{_udevrulesdir}/90-precislide.rules /etc/udev/rules.d/90-precislide.rules 2>/dev/null || :
/usr/bin/udevadm control --reload-rules >/dev/null 2>&1 || :
/usr/bin/udevadm trigger --subsystem-match=input --action=change >/dev/null 2>&1 || :
/usr/bin/udevadm trigger --subsystem-match=misc --action=change >/dev/null 2>&1 || :
/usr/bin/udevadm trigger --subsystem-match=i2c-dev --action=change >/dev/null 2>&1 || :
/usr/bin/udevadm trigger --subsystem-match=backlight --action=add >/dev/null 2>&1 || :
/usr/bin/udevadm trigger --subsystem-match=leds --action=add >/dev/null 2>&1 || :

%files
%license LICENSE
%{_bindir}/precislide
%{_bindir}/precislided
%{_bindir}/precislide-ctl
%{_bindir}/precislide-setup
%if 0%{?HAVE_STUDIO}
%{_bindir}/precislide-studio
%{_datadir}/applications/precislide-studio.desktop
%endif
%{_datadir}/precislide/
%{_datadir}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg
%{_datadir}/metainfo/io.github.sky_ruler.precislide.metainfo.xml
%{_mandir}/man1/precislide.1*
%{_mandir}/man5/precislide.toml.5*
%{_mandir}/man8/precislided.8*
%{_datadir}/bash-completion/completions/precislide
%{_datadir}/zsh/site-functions/_precislide
%{_datadir}/fish/vendor_completions.d/precislide.fish
%{_userunitdir}/precislided.service
%config(noreplace) /etc/xdg/autostart/precislide-daemon.desktop
%{_udevrulesdir}/60-precislide.rules

%changelog
* ${RPM_DATE} sky-ruler <skyruler3281@gmail.com> - ${VERSION}-1
- Package precislide ${VERSION} RPM cleanly
EOF

rpmbuild --define "_topdir ${RPMTOP}" --define "HAVE_STUDIO ${HAVE_STUDIO}" -bb "${RPMTOP}/SPECS/precislide.spec"
find "${RPMTOP}/RPMS" -name '*.rpm' -exec cp {} "${OUT_DIR}/" \;
ls -lh "${OUT_DIR}"/*.rpm
