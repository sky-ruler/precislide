#!/usr/bin/env bash
set -euo pipefail

# Universal safe lifecycle manager for precislide: install, update, revert, uninstall, status.
# Preserves a lossless baseline snapshot before modifying user config or services.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_REPO_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
if [[ ! -f "${DEFAULT_REPO_DIR}/Makefile" ]]; then
    if [[ -f "${XDG_STATE_HOME:-$HOME/.local/state}/precislide/source_repo" ]]; then
        SAVED_REPO="$(cat "${XDG_STATE_HOME:-$HOME/.local/state}/precislide/source_repo" 2>/dev/null || true)"
        [[ -n "${SAVED_REPO}" && -f "${SAVED_REPO}/Makefile" ]] && DEFAULT_REPO_DIR="${SAVED_REPO}"
    fi
    if [[ ! -f "${DEFAULT_REPO_DIR}/Makefile" && -f "${XDG_DATA_HOME:-$HOME/.local/share}/precislide-src/Makefile" ]]; then
        DEFAULT_REPO_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/precislide-src"
    fi
fi

if [[ -z "${PRECISLIDE_PREFIX:-}" ]]; then
    if [[ "${SCRIPT_DIR}" == "/usr/bin" || "${SCRIPT_DIR}" == "/bin" ]]; then
        PREFIX="/usr"
    elif [[ "${SCRIPT_DIR}" == "/usr/local/bin" ]]; then
        PREFIX="/usr/local"
    else
        PREFIX="$HOME/.local"
    fi
else
    PREFIX="${PRECISLIDE_PREFIX}"
fi
BINDIR="${PREFIX}/bin"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/precislide"
CFG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
BASELINE_DIR="${STATE_DIR}/baseline"
FLAG_FILE="${STATE_DIR}/installed.flag"
SYSTEMD_USER_DIR="${CFG_HOME}/systemd/user"
AUTOSTART_DIR="${CFG_HOME}/autostart"
REVERT_DESKTOP="${DATA_HOME}/applications/precislide-revert.desktop"
APP_DESKTOP="${DATA_HOME}/applications/precislide-studio.desktop"
REPO_SLUG="${PRECISLIDE_REPO:-sky-ruler/precislide}"

is_system_package() {
    [[ "${PREFIX}" == "/usr" ]] && return 0
    return 1
}

system_pkg_upgrade_hint() {
    if command -v dpkg >/dev/null 2>&1 && dpkg -S "${BINDIR}/precislided" >/dev/null 2>&1; then
        echo "apt (download latest .deb from GitHub Releases and run: sudo apt install ./precislide_<ver>_amd64.deb)"
    elif command -v rpm >/dev/null 2>&1 && rpm -qf "${BINDIR}/precislided" >/dev/null 2>&1; then
        echo "dnf (download latest .rpm from GitHub Releases and run: sudo dnf install ./precislide-<ver>-1.*.rpm)"
    elif command -v pacman >/dev/null 2>&1 && pacman -Qo "${BINDIR}/precislided" >/dev/null 2>&1; then
        echo "pacman / AUR (upgrade your system precislide package)"
    else
        echo "your system package manager"
    fi
}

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

refresh_desktop_caches() {
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "${DATA_HOME}/applications" >/dev/null 2>&1 || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [[ -d "${PREFIX}/share/icons/hicolor" ]]; then
        gtk-update-icon-cache -f -t "${PREFIX}/share/icons/hicolor" >/dev/null 2>&1 || true
    fi
}

