#!/usr/bin/env bash
set -euo pipefail

# Unified user-friendly entrypoint for precislide (`precislide`, `precislide doctor`, `precislide revert`, etc.)
BINDIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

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
        exec "${BINDIR}/precislide-studio"
        ;;
    install|revert)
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
    -h|--help|help)
        cat <<'EOF'
precislide — Universal Precision Touchpad Engine & Studio

Usage:
  precislide               Launch precislide Studio (GPU configuration & telemetry UI)
  precislide status        Query running daemon status JSON
  precislide targets       List live discovered PipeWire streams, monitors & MPRIS players
  precislide doctor        Inspect touchpad permissions, uinput, backends & peer conflicts
  precislide reload        Reload ~/.config/precislide/config.toml cleanly
  precislide install       Snapshot existing setup, install & enable daemon + Studio
  precislide revert        One-click revert back to pre-precislide configuration
EOF
        ;;
    *)
        echo "Unknown command: $1 (try 'precislide --help')" >&2
        exit 1
        ;;
esac
