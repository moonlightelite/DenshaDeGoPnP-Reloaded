#!/bin/bash
# impl_result_shots.sh TAG DEST "MENU_STEP" "SWAPS" [EXTRA_ENV...]
#
# Run the IMPLEMENTATION on the RPi5 lane (build it first: tools/lane/rpi5_build.sh TAG WORKTREE dgf) with the Get Credit result
# screen seeded like menu_topneeds after a run, and capture the frames at the listed swap numbers:
#   tools/lane/impl_result_shots.sh result1 /tmp/res_B "Result:Run:11:1234567:0:0:0" 1,24,60,110,160,200
#   MENU_STEP: "Result:No:STATIONS:SCORE" (the game-over No path) or "Result:Run:STATIONS:SCORE:RETRIES:DAMAGE:SECRET"
#   SWAPS:     comma-separated swap numbers; one swap = one menu frame, and swap n shows the frame in which the result
#              counter cnt == n (DGF_RESULT_DBG prints the counters per swap, see the [rframe] lines of the console log).
# Outputs in DEST: sw_NNNNN.ppm per mark, impl.console.log (with the [rframe] counter lines). Fixed step (DGF_FIXED_DT_MS=100) as the gate.
# Extra words (VAR=VAL) go to the game, e.g. DGF_RESULT_CREDITS=2500 (the credits held when the screen starts).
set -eu
[ $# -ge 4 ] || { sed -n 2,14p "$0"; exit 2; }
TAG=$1; DEST=$2; STEP=$3; SWAPS=$4; shift 4
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
RDIR=$HOME/impl_lane/out/shots_$TAG
LAST=${SWAPS##*,}
mkdir -p "$DEST"
ssh "$RPI" "rm -rf $RDIR; mkdir -p $RDIR"
GAME_ARGS="-debugdata" "$HERE/rpi5_ab.sh" "$TAG" "$DEST" $((LAST + 2)) dgf impl \
    "DGF_MENU_STEP=$STEP DGF_RESULT_DBG=1 DGF_SHOT_SWAPS=$RDIR:$SWAPS $*"
scp -q "$RPI:$RDIR/*.ppm" "$DEST/" 2>/dev/null || true
cp -f "$DEST/impl.console.log" "$DEST/impl.console.log.keep" 2>/dev/null || true
echo "captures in $DEST:"; ls "$DEST" | head -40