install_desktop_and_studio() {
    local repo_dir="$1"
    if [[ -f "${repo_dir}/packaging/xdg/io.github.sky_ruler.precislide.svg" ]]; then
        install -d "${DATA_HOME}/icons/hicolor/scalable/apps"
        install -m 0644 "${repo_dir}/packaging/xdg/io.github.sky_ruler.precislide.svg" \
            "${DATA_HOME}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg"
    fi
    if [[ -f "${repo_dir}/packaging/xdg/io.github.sky_ruler.precislide.metainfo.xml" ]]; then
        install -d "${DATA_HOME}/metainfo"
        install -m 0644 "${repo_dir}/packaging/xdg/io.github.sky_ruler.precislide.metainfo.xml" \
            "${DATA_HOME}/metainfo/io.github.sky_ruler.precislide.metainfo.xml"
    fi
    if [[ -x "${repo_dir}/studio/target/release/precislide-studio" ]]; then
        install -d "${BINDIR}" "${DATA_HOME}/applications"
        install -m 0755 "${repo_dir}/studio/target/release/precislide-studio" "${BINDIR}/precislide-studio"
        install -m 0644 "${repo_dir}/packaging/xdg/precislide-studio.desktop" "${APP_DESKTOP}"
    fi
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

    if ! is_system_package && [[ ! -f "${repo_dir}/Makefile" && ! -x "${BINDIR}/precislided" ]]; then
        echo "Cannot locate precislide source tree at ${repo_dir}. Pass --repo <path>." >&2
        exit 1
    fi

    if ! is_system_package && [[ -f "${repo_dir}/Makefile" ]]; then
        make -C "${repo_dir}" all
    fi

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
        backup_file "${REVERT_DESKTOP}" "applications/precislide-revert.desktop"
        if ! is_system_package; then
            backup_file "${AUTOSTART_DIR}/precislide-daemon.desktop" "autostart/precislide-daemon.desktop"
            backup_file "${BINDIR}/precislide" "bin/precislide"
            backup_file "${BINDIR}/precislided" "bin/precislided"
            backup_file "${BINDIR}/precislide-ctl" "bin/precislide-ctl"
            backup_file "${BINDIR}/precislide-studio" "bin/precislide-studio"
            backup_file "${BINDIR}/precislide-setup" "bin/precislide-setup"
            backup_file "${PREFIX}/share/precislide/config.toml.example" "share/precislide/config.toml.example"
            backup_file "${APP_DESKTOP}" "applications/precislide-studio.desktop"
            backup_file "${DATA_HOME}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg" \
                "icons/io.github.sky_ruler.precislide.svg"
            backup_file "${DATA_HOME}/metainfo/io.github.sky_ruler.precislide.metainfo.xml" \
                "metainfo/io.github.sky_ruler.precislide.metainfo.xml"
            backup_file "${PREFIX}/share/man/man1/precislide.1" "man/man1/precislide.1"
            backup_file "${PREFIX}/share/man/man5/precislide.toml.5" "man/man5/precislide.toml.5"
            backup_file "${PREFIX}/share/man/man8/precislided.8" "man/man8/precislided.8"
            backup_file "${PREFIX}/share/bash-completion/completions/precislide" "completions/precislide.bash"
            backup_file "${PREFIX}/share/zsh/site-functions/_precislide" "completions/_precislide"
            backup_file "${PREFIX}/share/fish/vendor_completions.d/precislide.fish" "completions/precislide.fish"
        fi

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

    if ! is_system_package && [[ -f "${repo_dir}/Makefile" ]]; then
        make -C "${repo_dir}" PREFIX="${PREFIX}" SYSTEMD_USER_DIR="${SYSTEMD_USER_DIR}" AUTOSTART_DIR="${AUTOSTART_DIR}" install
        install_desktop_and_studio "${repo_dir}"
    fi
    install -d "${CFG_HOME}/precislide" "${DATA_HOME}/applications" "${STATE_DIR}"
    if ! is_system_package; then
        install -d "${BINDIR}"
        install -m 0755 "${BASH_SOURCE[0]}" "${BINDIR}/precislide-setup"
        if [[ -f "${repo_dir}/Makefile" && -d "${repo_dir}/.git" ]]; then
            printf '%s\n' "${repo_dir}" > "${STATE_DIR}/source_repo"
        fi
    fi

    local ia_cfg="${CFG_HOME}/inputactions/config.yaml"
    local example_cfg="${repo_dir}/presets/config.toml.example"
    if [[ ! -f "${example_cfg}" && -f "${PREFIX}/share/precislide/config.toml.example" ]]; then
        example_cfg="${PREFIX}/share/precislide/config.toml.example"
    fi
    if [[ -f "${ia_cfg}" ]]; then
        if [[ ! -f "${CFG_HOME}/precislide/config.toml" ]]; then
            cat > "${CFG_HOME}/precislide/config.toml" <<'EOF'
# Generated by precislide-setup (coexistence with InputActions)
# Change mode = "hybrid" (or "standalone") in precislide-studio to also handle standalone rules here.
mode = "ipc_only"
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
        sed -i -E "s#([^[:alnum:]_/-]|^)(/.*/)?gesture-ctl([[:space:]]|\$)#\1${BINDIR}/precislide-ctl\3#g" "${ia_cfg}"
    elif [[ ! -f "${CFG_HOME}/precislide/config.toml" && -f "${example_cfg}" ]]; then
        cp "${example_cfg}" "${CFG_HOME}/precislide/config.toml"
    fi

    cat > "${REVERT_DESKTOP}" <<EOF
[Desktop Entry]
Type=Application
Name=Revert precislide Setup
Comment=One-click revert to your original pre-precislide touchpad configuration
Exec=${BINDIR}/precislide-setup revert
Icon=edit-undo
Terminal=false
Categories=System;Utility;Settings;
EOF
    chmod 0644 "${REVERT_DESKTOP}"

    refresh_desktop_caches

    if systemd_user_available; then
        systemctl --user daemon-reload
        if systemctl --user is-active --quiet gesture-sliderd.service 2>/dev/null ||
           systemctl --user is-enabled --quiet gesture-sliderd.service 2>/dev/null; then
            systemctl --user disable --now gesture-sliderd.service >/dev/null 2>&1 || true
        fi
        systemctl --user enable precislided.service >/dev/null 2>&1 || true
        systemctl --user restart precislided.service
    elif is_system_package; then
        echo "Note: systemd user session not detected; start 'precislided &' via your init/WM session." >&2
    fi

    if command -v inputactions >/dev/null 2>&1; then
        inputactions config reload >/dev/null 2>&1 || true
    fi

    touch "${FLAG_FILE}"
    notify_user "precislide installed cleanly! Run 'precislide revert' anytime to restore your exact previous setup."
}

