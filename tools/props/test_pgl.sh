#!/bin/bash
# test_pgl.sh (props area) - smoke test of props_gltrace.so against the ORIGINAL on the RPi5: start the game with
# the recorder and an already-armed trigger, wait for the recording to finish (the first frames = title screen),
# print a summary. Run it through the orig wrapper:
#   tools/lane/rpi5_orig.sh tools/props/test_pgl.sh [TAG]
# Own processes only (Xvfb :97 + dgf, stopped by PID); refuses to run next to another dgf.
set -u
TAG=${1:-pgltest}
DISP=${DISP:-:97}
OUT=$HOME/inplay_runs/$TAG
GAME_DIR=$HOME/dgf_orig_run
PORT_DIR=$HOME/dgf-port/port
PGL_SO=${PGL_SO:-$HOME/impl_lane/props/pgl/props_gltrace.so}
# wait (up to 40 min) for somebody else's original run to finish instead of failing: the local mutex does not always
# serialise runs started by older wrappers
for _w in $(seq 1 240); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    sleep 10
done
if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running " >&2; exit 3; fi
if [ -e "/tmp/.X11-unix/X${DISP#:}" ]; then echo "error: display $DISP is in use" >&2; exit 3; fi
rm -rf "$OUT"; mkdir -p "$OUT/pgl" || exit 4
cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
}
trap cleanup EXIT
for attempt in 1 2 3; do
    setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
    for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
    DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break
    sleep 3
done
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
: > "$OUT/pgl/trigger"
cd "$GAME_DIR" || exit 4
DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    LD_PRELOAD="$PGL_SO" PGL_OUT="$OUT/pgl" PGL_TRIGGER="$OUT/pgl/trigger" PGL_FRAMES=3 \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
pgrep -x dgf | head -1 > "$OUT/dgf.pid"
echo "dgf pid $(cat "$OUT/dgf.pid")"
for i in $(seq 1 180); do
    [ -e "$OUT/pgl/done" ] && break
    [ -d "/proc/$(cat "$OUT/dgf.pid")" ] || { echo "game exited early"; break; }
    sleep 1
done
echo "done marker: $(cat "$OUT/pgl/done" 2>/dev/null)"
ls -la "$OUT/pgl" | head
echo "draw lines: $(grep -c '^F' "$OUT/pgl/draws.txt" 2>/dev/null)"
head -3 "$OUT/pgl/draws.txt" 2>/dev/null | cut -c1-600
echo "v blobs: $(ls "$OUT/pgl/v" | wc -l) i blobs: $(ls "$OUT/pgl/i" | wc -l)"
tail -3 "$OUT/game.log" | cut -c1-200
