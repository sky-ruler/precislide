#!/usr/bin/env bash
set -euo pipefail

# Universal 1-line installer for precislide + precislide-studio.
# Works cleanly both from a local clone and when piped via:
#   curl -fsSL https://raw.githubusercontent.com/sky-ruler/precislide/main/scripts/install.sh | bash

REPO_URL="${PRECISLIDE_REPO_URL:-https://github.com/sky-ruler/precislide.git}"
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
SRC_DIR="${PRECISLIDE_SRC_DIR:-$DATA_HOME/precislide-src}"
PREFIX="${PRECISLIDE_PREFIX:-$HOME/.local}"
BINDIR="${PREFIX}/bin"

log() { printf '\033[1;36m[precislide]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[precislide]\033[0m %s\n' "$*" >&2; }

detect_source_root() {
    local self_dir
    self_dir="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
    if [[ -n "$self_dir" && -f "$self_dir/../Makefile" && -d "$self_dir/../src" ]]; then
        (cd "$self_dir/.." && pwd)
        return 0
    fi
    return 1
}

install_deps_hint() {
    warn "Missing build tools (gcc/make). Install prerequisites for your distro:"
    if command -v pacman >/dev/null 2>&1; then
        warn "  sudo pacman -S --needed git base-devel pkgconf dbus pipewire libpulse alsa-lib systemd-libs libevdev ddcutil"
    elif command -v apt-get >/dev/null 2>&1; then
        warn "  sudo apt-get update && sudo apt-get install -y git build-essential pkg-config libdbus-1-dev libpipewire-0.3-dev libpulse-dev libasound2-dev libudev-dev libevdev-dev libddcutil-dev"
    elif command -v dnf >/dev/null 2>&1; then
        warn "  sudo dnf install -y git gcc make pkgconf-pkg-config dbus-devel pipewire-devel pulseaudio-libs-devel alsa-lib-devel systemd-devel libevdev-devel libddcutil-devel"
    elif command -v apk >/dev/null 2>&1; then
        warn "  sudo apk add git gcc musl-dev make pkgconf linux-headers dbus-dev pipewire-dev pulseaudio-dev alsa-lib-dev eudev-dev libevdev-dev"
    fi
}

if ! command -v make >/dev/null 2>&1 || (! command -v gcc >/dev/null 2>&1 && ! command -v clang >/dev/null 2>&1); then
    install_deps_hint
    exit 1
fi

ROOT=""
if ROOT="$(detect_source_root)"; then
    log "Using local source tree: ${ROOT}"
else
    if ! command -v git >/dev/null 2>&1; then
        warn "git is required to clone ${REPO_URL}"
        exit 1
    fi
    mkdir -p "$(dirname "${SRC_DIR}")"
    if [[ -d "${SRC_DIR}/.git" ]]; then
        log "Updating existing source tree at ${SRC_DIR}..."
        git -C "${SRC_DIR}" fetch --tags --quiet
        git -C "${SRC_DIR}" checkout -q main
        git -C "${SRC_DIR}" pull --ff-only --quiet || true
    else
        log "Cloning precislide into ${SRC_DIR}..."
        git clone --depth 1 "${REPO_URL}" "${SRC_DIR}"
    fi
    ROOT="${SRC_DIR}"
fi

log "Building precislide C11 daemon & CLI..."
make -C "${ROOT}" all

