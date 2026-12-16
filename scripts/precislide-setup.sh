#!/usr/bin/env bash
set -euo pipefail

# Universal safe try-and-revert installer for precislide.
# Takes a lossless baseline snapshot before modifying any user file or service,
# and restores the exact original state on `revert`.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
if [[ ! -f "${DEFAULT_REPO_DIR}/Makefile" && -f "${XDG_DATA_HOME:-$HOME/.local/share}/precislide-src/Makefile" ]]; then
    DEFAULT_REPO_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/precislide-src"
fi

PREFIX="${PRECISLIDE_PREFIX:-$HOME/.local}"
BINDIR="${PREFIX}/bin"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/precislide"
CFG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
BASELINE_DIR="${STATE_DIR}/baseline"
FLAG_FILE="${STATE_DIR}/installed.flag"
SYSTEMD_USER_DIR="${CFG_HOME}/systemd/user"
DESKTOP_FILE="${DATA_HOME}/applications/precislide-revert.desktop"

notify_user() {
    local msg="$1"
    printf '%s\n' "$msg"
    if command -v notify-send >/dev/null 2>&1; then
        notify-send -a "precislide" "precislide" "$msg" >/dev/null 2>&1 || true
    fi
}

backup_file() {
    local src="$1"
    local rel="$2"
    local dst="${BASELINE_DIR}/files/${rel}"
    if [[ -e "$src" || -L "$src" ]]; then
        mkdir -p "$(dirname "$dst")"
        cp -a "$src" "$dst"
        printf '%s\n' "$rel" >> "${BASELINE_DIR}/backed_up.list"
    else
        printf '%s\n' "$src" >> "${BASELINE_DIR}/created_absence.list"
    fi
}

systemd_user_available() {
    command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1
}

cmd_install() {
    local repo_dir="$DEFAULT_REPO_DIR"
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --prefix)
                PREFIX="$2"
                BINDIR="${PREFIX}/bin"
                shift 2
                ;;
            --repo)
                repo_dir="$2"
                shift 2
                ;;
            *)
                echo "Unknown option: $1" >&2
                exit 1
                ;;
        esac
    done

    if [[ ! -f "${repo_dir}/Makefile" && ! -x "${BINDIR}/precislided" ]]; then
        echo "Cannot locate precislide source tree at ${repo_dir}. Pass --repo <path>." >&2
        exit 1
    fi

    # Build inside repo if Makefile present and build missing
    if [[ -f "${repo_dir}/Makefile" ]]; then
        make -C "${repo_dir}" all
    fi

    # Snapshot baseline ONLY if no active installed baseline exists yet
    if [[ ! -f "${FLAG_FILE}" ]]; then
        rm -rf "${BASELINE_DIR}"
        mkdir -p "${BASELINE_DIR}/files"
        : > "${BASELINE_DIR}/backed_up.list"
        : > "${BASELINE_DIR}/created_absence.list"

        backup_file "${CFG_HOME}/precislide/config.toml" "config/precislide/config.toml"
        backup_file "${CFG_HOME}/inputactions/config.yaml" "config/inputactions/config.yaml"
        backup_file "${CFG_HOME}/libinput-gestures.conf" "config/libinput-gestures.conf"
        backup_file "${CFG_HOME}/fusuma/config.yml" "config/fusuma/config.yml"
        backup_file "${SYSTEMD_USER_DIR}/precislided.service" "systemd/precislided.service"
        backup_file "${SYSTEMD_USER_DIR}/gesture-sliderd.service" "systemd/gesture-sliderd.service"
        backup_file "${BINDIR}/precislide" "bin/precislide"
        backup_file "${BINDIR}/precislided" "bin/precislided"
        backup_file "${BINDIR}/precislide-ctl" "bin/precislide-ctl"
        backup_file "${BINDIR}/precislide-studio" "bin/precislide-studio"
        backup_file "${BINDIR}/precislide-setup" "bin/precislide-setup"
        backup_file "${PREFIX}/share/precislide/config.toml.example" "share/precislide/config.toml.example"
        backup_file "${DESKTOP_FILE}" "applications/precislide-revert.desktop"
        backup_file "${DATA_HOME}/applications/precislide-studio.desktop" "applications/precislide-studio.desktop"

        local legacy_active="0"
        local legacy_enabled="0"
        local ps_active="0"
        local ps_enabled="0"
        if systemd_user_available; then
            if systemctl --user is-active --quiet gesture-sliderd.service 2>/dev/null; then
                legacy_active="1"
            fi
            if systemctl --user is-enabled --quiet gesture-sliderd.service 2>/dev/null; then
                legacy_enabled="1"
            fi
            if systemctl --user is-active --quiet precislided.service 2>/dev/null; then
                ps_active="1"
            fi
            if systemctl --user is-enabled --quiet precislided.service 2>/dev/null; then
                ps_enabled="1"
            fi
        fi

        cat > "${BASELINE_DIR}/meta.env" <<EOF
