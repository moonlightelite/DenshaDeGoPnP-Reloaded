#!/bin/bash
# rpi_scn.sh TAG NAME "ENV words" "GAME ARGS" LASTSWAP
#
# The same scripted scenario on the RPi5 (the 32-bit reference) through rpi5_ab.sh: DGF_SHOT_SWAPS=$HOME/impl_lane/out/x64sw_NAME:<marks>
# in the ENV words writes one PPM per mark into that directory (created here, copied to $OUTROOT/NAME, default ./scn_rpi); LASTSWAP is the
# final mark (rpi5_ab waits for the DGF_SHOT capture at that swap; menu captures need DGF_SHOT_AT_MENU, added here). The key script / menu
# step / autodrive words are the same as for mac_scn.sh, so the two sets of PPMs line up frame for frame (tools/lane/frame_dir_cmp.py).
set -u
[ $# -ge 5 ] || { sed -n 2,9p "$0"; exit 2; }
TAG=$1; NAME=$2; ENVW=$3; GARGS=$4; LAST=$5
HERE=$(cd "$(dirname "$0")" && pwd)
RPI=${RPI:-<user>@<lan-host-1>}
OUTROOT=${OUTROOT:-$PWD/scn_rpi}
mkdir -p "$OUTROOT/$NAME"
ssh "$RPI" "rm -rf ~/impl_lane/out/x64sw_$NAME; mkdir -p ~/impl_lane/out/x64sw_$NAME"
GAME_ARGS="$GARGS" "$HERE/rpi5_ab.sh" "$TAG" "$OUTROOT/$NAME" "$LAST" dgf "$NAME" "$ENVW DGF_SHOT_AT_MENU=1" 2>&1 | grep -E "RESULT|FAIL|status" | head -5
scp -q -r "$RPI:impl_lane/out/x64sw_$NAME/." "$OUTROOT/$NAME/" 2>/dev/null
ls "$OUTROOT/$NAME" | head -40
