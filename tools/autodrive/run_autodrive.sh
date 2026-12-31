#!/usr/bin/env bash
# run_autodrive.sh — criterion-3 verification harness: drive the UNMODIFIED
# tar autodrive script against the reimplementation's compiled dgf binary.
#
# Environment it provides (the scripts' contract, prototype_autodrive.py):
#   - a process named exactly `dgf` (pgrep -x) with /proc/<pid>/mem readable
#     at the original binary's fixed absolute addresses (telemetry arena),
#   - an X11 display :0 with a focused, named window receiving injected keys,
#   - an `xdotool` binary on PATH speaking the keydown/keyup CLI.
#
# Scripts are used verbatim (prototype_autodrive.py + prototype_autodrive_logic.py
# are copied from the tar into tools/autodrive/ by the first run).
#
# Usage: run_autodrive.sh [menu_line] [menu_index] [max_seconds]
#   menu_line:  yamanote (default) | chuo | osaka | tokaido
#   menu_index: diagram row driven by --menu-index (A03=3 default: 2 stops)
#   Result: AUTODRIVE-EXIT=0 and the script's "complete" line = PASS.
set -u
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
TAR=$HOME/code/dgtyp3zzzz.tar
MENU_LINE="${1:-yamanote}"
MENU_INDEX="${2:-3}"
MAX_SECONDS="${3:-1200}"
LOG=/tmp/dgf_autodrive.log
RECORD=/tmp/dgf_autodrive.jsonl
rm -f "$RECORD"

echo "== build xdotool shim =="
make -C "$REPO/tools/autodrive" xdotool || exit 1

echo "== copy unmodified autodrive scripts from the tar =="
cp -f "$TAR/prototype_autodrive.py" "$TAR/prototype_autodrive_logic.py" "$REPO/tools/autodrive/" || exit 1

echo "== start Xvfb :0 =="
if ! pgrep -x Xvfb > /dev/null 2>&1; then
    Xvfb :0 -screen 0 1280x720x24 > /tmp/dgf_xvfb.log 2>&1 &
    XVFB_PID=$!
    sleep 1.5
else
    XVFB_PID=""
    echo "   (existing Xvfb on :0 reused)"
fi
export DISPLAY=:0
export PATH="$REPO/tools/autodrive:$PATH"

# Single-instance hygiene: every prior dgf (including stale harness/hub
# launches from interrupted runs) must be gone before we start, or the
# autodrive script's pgrep and the shim's window scan will attach to the
# oldest leftover instead of this run's game.
pkill -9 -x dgf 2>/dev/null || true
sleep 1

# No audio hardware on the headless harness box: SDL and OpenAL-soft would
# block probing pulse/pipewire at startup. Dummy/null backends keep the boot
# deterministic (the game's audio output is not part of the autodrive
# contract — the scripts attach purely via /proc telemetry and X11 keys).
# LP_NUM_THREADS=0: Mesa llvmpipe's multi-threaded rasterizer deadlocks its
# own thread pool after a few minutes on Xvfb; single-threaded rendering is
# stable and rendering is not part of the autodrive contract anyway.
# DGF_NO_RENDER=1 skips GL/render-thread entirely (window kept for input):
# the JobPool/render-thread draw path can also deadlock under WM-less Xvfb.
SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null LP_NUM_THREADS=0 DGF_NO_RENDER=1 DGF_BG_DEBUG=1 \
    "$REPO/build/dgf" "$TAR/Data" > "$LOG" 2>&1 &
DGF_PID=$!
for _ in $(seq 1 30); do
    pgrep -x dgf > /dev/null 2>&1 && break
    sleep 1
done
if ! pgrep -x dgf > /dev/null 2>&1; then
    echo "FATAL: dgf did not start"
    tail -20 "$LOG"
    exit 3
fi
grep -E "SDL2 initialized|telemetry arena|falling back to headless|Main loop started" "$LOG" || true
sleep 3

echo "== run unmodified autodrive (menu-line $MENU_LINE index $MENU_INDEX) =="
cd "$REPO/tools/autodrive"
python3 prototype_autodrive.py --run --menu-line "$MENU_LINE" \
    --menu-index "$MENU_INDEX" --record "$RECORD" \
    --max-seconds "$MAX_SECONDS"
RC=$?

kill "$DGF_PID" 2>/dev/null || true
[ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true

echo "AUTODRIVE-EXIT=$RC"
echo "== dgf log tail =="
tail -5 "$LOG"
exit "$RC"