SNAPSHOT_TIME="$(date -Iseconds)"
PREFIX="${PREFIX}"
BINDIR="${BINDIR}"
LEGACY_ACTIVE="${legacy_active}"
LEGACY_ENABLED="${legacy_enabled}"
PRECISLIDE_WAS_ACTIVE="${ps_active}"
PRECISLIDE_WAS_ENABLED="${ps_enabled}"
EOF
    fi

    # Install binaries + setup helper
    if [[ -f "${repo_dir}/Makefile" ]]; then
        make -C "${repo_dir}" PREFIX="${PREFIX}" SYSTEMD_USER_DIR="${SYSTEMD_USER_DIR}" install
        if [[ -x "${repo_dir}/studio/target/release/precislide-studio" ]]; then
            install -d "${BINDIR}" "${DATA_HOME}/applications"
            install -m 0755 "${repo_dir}/studio/target/release/precislide-studio" "${BINDIR}/precislide-studio"
            install -m 0644 "${repo_dir}/packaging/xdg/precislide-studio.desktop" "${DATA_HOME}/applications/precislide-studio.desktop"
        fi
    fi
    install -d "${BINDIR}" "${CFG_HOME}/precislide" "${DATA_HOME}/applications"
    install -m 0755 "${BASH_SOURCE[0]}" "${BINDIR}/precislide-setup"

    # Configure precislide safely according to environment
    local ia_cfg="${CFG_HOME}/inputactions/config.yaml"
    if [[ -f "${ia_cfg}" ]]; then
        if [[ ! -f "${CFG_HOME}/precislide/config.toml" ]]; then
            cat > "${CFG_HOME}/precislide/config.toml" <<'EOF'
# Generated by precislide-setup (hybrid coexistence with InputActions)
[general]
mode = "hybrid"
rearm_after_zero = true

[smoothness]
filter = "none"
min_cutoff_hz = 12.0
beta = 0.15
audio_scale = "linear"
bright_scale = "linear"
bright_dbus_max_hz = 0
min_brightness_pct = 0
EOF
        fi
        # Point InputActions gesture-ctl commands safely to precislide-ctl (use '#' delimiter since regex contains '|')
        sed -i -E "s#([^[:alnum:]_/-]|^)(/.*/)?gesture-ctl([[:space:]]|\$)#\1${BINDIR}/precislide-ctl\3#g" "${ia_cfg}"
    elif [[ ! -f "${CFG_HOME}/precislide/config.toml" && -f "${repo_dir}/presets/config.toml.example" ]]; then
        cp "${repo_dir}/presets/config.toml.example" "${CFG_HOME}/precislide/config.toml"
    fi

    # Write 1-click desktop revert shortcut
    cat > "${DESKTOP_FILE}" <<EOF
[Desktop Entry]
Type=Application
Name=Revert precislide Setup
Comment=One-click revert to your original pre-precislide touchpad configuration
Exec=${BINDIR}/precislide-setup revert
Icon=edit-undo
Terminal=false
Categories=System;Utility;Settings;
EOF
    chmod 0644 "${DESKTOP_FILE}"

    # Switch services cleanly
    if systemd_user_available; then
        systemctl --user daemon-reload
        if systemctl --user is-active --quiet gesture-sliderd.service 2>/dev/null ||
           systemctl --user is-enabled --quiet gesture-sliderd.service 2>/dev/null; then
            systemctl --user disable --now gesture-sliderd.service >/dev/null 2>&1 || true
        fi
        systemctl --user enable --now precislided.service
    fi

    if command -v inputactions >/dev/null 2>&1; then
        inputactions config reload >/dev/null 2>&1 || true
    fi

    touch "${FLAG_FILE}"
    notify_user "precislide installed cleanly! Run 'precislide-setup revert' (or click 'Revert precislide Setup') anytime to restore your exact previous setup."
}

restore_or_remove() {
    local rel="$1"
    local dst="$2"
    local bak="${BASELINE_DIR}/files/${rel}"
    if [[ -e "$bak" || -L "$bak" ]]; then
        mkdir -p "$(dirname "$dst")"
        cp -a "$bak" "$dst"
    fi
}

