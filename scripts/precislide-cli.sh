#!/usr/bin/env bash
set -euo pipefail

# Unified user-friendly entrypoint for precislide (`precislide`, `precislide update`, `precislide uninstall`, etc.)
BINDIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export PRECISLIDE_PREFIX="${PRECISLIDE_PREFIX:-$(cd "${BINDIR}/.." && pwd)}"

PREFIX_ARGS=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        -s|--socket|-c|--config|-d|--device)
            if [[ $# -lt 2 ]]; then
                echo "Option $1 requires an argument" >&2
                exit 1
            fi
            PREFIX_ARGS+=("$1" "$2")
            shift 2
            ;;
        *)
            break
            ;;
    esac
done

case "${1:-}" in
    ""|gui|studio)
        if [[ ! -x "${BINDIR}/precislide-studio" ]]; then
            echo "precislide-studio binary is not installed in ${BINDIR}. Run 'precislide update' or 'make install-studio'." >&2
            exit 1
        fi
        exec "${BINDIR}/precislide-studio"
        ;;
    install|update|revert|uninstall)
        exec "${BINDIR}/precislide-setup" "$@"
        ;;
    status|targets|ping|reload|explain|profile|start|stop)
        exec "${BINDIR}/precislide-ctl" "${PREFIX_ARGS[@]}" "$@"
        ;;
    doctor|probe|list-devices|validate)
        cmd="$1"
        shift
        exec "${BINDIR}/precislided" "${PREFIX_ARGS[@]}" "--${cmd}" "$@"
        ;;
    version|-v|--version)
        exec "${BINDIR}/precislided" --version
        ;;
    autostart-ensure)
        if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
            if systemctl --user is-enabled --quiet precislided.service 2>/dev/null &&
               ! systemctl --user is-active --quiet precislided.service 2>/dev/null; then
                exec systemctl --user start --no-block precislided.service
            fi
        elif [[ -x "${BINDIR}/precislided" ]] && [[ -f "${XDG_STATE_HOME:-$HOME/.local/state}/precislide/installed.flag" ]]; then
            if ! "${BINDIR}/precislide-ctl" ping >/dev/null 2>&1; then
                exec "${BINDIR}/precislided"
            fi
        fi
        exit 0
        ;;
    -h|--help|help)
        cat <<'EOF'
precislide — Universal Precision Touchpad Engine & Studio

Usage:
  precislide                       Launch precislide Studio (touchpad gesture configuration UI)
  precislide install               Snapshot prior setup, install & enable daemon + Studio
  precislide update [--check]      Check for or install verified updates cleanly
  precislide revert                One-click revert back to pre-precislide configuration
  precislide uninstall [--purge]   Cleanly remove precislide binaries, units, and desktop files
  precislide status                Query running daemon status JSON
  precislide targets               List live discovered audio streams, monitors & touchpads
  precislide doctor                Inspect touchpad permissions, uinput, backends & peer conflicts
  precislide reload                Reload ~/.config/precislide/config.toml cleanly
EOF
        ;;
    *)
        echo "Unknown command: $1 (try 'precislide --help')" >&2
        exit 1
        ;;
esac
