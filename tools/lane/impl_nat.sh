#!/bin/bash
# impl_nat.sh TAG DEST NAME LASTSWAP LEVER.txt "ENV words" ["GAME ARGS"]
#
# The IMPLEMENTATION side of the natural-drive census (tools/lane/orig_nat_census.sh, tools/lane/nat_pair.py, census_diff.py): ONE natural run of the port on the RPi5 lane
# (tools/lane/rpi5_ab.sh: one game at a time, 1280x720, fixed step 16 ms) with
#   * the original's lever log replayed tick by tick (DGF_LEVER_REPLAY=<table>, made by tools/lane/nat_lever_table.py from the original's timeline.csv) and the original's Returns at the
#     original's ticks (DGF_KEYSCRIPT in ENV words, F<n> = sim frames of the sequence),
#   * the GL recorder of the nat lane (~/nat_lane/gldt_nat.so, tools/lane/nat_deploy.sh) armed by the port itself at the sequence frames DGF_GLARM_F (ENV words) and, with DGF_GLSKIP, with
#     the draws of every other frame swallowed (GLDT_SKIP_LOG=1) except DGF_GLRASTER_F: the port runs at the speed of its simulation; ring frames are drawn for real,
#   * DGF_NAT_TRACE=1 DGF_START_TRACE=1: the per-frame `[nat]` / `[seq]` lines of the console log (f -> swap table, nat_pair.py).
#   TAG  lane tree built by rpi5_build.sh (build/dgf)   DEST  local directory   NAME  capture name (DEST/NAME/, DEST/NAME.console.log)
#   LASTSWAP  swap at which rpi5_ab.sh takes its final screenshot and ends the run   LEVER.txt  the lever table (or - for none)
#   ENV words e.g. "DGF_NO_AUTODECIDE=1 DGF_RAND_SHARED=52 DGF_CAB_ROLL=1 DGF_GLARM_F=100-110,5000-5040 DGF_GLRASTER_F=100-110 DGF_KEYSCRIPT=F405:enter:6"
# Output: DEST/NAME/{frames.log, fr_N.jsonl(.gz), geo_N.bin, shot_N.ppm, ...}, DEST/NAME.console.log
set -eu
[ $# -ge 6 ] || { sed -n 2,19p "$0"; exit 2; }
TAG=$1; DEST=$2; NAME=$3; LAST=$4; LEVER=$5; EXTRA=$6
GARGS=${7:--autostart=0:1 -debugdata}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG$NAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/NAME" >&2; exit 2;; esac
mkdir -p "$DEST"
RDIR=$HOME/impl_lane/$TAG/out/nat_$NAME
NATL=${NAT_LANE:-$HOME/nat_lane}   # the recorder .so directory on the RPi5 (tools/lane/nat_deploy.sh LANE_DIR; NAT_LANE=$HOME/nat_lane_cov for the coverage census lane)
ssh "$RPI" "rm -rf $RDIR; mkdir -p $RDIR"
LEVENV=""
if [ "$LEVER" != "-" ]; then
    scp -q "$LEVER" "$RPI:impl_lane/$TAG/out/nat_$NAME.lever.txt"
    LEVENV="DGF_LEVER_REPLAY=$HOME/impl_lane/$TAG/out/nat_$NAME.lever.txt"
fi
CFGENV="DGF_VBOUT=/nonexistent/vb LD_PRELOAD=$NATL/gldt_nat.so GLDT_OUT=$RDIR GLDT_ARM=$RDIR/arm GLDT_SKIP=$RDIR/skip GLDT_SKIP_LOG=1 GLDT_FROM=0 GLDT_TO=1000000000 GLDT_SHOT=1 GLDT_MINDRAWS=1 DGF_GLSKIP=$RDIR/skip DGF_DRAWLABEL=$RDIR/labels.txt DGF_FIXED_DT_MS=16 DGF_NAT_TRACE=1 DGF_START_TRACE=1 $LEVENV $EXTRA"
GAME_ARGS=$GARGS TIMEOUT_S=${TIMEOUT_S:-3000} "$HERE/rpi5_ab.sh" "$TAG" "$DEST" "$LAST" dgf "$NAME" "$CFGENV"
LOGSRC=$(ssh "$RPI" "ls -dt ~/impl_lane/out/ab_*/$NAME.console.log 2>/dev/null | head -1")
[ -n "$LOGSRC" ] && scp -q "$RPI:$LOGSRC" "$DEST/" || true
rm -rf "$DEST/$NAME"
mkdir -p "$DEST/$NAME"
EXCL="--exclude=./tex --exclude=./arm --exclude=./skip"
[ "${SHOTS:-1}" = 1 ] || EXCL="$EXCL --exclude=shot_*.ppm"
ssh "$RPI" "cd $RDIR && nice -n 10 gzip -1 -f fr_*.jsonl 2>/dev/null; tar cf - $EXCL ." | tar xf - -C "$DEST/$NAME"
[ "${KEEP_REMOTE:-0}" = 1 ] || ssh "$RPI" "rm -rf $RDIR ~/impl_lane/$TAG/out/nat_$NAME.lever.txt"
ls "$DEST/$NAME" | head -6
