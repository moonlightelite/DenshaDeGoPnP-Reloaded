#!/bin/bash
# frame_probe_smoke.sh TAG [SECONDS] [YIELD=0|1] - start the ORIGINAL with tools/lane/frame_probe.c in LD_PRELOAD, let it run SECONDS (default 40: the
# title screen) and report whether it is alive and what the probe logged. Run through tools/lane/rpi5_orig.sh (the serialising lock):
#   tools/lane/rpi5_orig.sh tools/lane/frame_probe_smoke.sh sm1 40 1
set -u
TAG=${1:-sm1}; SECS=${2:-40}; YIELD=${3:-0}
DISP=${DISP:-:97}
OUT=${OUT_ROOT:-$HOME/intro_runs}/$TAG
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
FP_DIR=${FP_DIR:-$HOME/fp}
mkdir -p "$OUT" "$FP_DIR/tmp"
for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    sleep 10
done
pgrep -x dgf >/dev/null && { echo "a dgf is running: not touching it" >&2; exit 3; }
TMPDIR="$FP_DIR/tmp" gcc -shared -fPIC -O1 -g -o "$FP_DIR/frame_probe.so" "$FP_DIR/frame_probe.c" -ldl -lpthread || exit 4
cd "$GAME_DIR" || exit 4
setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
XPID=$!
for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
rm -f "$OUT/fp.log" "$OUT/arm"
export LD_PRELOAD="$FP_DIR/frame_probe.so" FP_OUT="$OUT/fp.log" FP_ADDRS="mmm:6d74d4,gc:6d74cc:x,sMode:6d7978" FP_ARM_FILE="$OUT/arm"
[ "$YIELD" = 1 ] && export FP_YIELD=1
DGF_VBOUT=/nonexistent/vb DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
unset LD_PRELOAD
GPID=$(pgrep -x dgf | head -1)
echo "dgf pid $GPID yield=$YIELD"
touch "$OUT/arm"
sleep "$SECS"
if [ -n "$GPID" ] && [ -d "/proc/$GPID" ]; then echo "ALIVE after $SECS s"; else echo "DEAD (see game.log)"; fi
echo "fp.log lines: $(wc -l < "$OUT/fp.log")"; head -3 "$OUT/fp.log"; tail -2 "$OUT/fp.log"
tail -5 "$OUT/game.log"
[ -n "$GPID" ] && [ -d "/proc/$GPID" ] && kill "$GPID" 2>/dev/null
sleep 2
kill "$XPID" 2>/dev/null