# Obtain precislide-studio GUI binary: prefer already-built -> prebuilt GitHub Release (fast, 0 Rust required) -> cargo source build
STUDIO_BIN="${ROOT}/studio/target/release/precislide-studio"
ARCH="$(uname -m)"
if [[ ! -x "${STUDIO_BIN}" ]]; then
    if [[ "${ARCH}" == "x86_64" ]] && command -v curl >/dev/null 2>&1 && [[ -z "${PRECISLIDE_SKIP_PREBUILT:-}" ]]; then
        REL_BASE="https://github.com/sky-ruler/precislide/releases/latest/download"
        REL_URL="${REL_BASE}/precislide-studio-linux-x86_64"
        SUM_TMP="$(mktemp /tmp/precislide-sums-XXXXXX)"
        mkdir -p "${ROOT}/studio/target/release"
        log "Downloading prebuilt precislide-studio app (no Rust compiler needed)..."
        if curl -fsSL --connect-timeout 8 --max-time 60 "${REL_URL}" -o "${STUDIO_BIN}.tmp" 2>/dev/null; then
            local_ok=1
            if curl -fsSL --connect-timeout 5 --max-time 20 "${REL_BASE}/SHA256SUMS" -o "${SUM_TMP}" 2>/dev/null; then
                if ! (cd "$(dirname "${STUDIO_BIN}.tmp")" && grep -F "precislide-studio-linux-x86_64" "${SUM_TMP}" | sed "s#precislide-studio-linux-x86_64#$(basename "${STUDIO_BIN}.tmp")#" | sha256sum -c --status); then
                    warn "SHA256 verification failed for downloaded precislide-studio binary; falling back to local build."
                    rm -f "${STUDIO_BIN}.tmp"
                    local_ok=0
                fi
            fi
            if [[ "${local_ok}" == "1" ]]; then
                chmod 0755 "${STUDIO_BIN}.tmp"
                mv "${STUDIO_BIN}.tmp" "${STUDIO_BIN}"
                log "Downloaded precislide-studio cleanly."
            fi
        else
            rm -f "${STUDIO_BIN}.tmp"
        fi
        rm -f "${SUM_TMP}"
    fi
fi

if [[ ! -x "${STUDIO_BIN}" ]]; then
    CARGO_BIN="$(command -v cargo 2>/dev/null || echo "${HOME}/.cargo/bin/cargo")"
    if [[ -x "${CARGO_BIN}" && -f "${ROOT}/studio/Cargo.toml" ]]; then
        log "Building precislide-studio from source (Cargo)..."
        "${CARGO_BIN}" build --release --manifest-path "${ROOT}/studio/Cargo.toml" || warn "precislide-studio source build skipped cleanly (optional)"
    else
        warn "Prebuilt precislide-studio unavailable offline and cargo not found; installing core CLI/daemon cleanly."
    fi
fi

log "Running safe baseline snapshot + install via precislide-setup..."
"${ROOT}/scripts/precislide-setup.sh" install --prefix "${PREFIX}" --repo "${ROOT}"

# Check touchpad evdev permissions for everyday users without udev rule installed
NEED_UDEV=0
for ev in /dev/input/event*; do
    [[ -e "$ev" ]] || continue
    if [[ ! -r "$ev" ]] && [[ -f "${ROOT}/packaging/udev/60-precislide.rules" ]]; then
        NEED_UDEV=1
    fi
done

if [[ ! -f "/etc/udev/rules.d/60-precislide.rules" ]] &&
   [[ ! -f "/usr/lib/udev/rules.d/60-precislide.rules" ]] &&
   [[ ! -f "/lib/udev/rules.d/60-precislide.rules" ]]; then
    if [[ -f "/etc/udev/rules.d/90-precislide.rules" ]]; then
        warn "Legacy udev rule /etc/udev/rules.d/90-precislide.rules runs AFTER systemd's 73-seat-late.rules."
        warn "Upgrade to priority 60 so seat ACLs apply cleanly without joining 'input':"
        warn "  sudo rm -f /etc/udev/rules.d/90-precislide.rules && sudo install -Dm644 ${ROOT}/packaging/udev/60-precislide.rules /etc/udev/rules.d/60-precislide.rules && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input --action=change && sudo udevadm trigger --subsystem-match=misc --action=change"
    elif [[ "${NEED_UDEV}" == "1" ]] || [[ ! -w "/dev/uinput" ]]; then
        warn "Touchpad/uinput udev permissions rule is not installed yet (/etc/udev/rules.d/60-precislide.rules)."
        warn "Run once to enable rootless touchpad & shortcut synthesis across reboots:"
        warn "  sudo install -Dm644 ${ROOT}/packaging/udev/60-precislide.rules /etc/udev/rules.d/60-precislide.rules && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input --action=change && sudo udevadm trigger --subsystem-match=misc --action=change"
    fi
fi

log "Done! Launch GUI with 'precislide' (or find 'precislide Studio' in your app menu)."
log "Inspect health anytime with '${BINDIR}/precislide doctor' or revert cleanly with '${BINDIR}/precislide revert'."
