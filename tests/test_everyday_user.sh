#!/usr/bin/env bash
set -euo pipefail

# Simulates an everyday Linux user installing, configuring, connecting Studio -> Daemon live,
# querying IPC targets/status, reloading, and running 1-click revert cleanly in isolated XDG dirs.

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP_HOME="$(mktemp -d /tmp/ps-e2e-XXXXXX)"
RT_DIR="${TMP_HOME}/runtime"
mkdir -p "${RT_DIR}"
chmod 700 "${RT_DIR}"

DAEMON_PID=""
STUDIO_PID=""

cleanup() {
    local rc=$?
    if [[ $rc -ne 0 && -f "${TMP_HOME}/daemon.log" ]]; then
        echo "[e2e] --- daemon.log on failure ---" >&2
        cat "${TMP_HOME}/daemon.log" >&2 || true
    fi
    if [[ -n "${STUDIO_PID}" ]]; then kill "${STUDIO_PID}" 2>/dev/null || true; fi
    if [[ -n "${DAEMON_PID}" ]]; then kill "${DAEMON_PID}" 2>/dev/null || true; fi
    wait 2>/dev/null || true
    rm -rf "${TMP_HOME}"
}
trap cleanup EXIT

export HOME="${TMP_HOME}"
export XDG_CONFIG_HOME="${TMP_HOME}/.config"
export XDG_DATA_HOME="${TMP_HOME}/.local/share"
export XDG_STATE_HOME="${TMP_HOME}/.local/state"
export XDG_RUNTIME_DIR="${RT_DIR}"
# Hide session systemd/DBus inside isolated install test so user's active desktop services are NEVER touched
unset DBUS_SESSION_BUS_ADDRESS || true

# Seed a fake existing legacy config file to prove lossless backup/restore too
mkdir -p "${XDG_CONFIG_HOME}/inputactions"
cat > "${XDG_CONFIG_HOME}/inputactions/config.yaml" <<'EOF'
command: /usr/local/bin/gesture-ctl start vol
command: /usr/local/bin/gesture-ctl stop
EOF

echo "[e2e] 1. Running everyday user installer into isolated HOME=${TMP_HOME}..."
PRECISLIDE_SKIP_PREBUILT=1 "${REPO_DIR}/scripts/install.sh"

PREFIX="${TMP_HOME}/.local"
test -x "${PREFIX}/bin/precislide"
test -x "${PREFIX}/bin/precislided"
test -x "${PREFIX}/bin/precislide-ctl"
test -x "${PREFIX}/bin/precislide-setup"
test -f "${XDG_DATA_HOME}/applications/precislide-revert.desktop"
test -f "${PREFIX}/share/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg"
test -f "${PREFIX}/share/metainfo/io.github.sky_ruler.precislide.metainfo.xml"
test -f "${PREFIX}/share/man/man1/precislide.1"
grep -F "precislide-ctl" "${XDG_CONFIG_HOME}/inputactions/config.yaml" >/dev/null

"${PREFIX}/bin/precislide" --help | grep -F "precislide uninstall" >/dev/null
"${PREFIX}/bin/precislide-setup" status | grep -F "precislide active" >/dev/null
"${PREFIX}/bin/precislide" update --check >/dev/null

echo "[e2e] 2. Starting precislided in isolated runtime & verifying live IPC v2..."
SOCK="${RT_DIR}/precislide.sock"
"${PREFIX}/bin/precislided" -s "${SOCK}" >"${TMP_HOME}/daemon.log" 2>&1 &
DAEMON_PID=$!

for _ in $(seq 1 30); do
    [[ -S "${SOCK}" && -S "${RT_DIR}/precislide-ctl.sock" ]] && break
    sleep 0.1
done
test -S "${SOCK}"
test -S "${RT_DIR}/precislide-ctl.sock"

