#!/bin/bash
# run_impl_inplay.sh - the IMPLEMENTATION (armhf build under qemu-arm) at a standstill
# at a run progress, captured as a 1280x720 PPM (convert to PNG on the dev machine).
#
# RUNS ON EC2 (pipe it over ssh; nothing is compiled there):
#   ssh admin@ec2-arm 'bash -s -- PROGRESS_M SPEED_MPS TAG' < tools/inplay/run_impl_inplay.sh
#
#   PROGRESS_M  run progress in metres from the Osaki departure. Use the stop_progress_m
#               value written by run_orig_inplay.sh so both sides stand at the same point.
#   SPEED_MPS   must be 0 (see README.md: the impl can only be placed at standstill).
#   TAG         output name (default p<PROGRESS_M>).
#
# Mechanism: DGF_TELEPORT = RUN_START_CHAIN + PROGRESS_M. The implementation's
# departure runs by itself (no key input) and the teleport lands the train at
# PROGRESS_M with speed 0. DGF_SHOT_AT_METERS latches the capture at that run distance,
# then DGF_SHOT_SETTLE swaps let the area pack load before the frame is written.
#
# Outputs in $OUT_ROOT/<TAG>/ (default ~/inplay_runs/<TAG>/):
#   impl_<TAG>.ppm          1280x720 P6 capture
#   impl_<TAG>_state.txt    last telemetry line after the teleport, plus the route binding
#   console.log             full console (pty, line-buffered)
# Only the qemu-arm PID started by this script is stopped at the end.
set -u
PROGRESS_M=${1:-758}
SPEED_MPS=${2:-0}
TAG=${3:-p${PROGRESS_M}}
RUN_START_CHAIN=${RUN_START_CHAIN:-4012}   # chain of the diagram-01 start (Osaki): runStartAbs
BUILD=${BUILD:-$HOME/dgf-impl/build-armhf}
DATA=${DATA:-/home/admin/dgf/Data}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
SHOT_SETTLE=${DGF_SHOT_SETTLE:-45}
TIMEOUT_S=${TIMEOUT_S:-2400}
OUT=$OUT_ROOT/$TAG

if ! python3 -c "import sys; sys.exit(0 if float(sys.argv[1]) >= 0 and float(sys.argv[2]) == 0 else 1)" "$PROGRESS_M" "$SPEED_MPS"; then
    echo "error: PROGRESS_M must be >= 0 and SPEED_MPS must be 0 (the implementation can only be placed at standstill)" >&2
    exit 2
fi
if pgrep -x qemu-arm >/dev/null; then echo "error: a qemu-arm is already running (pid $(pgrep -x qemu-arm | head -1)) - not starting" >&2; exit 3; fi
mkdir -p "$OUT" || exit 4
rm -f "$OUT/impl_$TAG.ppm"
CHAIN=$(python3 -c "import sys; print('%.4f' % (float(sys.argv[1]) + float(sys.argv[2])))" "$RUN_START_CHAIN" "$PROGRESS_M")
cd "$BUILD" || exit 4

cleanup() {
    [ -s "$OUT/qemu.pid" ] && Q=$(cat "$OUT/qemu.pid") && [ -d "/proc/$Q" ] && kill "$Q" 2>/dev/null
    sleep 3
    [ -s "$OUT/qemu.pid" ] && Q=$(cat "$OUT/qemu.pid") && [ -d "/proc/$Q" ] && kill -9 "$Q" 2>/dev/null
}
trap cleanup EXIT

export DISPLAY=:0 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_PAD2BTN=1
export SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null DGF_NO_AUDIO=1 DGF_SKIP_WARNING=1
export DGF_SHOT=$OUT/impl_$TAG.ppm
if [ "$PROGRESS_M" = "0" ]; then
    # standstill at the departure platform: no teleport; the implementation reaches Run
    # with speed 0 by itself (staStart 4 by about frame 120). Capture at a fixed swap.
    export DGF_SHOT_AT_FRAME=${FRAME:-200}
else
    export DGF_TELEPORT=$CHAIN DGF_SHOT_AT_METERS=$PROGRESS_M DGF_SHOT_SETTLE=$SHOT_SETTLE
fi
script -qfc "qemu-arm -L /usr/arm-linux-gnueabihf ./dgf $DATA -autostart=0:1 -debugdata" "$OUT/console.log" > /dev/null 2>&1 < /dev/null &
sleep 4
pgrep -n -x qemu-arm > "$OUT/qemu.pid"
echo "teleport chain $CHAIN (progress $PROGRESS_M); qemu pid $(cat "$OUT/qemu.pid")"

t0=$(date +%s)
while [ ! -s "$OUT/impl_$TAG.ppm" ]; do
    [ -d "/proc/$(cat "$OUT/qemu.pid")" ] || { echo "error: qemu exited before the capture" >&2; exit 5; }
    [ $(( $(date +%s) - t0 )) -gt "$TIMEOUT_S" ] && { echo "error: timeout waiting for the capture" >&2; exit 6; }
    sleep 5
done
sleep 3    # the PPM write is complete once the size stops changing
S1=$(stat -c %s "$OUT/impl_$TAG.ppm"); sleep 2; S2=$(stat -c %s "$OUT/impl_$TAG.ppm")
[ "$S1" = "$S2" ] || echo "warning: PPM still changing"
kill "$(cat "$OUT/qemu.pid")" 2>/dev/null; sleep 3
[ -d "/proc/$(cat "$OUT/qemu.pid")" ] && kill -9 "$(cat "$OUT/qemu.pid")" 2>/dev/null

python3 - "$OUT" "$TAG" "$PROGRESS_M" "$CHAIN" <<'PY'
import re, sys
out, tag, prog, chain = sys.argv[1:5]
lines = open(out + "/console.log", "rb").read().decode("latin-1").splitlines()
state = [l for l in lines if re.search(r"\[\d{6}\] speed=", l)]
binding = [l for l in lines if "Route binding active" in l]
with open(out + "/impl_%s_state.txt" % tag, "w") as f:
    f.write("side: implementation (EC2, armhf build under qemu-arm, Xvfb :0 1280x720)\n")
    f.write("diagram: Yamanote Line diagram 01 (-autostart=0:1)\n")
    f.write("requested_progress_m: %s\n" % prog)
    f.write("teleport_chain_m: %s\n" % chain)
    f.write("route_binding: %s\n" % (binding[0].strip() if binding else "none"))
    f.write("telemetry_arena: %s\n" % ("unavailable (qemu guest mmap collision)" if any("cannot map" in l for l in lines) else "mapped"))
    if state:
        f.write("last_state_line: %s\n" % state[-1].strip())
        f.write("state_lines_seen: %d\n" % len(state))
    else:
        f.write("last_state_line: none (no -debugdata lines)\n")
print("state written:", out + "/impl_%s_state.txt" % tag)
PY
echo "done; outputs in $OUT"
