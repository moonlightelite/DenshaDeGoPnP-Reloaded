#!/bin/bash
# orig_mem_dump.sh [ADDR LEN [OUTFILE]]  - start the ORIGINAL game, read LEN bytes at ADDR from its memory once the static initialisers have run, stop it.
# Default: replayData, the 36 replay camera rigs of setCameraLib (0x6d58b4, 36 x 0x24 bytes); writes ~/rig_runs/memdump/replaydata.hex (one 32-bit word per line).
# Run through tools/lane/rpi5_orig.sh (it holds the original-lane lock); about a minute.
set -u
ADDR=${1:-0x6d58b4}
LEN=${2:-1296}
DISP=${DISP:-:97}
OUT=$HOME/rig_runs/memdump
FILE=${3:-$OUT/replaydata.hex}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
for i in $(seq 1 180); do
    if ! pgrep -x dgf >/dev/null && [ ! -e "/tmp/.X11-unix/X${DISP#:}" ]; then break; fi
    sleep 10
done
pgrep -x dgf >/dev/null && { echo "error: a dgf is running" >&2; exit 3; }
[ -e "/tmp/.X11-unix/X${DISP#:}" ] && { echo "error: display $DISP in use" >&2; exit 3; }
rm -rf "$OUT"; mkdir -p "$OUT" || exit 4
cd "$GAME_DIR" || exit 4
export OUT
cleanup() {
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill "$P" 2>/dev/null
    sleep 2
    [ -s "$OUT/dgf.pid" ] && P=$(cat "$OUT/dgf.pid") && [ -d "/proc/$P" ] && kill -9 "$P" 2>/dev/null
    [ -s "$OUT/xvfb.pid" ] && X=$(cat "$OUT/xvfb.pid") && [ -d "/proc/$X" ] && kill "$X" 2>/dev/null
}
trap cleanup EXIT
setsid Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
for i in $(seq 1 30); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
pgrep -f "^Xvfb $DISP " | head -1 > "$OUT/xvfb.pid"
WRAP='"$@" & p=$!; echo $p > "$OUT/dgf.pid"; wait $p'
env RGATE_DIR="$OUT" DGF_VBOUT=/nonexistent/vb DISPLAY=$DISP DGF_DIR=$GAME_DIR SHIM=$PORT_DIR/libdgf_shim.so STUBS=$PORT_DIR/stubs \
    setsid bash -c "$WRAP" _ "$PORT_DIR/run-dgf.sh" > "$OUT/game.log" 2>&1 < /dev/null &
sleep 3
PID=$(cat "$OUT/dgf.pid" 2>/dev/null)
[ -n "$PID" ] && [ -d "/proc/$PID" ] || { echo "error: dgf did not start" >&2; exit 4; }
for i in $(seq 1 20); do [ "$(cat /proc/$PID/comm 2>/dev/null)" = "dgf" ] && break; sleep 0.5; done
sleep 12
python3 - "$PID" "$ADDR" "$LEN" "$FILE" <<'EOF'
import os, struct, sys
pid, addr, n, out = int(sys.argv[1]), int(sys.argv[2], 0), int(sys.argv[3]), sys.argv[4]
fd = os.open("/proc/%d/mem" % pid, os.O_RDONLY)
b = os.pread(fd, n, addr)
with open(out, "w") as f:
    for i in range(0, len(b), 4):
        f.write("%08x\n" % struct.unpack("<I", b[i:i + 4])[0])
print("read %d bytes at %#x -> %s" % (len(b), addr, out))
EOF
echo "done"