current_installed_version() {
    if [[ -x "${BINDIR}/precislided" ]]; then
        "${BINDIR}/precislided" --version 2>/dev/null | awk '{print $2}' | sed 's/^v//'
    elif [[ -x "${SCRIPT_DIR}/precislided" ]]; then
        "${SCRIPT_DIR}/precislided" --version 2>/dev/null | awk '{print $2}' | sed 's/^v//'
    else
        echo "0.0.0"
    fi
}

latest_release_tag() {
    local api_url="${PRECISLIDE_UPDATE_API_URL:-https://api.github.com/repos/${REPO_SLUG}/releases/latest}"
    local json
    json="$(curl -fsSL --connect-timeout 8 --max-time 20 "${api_url}" 2>/dev/null || true)"
    if [[ -z "${json}" ]]; then
        return 1
    fi
    printf '%s\n' "${json}" | sed -n 's/.*"tag_name"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' | head -n 1
}

cmd_update() {
    local check_only=0
    local from_source=0
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --check) check_only=1; shift ;;
            --from-source) from_source=1; shift ;;
            --prefix) PREFIX="$2"; BINDIR="${PREFIX}/bin"; shift 2 ;;
            *) echo "Unknown update option: $1" >&2; exit 1 ;;
        esac
    done

    local cur_ver
    cur_ver="$(current_installed_version)"

    if [[ "${check_only}" == "0" ]] && is_system_package; then
        echo "precislide in ${PREFIX} is managed by $(system_pkg_upgrade_hint)." >&2
        exit 1
    fi

    if [[ "${from_source}" == "1" ]]; then
        local repo_dir="${DEFAULT_REPO_DIR}"
        if [[ ! -d "${repo_dir}/.git" ]]; then
            echo "No git repository found at ${repo_dir} for --from-source update." >&2
            exit 1
        fi
        git -C "${repo_dir}" fetch --tags --quiet
        git -C "${repo_dir}" pull --ff-only --quiet || true
        make -C "${repo_dir}" all
        local cargo_bin
        cargo_bin="$(command -v cargo 2>/dev/null || echo "${HOME}/.cargo/bin/cargo")"
        if [[ -x "${cargo_bin}" && -f "${repo_dir}/studio/Cargo.toml" ]]; then
            "${cargo_bin}" build --release --manifest-path "${repo_dir}/studio/Cargo.toml"
        fi
        cmd_install --prefix "${PREFIX}" --repo "${repo_dir}"
        echo "Updated cleanly from source (${cur_ver} -> $(current_installed_version))."
        return 0
    fi

    local tag=""
    tag="$(latest_release_tag || true)"
    local lat_ver="${tag#v}"
    if [[ -z "${tag}" ]]; then
        echo "installed=${cur_ver} latest=unknown update_available=false error=offline"
        [[ "${check_only}" == "1" ]] && return 0
        echo "Cannot reach GitHub Releases; check network or pass '--from-source'." >&2
        exit 1
    fi

    local avail="false"
    if [[ "${cur_ver}" != "${lat_ver}" ]]; then
        local newer
        newer="$(printf '%s\n%s\n' "${cur_ver}" "${lat_ver}" | sort -V | tail -n 1)"
        if [[ "${newer}" == "${lat_ver}" ]]; then
            avail="true"
        fi
    fi

    echo "installed=${cur_ver} latest=${lat_ver} update_available=${avail}"
    if [[ "${check_only}" == "1" ]]; then
        return 0
    fi
    if [[ "${avail}" == "false" ]]; then
        notify_user "precislide ${cur_ver} is already up to date."
        return 0
    fi

    if ! command -v make >/dev/null 2>&1 || (! command -v gcc >/dev/null 2>&1 && ! command -v clang >/dev/null 2>&1); then
        echo "Build toolchain (gcc/clang + make) required to compile updated daemon." >&2
        exit 1
    fi

    local tmp_upd
    tmp_upd="$(mktemp -d /tmp/precislide-upd-XXXXXX)"
    local src_tar="${tmp_upd}/precislide-${tag}.tar.gz"
    local src_url="${PRECISLIDE_ARCHIVE_BASE:-https://github.com/${REPO_SLUG}/archive/refs/tags}/${tag}.tar.gz"
    local rel_base="${PRECISLIDE_RELEASE_BASE:-https://github.com/${REPO_SLUG}/releases/download/${tag}}"

    curl -fsSL --connect-timeout 10 --max-time 60 "${src_url}" -o "${src_tar}"
    tar -xzf "${src_tar}" -C "${tmp_upd}"
    local unpacked
    unpacked="$(find "${tmp_upd}" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
    if [[ -z "${unpacked}" || ! -f "${unpacked}/Makefile" ]]; then
        rm -rf "${tmp_upd}"
        echo "Invalid source archive extracted from ${src_url}." >&2
        exit 1
    fi

    make -C "${unpacked}" all test

    local arch
    arch="$(uname -m)"
    if [[ "${arch}" == "x86_64" ]]; then
        local studio_bin="${unpacked}/studio/target/release/precislide-studio"
        mkdir -p "$(dirname "${studio_bin}")"
        if curl -fsSL --connect-timeout 10 --max-time 60 "${rel_base}/SHA256SUMS" -o "${tmp_upd}/SHA256SUMS" 2>/dev/null &&
           curl -fsSL --connect-timeout 10 --max-time 60 "${rel_base}/precislide-studio-linux-x86_64" -o "${tmp_upd}/precislide-studio-linux-x86_64" 2>/dev/null; then
            if (cd "${tmp_upd}" && grep -F "precislide-studio-linux-x86_64" SHA256SUMS | sha256sum -c --status); then
                chmod 0755 "${tmp_upd}/precislide-studio-linux-x86_64"
                mv "${tmp_upd}/precislide-studio-linux-x86_64" "${studio_bin}"
            else
                echo "WARN: SHA256SUMS verification failed for precislide-studio binary; keeping local build if present." >&2
            fi
        elif curl -fsSL --connect-timeout 10 --max-time 60 "${rel_base}/precislide-studio-linux-x86_64" -o "${studio_bin}" 2>/dev/null; then
            chmod 0755 "${studio_bin}"
        fi
    fi

    # Snapshot old binaries in case new daemon fails health check
    local rollback_dir="${STATE_DIR}/rollback-bin"
    rm -rf "${rollback_dir}"
    mkdir -p "${rollback_dir}"
    for b in precislide precislided precislide-ctl precislide-setup precislide-studio; do
        [[ -e "${BINDIR}/${b}" ]] && cp -a "${BINDIR}/${b}" "${rollback_dir}/${b}"
    done

    cmd_install --prefix "${PREFIX}" --repo "${unpacked}"

    if systemd_user_available && systemctl --user is-active --quiet precislided.service 2>/dev/null; then
        systemctl --user restart precislided.service || true
        sleep 0.5
        if ! "${BINDIR}/precislide-ctl" ping >/dev/null 2>&1; then
            echo "Updated daemon failed ping check; rolling back previous binaries!" >&2
            for b in precislide precislided precislide-ctl precislide-setup precislide-studio; do
                [[ -e "${rollback_dir}/${b}" ]] && cp -a "${rollback_dir}/${b}" "${BINDIR}/${b}"
            done
            systemctl --user restart precislided.service || true
            rm -rf "${tmp_upd}"
            exit 1
        fi
    fi

    rm -rf "${tmp_upd}" "${rollback_dir}"
    notify_user "Updated precislide cleanly (${cur_ver} -> ${lat_ver}). Configuration preserved."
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
    local defer_reload="${1:-0}"
    if [[ ! -d "${BASELINE_DIR}" || ! -f "${BASELINE_DIR}/meta.env" ]]; then
        echo "No baseline snapshot found at ${BASELINE_DIR}; nothing to revert." >&2
        exit 1
    fi

    # shellcheck disable=SC1090,SC1091
    source "${BASELINE_DIR}/meta.env"

    if systemd_user_available; then
        if [[ "${PRECISLIDE_WAS_ACTIVE:-0}" == "0" || "${defer_reload}" == "1" ]]; then
            systemctl --user stop precislided.service >/dev/null 2>&1 || true
        fi
        if [[ "${PRECISLIDE_WAS_ENABLED:-0}" == "0" || "${defer_reload}" == "1" ]]; then
            systemctl --user disable precislided.service >/dev/null 2>&1 || true
        fi
    fi

    if [[ -f "${BASELINE_DIR}/created_absence.list" ]]; then
        while IFS= read -r target_path; do
            [[ -z "$target_path" ]] && continue
            rm -f "$target_path"
        done < "${BASELINE_DIR}/created_absence.list"
    fi

    rmdir "${CFG_HOME}/precislide" 2>/dev/null || true
    rmdir "${PREFIX}/share/precislide" 2>/dev/null || true

    restore_or_remove "config/precislide/config.toml" "${CFG_HOME}/precislide/config.toml"
    restore_or_remove "config/inputactions/config.yaml" "${CFG_HOME}/inputactions/config.yaml"
    restore_or_remove "config/libinput-gestures.conf" "${CFG_HOME}/libinput-gestures.conf"
    restore_or_remove "config/fusuma/config.yml" "${CFG_HOME}/fusuma/config.yml"
    restore_or_remove "systemd/precislided.service" "${SYSTEMD_USER_DIR}/precislided.service"
    restore_or_remove "systemd/gesture-sliderd.service" "${SYSTEMD_USER_DIR}/gesture-sliderd.service"
    restore_or_remove "autostart/precislide-daemon.desktop" "${AUTOSTART_DIR}/precislide-daemon.desktop"
    restore_or_remove "bin/precislide" "${BINDIR}/precislide"
    restore_or_remove "bin/precislided" "${BINDIR}/precislided"
    restore_or_remove "bin/precislide-ctl" "${BINDIR}/precislide-ctl"
    restore_or_remove "bin/precislide-studio" "${BINDIR}/precislide-studio"
    restore_or_remove "bin/precislide-setup" "${BINDIR}/precislide-setup"
    restore_or_remove "share/precislide/config.toml.example" "${PREFIX}/share/precislide/config.toml.example"
    restore_or_remove "applications/precislide-revert.desktop" "${REVERT_DESKTOP}"
    restore_or_remove "applications/precislide-studio.desktop" "${APP_DESKTOP}"
    restore_or_remove "icons/io.github.sky_ruler.precislide.svg" \
        "${DATA_HOME}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg"
    restore_or_remove "metainfo/io.github.sky_ruler.precislide.metainfo.xml" \
        "${DATA_HOME}/metainfo/io.github.sky_ruler.precislide.metainfo.xml"
    restore_or_remove "man/man1/precislide.1" "${PREFIX}/share/man/man1/precislide.1"
    restore_or_remove "man/man5/precislide.toml.5" "${PREFIX}/share/man/man5/precislide.toml.5"
    restore_or_remove "man/man8/precislided.8" "${PREFIX}/share/man/man8/precislided.8"
    restore_or_remove "completions/precislide.bash" "${PREFIX}/share/bash-completion/completions/precislide"
    restore_or_remove "completions/_precislide" "${PREFIX}/share/zsh/site-functions/_precislide"
    restore_or_remove "completions/precislide.fish" "${PREFIX}/share/fish/vendor_completions.d/precislide.fish"

    if [[ "${defer_reload}" != "1" ]]; then
        refresh_desktop_caches
        if systemd_user_available; then
            systemctl --user daemon-reload
            if [[ "${PRECISLIDE_WAS_ACTIVE:-0}" == "1" ]]; then
                systemctl --user restart precislided.service >/dev/null 2>&1 || true
            fi
        fi
    fi

    if systemd_user_available; then
        if [[ "${LEGACY_ENABLED:-0}" == "1" ]]; then
            systemctl --user enable gesture-sliderd.service >/dev/null 2>&1 || true
        fi
        if [[ "${LEGACY_ACTIVE:-0}" == "1" ]]; then
            systemctl --user start gesture-sliderd.service >/dev/null 2>&1 || true
        fi
    fi

    if command -v inputactions >/dev/null 2>&1; then
        inputactions config reload >/dev/null 2>&1 || true
    fi

    local archive
    archive="${STATE_DIR}/reverted-$(date +%Y%m%d-%H%M%S)"
    rm -f "${FLAG_FILE}"
    mv "${BASELINE_DIR}" "${archive}"
    notify_user "Reverted cleanly to original snapshot (archived at ${archive})."
}

