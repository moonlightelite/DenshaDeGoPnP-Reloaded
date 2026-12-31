#!/bin/bash
# impl_gldt_run.sh TAG DEST NAME LINE:ROW [FRAME=150] [ENV words ...]
#
# The IMPLEMENTATION side of the draw-stream diff (tools/lane/draw_stream_diff.py): one standstill start of a diagram on the RPi5 lane with the per-draw
# GL recorder preloaded (tools/gldraw_trace.c, built by tools/lane/gldt_deploy.sh TAG), through rpi5_ab.sh (one game at a time, 1280x720, fixed step).
#   TAG       lane tree built by rpi5_build.sh (the recorder ~/impl_lane/TAG/gldt.so must exist: gldt_deploy.sh TAG)
#   DEST      local directory; the capture lands in DEST/NAME/ (frames.log, fr_N.jsonl, geo_N.bin, shot_N.ppm, shaders/, uploads.log) next to NAME.ppm
#   NAME      run name (letters, digits, _ . -)
#   LINE:ROW  the -autostart selector (0:1 = Yamanote diagram 01, 1:1 = Chuo 13, 3:1 = Tokaido 44, 2:2 = Osaka 32; the selector is LINE:ROW as the original is driven, ROW = Down presses: 1:13 starts another, reverse Chuo diagram)
#   FRAME     the swap whose screenshot is taken (default 150); the recorder keeps FRAME-1 .. FRAME+1 (GLDT_FROM/GLDT_TO)
#   TEXDUMP=1 (environment): also dump the texture payloads the frame binds (GLDT_TEXDUMP=1; DEST/NAME/tex/<token>.bin) for tools/lane/dsd_tex.py
#   further words are environment words of the game (e.g. DGF_SKY_ROTY=2.94, DGF_TRAINLIGHT_FLAT=1)
# Output frame numbers: the recorder's frame index is the swap index; the screenshot NAME.ppm is the frame FRAME.
set -eu
[ $# -ge 4 ] || { sed -n 2,13p "$0"; exit 2; }
TAG=$1; DEST=$2; NAME=$3; SEL=$4; shift 4
FRAME=150
if [ $# -ge 1 ] && [[ "$1" =~ ^[0-9]+$ ]]; then FRAME=$1; shift; fi
EXTRA="$*"
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG$NAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/NAME" >&2; exit 2;; esac
mkdir -p "$DEST"
RDIR=$HOME/impl_lane/$TAG/out/impl_$NAME
ssh "$RPI" "rm -rf $RDIR; mkdir -p $RDIR"
FROM=$((FRAME - 1)); TO=$((FRAME + 2))
# DGF_VBOUT: never leave vertex dumps in the shared /tmp
GLDT_TEXDUMP_WORD=""
[ "${TEXDUMP:-0}" = 1 ] && GLDT_TEXDUMP_WORD="GLDT_TEXDUMP=1"
CFGENV="$GLDT_TEXDUMP_WORD DGF_DRAWLABEL=$RDIR/labels.txt DGF_AUTOSTART_SEL=$SEL DGF_VBOUT=/nonexistent/vb LD_PRELOAD=$HOME/impl_lane/$TAG/gldt.so GLDT_OUT=$RDIR GLDT_FROM=$FROM GLDT_TO=$TO GLDT_SHOT=1 $EXTRA"
GAME_ARGS=${GAME_ARGS:--autostart=${SEL} -debugdata} TIMEOUT_S=${TIMEOUT_S:-900} \
    "$HERE/rpi5_ab.sh" "$TAG" "$DEST" "$FRAME" dgf "$NAME" "$CFGENV"
rm -rf "$DEST/$NAME"
mkdir -p "$DEST/$NAME"
# everything but the texture dumps (the implementation's decoded atlases are hundreds of MB: only the ones the recorded frame binds are fetched)
ssh "$RPI" "cd $RDIR && tar cf - --exclude=./tex ." | tar xf - -C "$DEST/$NAME"
if [ "${TEXDUMP:-0}" = 1 ]; then
    mkdir -p "$DEST/$NAME/tex"
    python3 -I - "$DEST/$NAME" "$FRAME" <<'PY' | ssh "$RPI" "cd $RDIR/tex && tar cf - -T -" | tar xf - -C "$DEST/$NAME/tex"
import json, os, sys
d, fr = sys.argv[1], sys.argv[2]
toks = set()
for line in open(os.path.join(d, "fr_%s.jsonl" % fr)):
    if '"k":"draw"' in line:
        for t in json.loads(line)["tex"]:
            toks.add(t["tok"] + ".bin")
print("\n".join(sorted(toks)))
PY
fi
ls "$DEST/$NAME" | head -30
