#!/bin/bash
# impl_camlog.sh TAG NAME DEST "ENV words" ["GAME ARGS"]
#
# Run the implementation on the RPi5 lane (through rpi5_ab.sh: one slot, own Xvfb) with DGF_CAMLOG (src/render/cam_log.h) and copy the camera
# log to DEST/NAME.camlog (and the console log to DEST/NAME.console.log). The run ends when the game exits (put DGF_EXIT_AFTER=<loops> in the ENV
# words) or at the capture swap FRAME (CAP_FRAME, default 99999999 = never).
#   tools/lane/impl_camlog.sh camjerk /tmp/cj legacy "DGF_FIXED_DT_MS=16 DGF_AUTODRIVE=1 DGF_EXIT_AFTER=9000 DGF_CAM_LEGACY_LOOK=1"
# The default pacing of rpi5_ab.sh is DGF_FIXED_DT_MS=100 (6/6/6/7 sim frames per loop); the words here override it.
set -eu
[ $# -ge 4 ] || { sed -n 2,9p "$0"; exit 2; }
TAG=$1; NAME=$2; DEST=$3; ENVW=$4; GARGS=${5:--autostart=0:1 -debugdata}
HERE=$(cd "$(dirname "$0")" && pwd)
RPI=${RPI:-<user>@<lan-host-1>}
mkdir -p "$DEST"
REMOTE_LOG=$HOME/impl_lane/out/camlog_${TAG}_$NAME.txt
ssh "$RPI" "rm -f $REMOTE_LOG"
GAME_ARGS="$GARGS" "$HERE/rpi5_ab.sh" "$TAG" "$DEST" "${CAP_FRAME:-99999999}" dgf "$NAME" "DGF_CAMLOG=$REMOTE_LOG $ENVW" 2>&1 | grep -E "RESULT|FAIL|status" | head -5
scp -q "$RPI:$REMOTE_LOG" "$DEST/$NAME.camlog"
ssh "$RPI" "rm -f $REMOTE_LOG"
ls -la "$DEST/$NAME.camlog"