cmd_uninstall() {
    local purge=0
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --purge) purge=1; shift ;;
            --prefix) PREFIX="$2"; BINDIR="${PREFIX}/bin"; shift 2 ;;
            --yes) shift ;;
            *) echo "Unknown uninstall option: $1" >&2; exit 1 ;;
        esac
    done

    # Restore baseline if user had a snapshot (recovers prior desktop services/configs losslessly)
    if [[ -d "${BASELINE_DIR}" && -f "${BASELINE_DIR}/meta.env" ]]; then
        cmd_revert 1
    fi

    if systemd_user_available; then
        systemctl --user stop precislided.service >/dev/null 2>&1 || true
        systemctl --user disable precislided.service >/dev/null 2>&1 || true
        if ! is_system_package; then
            rm -f "${SYSTEMD_USER_DIR}/precislided.service"
        fi
        systemctl --user daemon-reload || true
    fi

    if is_system_package; then
        rm -f "${REVERT_DESKTOP}"
        refresh_desktop_caches
        if [[ "${purge}" == "1" ]]; then
            rm -rf "${CFG_HOME}/precislide" "${STATE_DIR}"
            echo "Removed user configuration (${CFG_HOME}/precislide) and state (${STATE_DIR})."
        else
            echo "Preserved user config at ${CFG_HOME}/precislide (pass '--purge' to delete it too)."
        fi
        echo "System binaries in ${PREFIX} belong to your package manager ($(system_pkg_upgrade_hint))."
        echo "Remove system package cleanly with: sudo apt remove precislide / sudo dnf remove precislide / sudo pacman -R precislide"
        return 0
    fi

    rm -f "${BINDIR}/precislide" "${BINDIR}/precislided" "${BINDIR}/precislide-ctl" \
          "${BINDIR}/precislide-setup" "${BINDIR}/precislide-studio" \
          "${AUTOSTART_DIR}/precislide-daemon.desktop"
    rm -f "${REVERT_DESKTOP}" "${APP_DESKTOP}"
    rm -f "${DATA_HOME}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg" \
          "${DATA_HOME}/metainfo/io.github.sky_ruler.precislide.metainfo.xml"
    rm -f "${PREFIX}/share/man/man1/precislide.1" \
          "${PREFIX}/share/man/man5/precislide.toml.5" \
          "${PREFIX}/share/man/man8/precislided.8"
    rm -f "${PREFIX}/share/bash-completion/completions/precislide" \
          "${PREFIX}/share/zsh/site-functions/_precislide" \
          "${PREFIX}/share/fish/vendor_completions.d/precislide.fish"
    rm -rf "${PREFIX}/share/precislide" "${DATA_HOME}/precislide-src"

    refresh_desktop_caches

    if [[ "${purge}" == "1" ]]; then
        rm -rf "${CFG_HOME}/precislide" "${STATE_DIR}"
        echo "Removed configuration (${CFG_HOME}/precislide) and state (${STATE_DIR})."
    else
        echo "Preserved user config at ${CFG_HOME}/precislide (pass '--purge' to delete it too)."
    fi

    for udev_file in /etc/udev/rules.d/60-precislide.rules /etc/udev/rules.d/90-precislide.rules; do
        if [[ -f "${udev_file}" ]]; then
            if [[ -w "${udev_file}" ]]; then
                rm -f "${udev_file}"
                if command -v udevadm >/dev/null 2>&1; then
                    udevadm control --reload-rules >/dev/null 2>&1 || true
                fi
            else
                echo "Note: system udev rule remains at ${udev_file}. Remove with:"
                echo "  sudo rm -f ${udev_file} && sudo udevadm control --reload-rules"
            fi
        fi
    done

    notify_user "precislide uninstalled cleanly."
}