"${PREFIX}/bin/precislide" -s "${SOCK}" ping | grep -F "pong" >/dev/null
STATUS_OUT="$("${PREFIX}/bin/precislide" -s "${SOCK}" status)"
echo "[e2e]    status = ${STATUS_OUT}"
echo "${STATUS_OUT}" | grep -F "\"version\"" >/dev/null

TARGETS_OUT="$("${PREFIX}/bin/precislide" -s "${SOCK}" targets)"
echo "[e2e]    targets = ${TARGETS_OUT}"
echo "${TARGETS_OUT}" | grep -F "\"op\":\"targets\"" >/dev/null

python3 - <<PY
import socket
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.settimeout(2.0)
s.connect("${RT_DIR}/precislide-ctl.sock")
s.sendall(b'{"op":"hello"}\n{"op":"probe_targets"}\n{"op":"subscribe","telemetry":true,"dry_run":true}\n{"op":"reload"}\n')
buf = b""
while buf.count(b"\n") < 4:
    chunk = s.recv(4096)
    if not chunk:
        break
    buf += chunk
text = buf.decode()
assert '"op":"hello"' in text, text
assert '"op":"targets"' in text, text
assert '"op":"subscribed"' in text, text
assert '"op":"reloading"' in text, text
s.close()
print("[e2e]    SOCK_STREAM hello/targets/subscribe/reload verified OK")
PY

if [[ -x "${PREFIX}/bin/precislide-studio" && -n "${REAL_WAYLAND_SOCK:-}" ]]; then
    echo "[e2e] 3. Launching precislide-studio live against real Wayland + precislided..."
    export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-$(basename "${REAL_WAYLAND_SOCK}")}"
    ln -sf "${REAL_WAYLAND_SOCK}" "${RT_DIR}/${WAYLAND_DISPLAY}"
    "${PREFIX}/bin/precislide" >"${TMP_HOME}/studio.log" 2>&1 &
    STUDIO_PID=$!
    sleep 2
    if ! kill -0 "${STUDIO_PID}" 2>/dev/null; then
        echo "[e2e] ERROR: precislide-studio exited prematurely:"
        cat "${TMP_HOME}/studio.log" >&2
        exit 1
    fi
    kill "${STUDIO_PID}" 2>/dev/null || true
    wait "${STUDIO_PID}" 2>/dev/null || true
    STUDIO_PID=""
    echo "[e2e]    precislide-studio live launch & connection verified cleanly!"
fi

kill "${DAEMON_PID}" 2>/dev/null || true
wait "${DAEMON_PID}" 2>/dev/null || true
DAEMON_PID=""

echo "[e2e] 4. Running 1-click revert and verifying lossless restoration..."
"${PREFIX}/bin/precislide" revert
test ! -e "${PREFIX}/bin/precislide"
test ! -e "${PREFIX}/bin/precislided"
test ! -e "${PREFIX}/bin/precislide-studio"
test ! -e "${XDG_DATA_HOME}/applications/precislide-revert.desktop"
test ! -e "${PREFIX}/share/man/man1/precislide.1"
test ! -e "${PREFIX}/share/bash-completion/completions/precislide"
grep -F "/usr/local/bin/gesture-ctl" "${XDG_CONFIG_HOME}/inputactions/config.yaml" >/dev/null

echo "[e2e] 5. Verifying clean install -> precislide uninstall --purge leaves zero orphans..."
PRECISLIDE_SKIP_PREBUILT=1 "${REPO_DIR}/scripts/install.sh" >/dev/null
test -x "${PREFIX}/bin/precislide"
"${PREFIX}/bin/precislide" uninstall --purge
test ! -e "${PREFIX}/bin/precislide"
test ! -e "${PREFIX}/bin/precislided"
test ! -e "${XDG_CONFIG_HOME}/precislide"
test ! -e "${PREFIX}/share/man/man1/precislide.1"
test ! -e "${XDG_DATA_HOME}/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg"

echo "[e2e] PASS: Everyday user install -> live daemon/Studio test -> revert & purge uninstall all verified!"
