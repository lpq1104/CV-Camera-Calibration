#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
build="${CAMCALIB_BUILD_DIR:-$root/build/linux}"
log="$(mktemp)"
QT_QPA_PLATFORM=xcb "$build/camera_calibration" "$root/data/pinhole/1.jpg" >"$log" 2>&1 &
app_pid=$!
cleanup() { kill "$app_pid" 2>/dev/null || true; wait "$app_pid" 2>/dev/null || true; cat "$log"; rm -f -- "$log"; }
trap cleanup EXIT
for attempt in $(seq 1 20); do
    kill -0 "$app_pid"
    if xwininfo -root -tree 2>/dev/null | grep -E '相机标定.*camera_calibration'; then
        echo 'WSLg/XCB main window found'
        exit 0
    fi
    sleep 1
done
echo 'Main window not found' >&2
exit 1