cmd_status() {
    echo "Version    : $(current_installed_version)"
    if [[ -f "${FLAG_FILE}" && -f "${BASELINE_DIR}/meta.env" ]]; then
        echo "State      : precislide active (baseline snapshot saved)"
        cat "${BASELINE_DIR}/meta.env"
        echo "Revert cmd : precislide revert"
    else
        echo "State      : no active precislide-setup snapshot"
    fi
    if systemd_user_available; then
        local ps_st="inactive"
        local leg_st="inactive"
        if systemctl --user is-active --quiet precislided.service; then
            ps_st="active"
        fi
        if systemctl --user is-active --quiet gesture-sliderd.service; then
            leg_st="active"
        fi
        echo "precislided: ${ps_st}"
        echo "legacy     : ${leg_st}"
    fi
}

case "${1:-}" in
    install)
        shift
        cmd_install "$@"
        ;;
    update)
        shift
        cmd_update "$@"
        ;;
    revert)
        cmd_revert
        ;;
    uninstall)
        shift
        cmd_uninstall "$@"
        ;;
    status)
        cmd_status
        ;;
    *)
        cat <<EOF
Usage: $(basename "$0") <install|update|revert|uninstall|status> [options]

Commands:
  install [--prefix DIR] [--repo DIR]   Snapshot prior config/services, build, and activate precislide
  update [--check] [--from-source]      Verify & install latest release or pull source update cleanly
  revert                                Restore exact original config, binaries, and services cleanly
  uninstall [--purge]                   Cleanly stop daemon and remove all precislide installed files
  status                                Show active snapshot, version, and systemd service status
EOF
        exit 1
        ;;
esac
