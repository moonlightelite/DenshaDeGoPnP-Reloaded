#!/bin/bash
# orig_gldt_inplay.sh RUNTAG [PROGRESS_M=0] [LANE_TAG=gl_diff]
#
# RUNS ON THE RPi5: the ORIGINAL game drives to the Osaki standstill (tools/lane/orig_inplay_state.sh, the state-driven driver) with the
# per-draw GL recorder (tools/gldraw_trace.c, built by tools/lane/gldt_deploy.sh) preloaded. Ring mode: the
# last GLDT_KEEP (6) in-play frames stay on disk when the driver ends the game after the screenshot.
# Pipe it through the shared mutex + heavy slot (never run the original any other way):
#
#   tools/lane/rpi5_orig.sh tools/lane/orig_gldt_inplay.sh RUNTAG
#   scp -r <user>@<lan-host-1>:impl_lane/gl_diff/out/orig_RUNTAG <dest>
#   scp <user>@<lan-host-1>:inplay_runs/RUNTAG/orig_RUNTAG.png <dest>
#
# Output: ~/impl_lane/LANE_TAG/out/orig_RUNTAG/{frames.log,uploads.log,shaders/,fr_N.jsonl,geo_N.bin}
set -u
RUNTAG=${1:-gld0}
PROG=${2:-0}
LANE=${3:-gl_diff}
BASE=$HOME/impl_lane/$LANE
OUT=$BASE/out/orig_$RUNTAG
[ -f "$BASE/gldt.so" ] && [ -f "$BASE/orig_inplay_state.sh" ] || { echo "run tools/lane/gldt_deploy.sh $LANE first" >&2; exit 3; }
# The capture driver refuses to start next to another `dgf` (it never touches other people's processes). A previous
# original run of another agent can still be shutting down when this job gets the lock, so wait for it (max 20 min).
for i in $(seq 1 120); do pgrep -x dgf >/dev/null || break; [ $i = 1 ] && echo "waiting for another original dgf ($(pgrep -x dgf | head -1)) to exit"; sleep 10; done
rm -rf "$OUT"; mkdir -p "$OUT"
# the state-driven driver (tools/lane/orig_inplay_state.sh) preloads GLDT_SO into the game only
export GLDT_SO=$BASE/gldt.so GLDT_OUT=$OUT GLDT_KEEP=${GLDT_KEEP:-6} GLDT_MINDRAWS=${GLDT_MINDRAWS:-100}
bash "$BASE/orig_inplay_state.sh" "$PROG" 0 "$RUNTAG"
rc=$?
echo "gldt output: $OUT (rc=$rc)"
ls -la "$OUT" | head -40
tail -4 "$OUT/frames.log" 2>/dev/null
exit $rc
