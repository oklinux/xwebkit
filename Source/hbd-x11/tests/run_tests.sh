#!/bin/sh
# Run the X11 conformance test against a private Xvfb display.
set -eu
BIN="${1:-./build/test_mg_x11}"

if [ ! -x "$BIN" ]; then
    echo "missing test binary: $BIN" >&2
    exit 1
fi

if ! command -v Xvfb >/dev/null 2>&1; then
    echo "SKIP: Xvfb not installed; cannot run the X11 conformance test" >&2
    exit 0
fi

DISPNUM="${MG_TEST_DISPLAY_NUM:-97}"
tries=0
while [ -e "/tmp/.X${DISPNUM}-lock" ] && [ "$tries" -lt 20 ]; do
    DISPNUM=$((DISPNUM + 1))
    tries=$((tries + 1))
done

Xvfb ":${DISPNUM}" -screen 0 1024x768x24 -nolisten tcp >/tmp/mg_x11_xvfb.log 2>&1 &
XVFB_PID=$!
cleanup() {
    kill "$XVFB_PID" 2>/dev/null || true
    wait "$XVFB_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

i=0
while [ "$i" -lt 50 ]; do
    if DISPLAY=":${DISPNUM}.0" xdpyinfo >/dev/null 2>&1; then
        break
    fi
    i=$((i + 1))
    sleep 0.1
done

DISPLAY=":${DISPNUM}.0" "$BIN"