cmd_revert() {
    if [[ ! -d "${BASELINE_DIR}" || ! -f "${BASELINE_DIR}/meta.env" ]]; then
        echo "No baseline snapshot found at ${BASELINE_DIR}; nothing to revert." >&2
        exit 1
    fi

    # shellcheck disable=SC1090,SC1091
    source "${BASELINE_DIR}/meta.env"

    if systemd_user_available; then
        if [[ "${PRECISLIDE_WAS_ACTIVE:-0}" == "0" ]]; then
            systemctl --user stop precislided.service >/dev/null 2>&1 || true
        fi
        if [[ "${PRECISLIDE_WAS_ENABLED:-0}" == "0" ]]; then
            systemctl --user disable precislided.service >/dev/null 2>&1 || true
        fi
    fi

    # Remove files that did not exist prior to install
    if [[ -f "${BASELINE_DIR}/created_absence.list" ]]; then
        while IFS= read -r target_path; do
            [[ -z "$target_path" ]] && continue
            rm -f "$target_path"
        done < "${BASELINE_DIR}/created_absence.list"
    fi

    # Clean empty dirs created during install
    rmdir "${CFG_HOME}/precislide" 2>/dev/null || true
    rmdir "${PREFIX}/share/precislide" 2>/dev/null || true

    # Restore exact pre-install backed up files
    restore_or_remove "config/precislide/config.toml" "${CFG_HOME}/precislide/config.toml"
    restore_or_remove "config/inputactions/config.yaml" "${CFG_HOME}/inputactions/config.yaml"
    restore_or_remove "config/libinput-gestures.conf" "${CFG_HOME}/libinput-gestures.conf"
    restore_or_remove "config/fusuma/config.yml" "${CFG_HOME}/fusuma/config.yml"
    restore_or_remove "systemd/precislided.service" "${SYSTEMD_USER_DIR}/precislided.service"
    restore_or_remove "systemd/gesture-sliderd.service" "${SYSTEMD_USER_DIR}/gesture-sliderd.service"
    restore_or_remove "bin/precislide" "${BINDIR}/precislide"
    restore_or_remove "bin/precislided" "${BINDIR}/precislided"
    restore_or_remove "bin/precislide-ctl" "${BINDIR}/precislide-ctl"
    restore_or_remove "bin/precislide-studio" "${BINDIR}/precislide-studio"
    restore_or_remove "bin/precislide-setup" "${BINDIR}/precislide-setup"
    restore_or_remove "share/precislide/config.toml.example" "${PREFIX}/share/precislide/config.toml.example"
    restore_or_remove "applications/precislide-revert.desktop" "${DESKTOP_FILE}"
    restore_or_remove "applications/precislide-studio.desktop" "${DATA_HOME}/applications/precislide-studio.desktop"

    if systemd_user_available; then
        systemctl --user daemon-reload
        if [[ "${LEGACY_ENABLED:-0}" == "1" ]]; then
            systemctl --user enable gesture-sliderd.service >/dev/null 2>&1 || true
        fi
        if [[ "${LEGACY_ACTIVE:-0}" == "1" ]]; then
            systemctl --user start gesture-sliderd.service >/dev/null 2>&1 || true
        fi
        if [[ "${PRECISLIDE_WAS_ACTIVE:-0}" == "1" ]]; then
            systemctl --user restart precislided.service >/dev/null 2>&1 || true
        fi
    fi

    if command -v inputactions >/dev/null 2>&1; then
        inputactions config reload >/dev/null 2>&1 || true
    fi

    local archive="${STATE_DIR}/reverted-$(date +%Y%m%d-%H%M%S)"
    rm -f "${FLAG_FILE}"
    mv "${BASELINE_DIR}" "${archive}"
    notify_user "Reverted cleanly to original snapshot (archived at ${archive})."
}

cmd_status() {
    if [[ -f "${FLAG_FILE}" && -f "${BASELINE_DIR}/meta.env" ]]; then
        echo "State      : precislide active (baseline snapshot saved)"
        cat "${BASELINE_DIR}/meta.env"
        echo "Revert cmd : precislide-setup revert"
    else
        echo "State      : no active precislide-setup snapshot"
    fi
    if systemd_user_available; then
        local ps_st="inactive"
        local leg_st="inactive"
        systemctl --user is-active --quiet precislided.service && ps_st="active" || true
        systemctl --user is-active --quiet gesture-sliderd.service && leg_st="active" || true
        echo "precislided: ${ps_st}"
        echo "legacy     : ${leg_st}"
    fi
}

case "${1:-}" in
    install)
        shift
        cmd_install "$@"
        ;;
    revert)
        cmd_revert
        ;;
    status)
        cmd_status
        ;;
    *)
        cat <<EOF
Usage: $(basename "$0") <install|revert|status> [options]

Commands:
  install [--prefix DIR] [--repo DIR]   Snapshot original config/services, build, and activate precislide
  revert                                Restore exact original config, binaries, and services cleanly
  status                                Show active snapshot and systemd service status
EOF
        exit 1
        ;;
esac
