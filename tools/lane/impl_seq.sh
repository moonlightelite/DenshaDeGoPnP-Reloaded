#!/bin/bash
# impl_seq.sh TAG DEST NAME LASTSWAP "ENV words" ["GAME ARGS"]
#
# The IMPLEMENTATION side of the sequence capture (tools/lane/orig_gldt_seq.sh, dsd2d_seq.py): one scripted flow on the RPi5 lane with the per-draw GL recorder (tools/gldraw_trace.c,
# tools/lane/gldt_deploy.sh TAG) armed by the port itself at the sequence frames DGF_GLARM_F=a-b:step,.. (main.cpp: sim frame f of the departure intro / live run; tools/lane/seq_ranges.py
# makes the list from the original's stops.jsonl), through rpi5_ab.sh (one game at a time, 1280x720, fixed step). The console log (DGF_START_TRACE=1: `[start]` / `[seq]` lines with swap=)
# is the f -> swap table for tools/lane/seq_pair.py.
#   TAG  lane tree built by rpi5_build.sh (~/impl_lane/TAG/gldt.so must exist)   DEST  local directory; the capture lands in DEST/NAME/ (+ NAME.console.log)
#   LASTSWAP  the swap at which rpi5_ab.sh takes its final screenshot and ends the run (>= the last recorded frame's swap + 3)
#   ENV words: e.g. "DGF_NO_AUTODECIDE=1 DGF_START_TRACE=1 DGF_FIXED_DT_MS=17 DGF_KEYSCRIPT=S402:enter:6 DGF_GLARM_F=2-54:3,56-110"
# Output: DEST/NAME/{frames.log, fr_N.jsonl, geo_N.bin, shot_N.ppm (SHOTS=1), shaders/, uploads.log}, DEST/NAME.console.log
set -eu
[ $# -ge 5 ] || { sed -n 2,14p "$0"; exit 2; }
TAG=$1; DEST=$2; NAME=$3; LAST=$4; EXTRA=$5
GARGS=${6:--autostart=0:1 -debugdata}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG$NAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/NAME" >&2; exit 2;; esac
mkdir -p "$DEST"
RDIR=$HOME/impl_lane/$TAG/out/impl_$NAME
ssh "$RPI" "rm -rf $RDIR; mkdir -p $RDIR"
CFGENV="DGF_VBOUT=/nonexistent/vb LD_PRELOAD=$HOME/impl_lane/$TAG/gldt.so GLDT_OUT=$RDIR GLDT_ARM=$RDIR/arm GLDT_FROM=0 GLDT_TO=100000000 GLDT_SHOT=1 DGF_FIXED_DT_MS=17 $EXTRA"
GAME_ARGS=$GARGS TIMEOUT_S=${TIMEOUT_S:-1800} "$HERE/rpi5_ab.sh" "$TAG" "$DEST" "$LAST" dgf "$NAME" "$CFGENV"
# rpi5_ab.sh does not always bring the console log back: fetch it from the lane's newest output dir of this NAME
LOGSRC=$(ssh "$RPI" "ls -dt ~/impl_lane/out/ab_*/$NAME.console.log 2>/dev/null | head -1")
[ -n "$LOGSRC" ] && scp -q "$RPI:$LOGSRC" "$DEST/" || true
rm -rf "$DEST/$NAME"
mkdir -p "$DEST/$NAME"
EXCL="--exclude=./tex --exclude=./arm"
[ "${SHOTS:-0}" = 1 ] || EXCL="$EXCL --exclude=shot_*.ppm"
ssh "$RPI" "cd $RDIR && tar cf - $EXCL ." | tar xf - -C "$DEST/$NAME"
[ "${KEEP_REMOTE:-0}" = 1 ] || ssh "$RPI" "rm -rf $RDIR"
ls "$DEST/$NAME" | head -6
