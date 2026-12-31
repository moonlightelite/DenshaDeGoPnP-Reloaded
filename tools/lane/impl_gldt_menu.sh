#!/bin/bash
# impl_gldt_menu.sh TAG DEST NAME FROM TO ["ENV words"] ["GAME ARGS"]
#
# The IMPLEMENTATION side of the 2D draw-stream diff (tools/lane/draw_stream_diff_2d.py): one scripted menu / in-game flow on the RPi5 lane with the per-draw GL recorder
# (tools/gldraw_trace.c, tools/lane/gldt_deploy.sh TAG) recording the presented frames FROM .. TO-1, through rpi5_ab.sh (one game at a time, 1280x720, fixed step).
#   TAG   lane tree built by rpi5_build.sh (~/impl_lane/TAG/gldt.so must exist)     DEST   local directory; the capture lands in DEST/NAME/
#   FROM TO  swap numbers (the recorder's frame index = the swap index)
#   ENV words: the flow, e.g.  "DGF_KEYSCRIPT=300:Return DGF_AUTODRIVE=1"  or  "DGF_MENU_STEP=TopMenu:0"   (see tools/lane/README.md "x64 audit tools")
#   GAME ARGS: default "-debugdata"   (an in-game flow: "-autostart=3:1 -debugdata")
# GLDT_RANGES=a-b,c-d in the ENV words records several windows in one run (tools/gldraw_trace.c).  SHOTS=1: fetch the frames' PPMs too.
# Output: DEST/NAME/{frames.log, fr_N.jsonl, geo_N.bin, shot_N.ppm, shaders/, uploads.log}, DEST/NAME.ppm (the screenshot of swap TO-1) and NAME.console.log.
set -eu
[ $# -ge 5 ] || { sed -n 2,11p "$0"; exit 2; }
TAG=$1; DEST=$2; NAME=$3; FROM=$4; TO=$5
EXTRA=${6:-}
GARGS=${7:--debugdata}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG$NAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/NAME" >&2; exit 2;; esac
mkdir -p "$DEST"
RDIR=$HOME/impl_lane/$TAG/out/impl_$NAME
ssh "$RPI" "rm -rf $RDIR; mkdir -p $RDIR"
FRAME=$((TO - 1))
CFGENV="DGF_VBOUT=/nonexistent/vb LD_PRELOAD=$HOME/impl_lane/$TAG/gldt.so GLDT_OUT=$RDIR GLDT_FROM=$FROM GLDT_TO=$TO GLDT_SHOT=1 DGF_SHOT_AT_MENU=1 $EXTRA"
GAME_ARGS=$GARGS TIMEOUT_S=${TIMEOUT_S:-900} "$HERE/rpi5_ab.sh" "$TAG" "$DEST" "$FRAME" dgf "$NAME" "$CFGENV"
rm -rf "$DEST/$NAME"
mkdir -p "$DEST/$NAME"
# the PPMs of the recorded frames are 2.7 MB each: SHOTS=1 fetches them all, otherwise they stay on the RPi5 in $RDIR (KEEP_REMOTE=1) for tools/lane/fetch_shots.sh
EXCL="--exclude=./tex"
[ "${TEX:-0}" = 1 ] && EXCL=""      # TEX=1 (with GLDT_TEXDUMP=1 in the ENV words): fetch the decoded texture payloads too (tools/lane/dsd_tex.py)
[ "${SHOTS:-0}" = 1 ] || EXCL="$EXCL --exclude=shot_*.ppm"
ssh "$RPI" "cd $RDIR && tar cf - $EXCL ." | tar xf - -C "$DEST/$NAME"
[ "${KEEP_REMOTE:-0}" = 1 ] || ssh "$RPI" "rm -rf $RDIR"
ls "$DEST/$NAME" | head -8
