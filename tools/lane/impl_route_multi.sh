#!/bin/bash
# impl_route_multi.sh TAG DEST LINE:ROW M1,M2,... [ENV=VAL ...]
#
# The implementation side of the Tokaido / Osaka route audit for the MOVING positions: ONE autodriven run (DGF_AUTODRIVE: the attract AI, the other trains
# spawn and run as in a played run) that stops the sim at every listed run distance and writes the frame of that frozen state
# (DGF_SHOT_MULTI / DGF_SHOT_MULTI_DIR=@shot, gl_renderer.h): DEST/m<metres>.ppm -> .png. The metres are the cumulative train.runDist = the audit's marker
# metres (orig_route_multi.sh p_marker). The run ends 8 m after the last position (DGF_SHOT_AT_METERS final shot, kept as DEST/multi.png).
#   TAG       lane tree built by rpi5_build.sh      LINE:ROW  the -autostart selector (3:1 = Tokaido diagram 44)
# Environment: ROTYS (comma list of cloud phases, one per mark: DGF_SKY_ROTY_MULTI), SWAYS (x,y of the cab sway per mark: DGF_SWAY_MULTI), GAME_EXTRA (more game args), TIMEOUT_S (2400), LANE=win (the Windows PC, EXE=tko_dgf.exe: low-pass comparisons only).
set -eu
[ $# -ge 4 ] || { sed -n 2,12p "$0"; exit 2; }
TAG=$1; DEST=$2; SEL=$3; MARKS=$4; shift 4
HERE=$(cd "$(dirname "$0")" && pwd)
LAST=$(python3 -c "import sys; print('%.2f' % (max(float(x) for x in sys.argv[1].split(',')) + 8.0))" "$MARKS")
mkdir -p "$DEST"
WORDS="DGF_AUTODRIVE=1 DGF_SHOT_MULTI=$MARKS DGF_SHOT_MULTI_DIR=@shot DGF_SHOT_AT_METERS=$LAST DGF_SHOT_SETTLE=1 ${ROTYS:+DGF_SKY_ROTY_MULTI=$ROTYS} ${SWAYS:+DGF_SWAY_MULTI=$SWAYS} ${TRAINPINS:+DGF_TRAIN_PIN_MULTI=$TRAINPINS} $*"
if [ "${LANE:-rpi5}" = win ]; then
    BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_SHOT=%TKO_OUT%\\\\multi.ppm"
    "$HERE/win_tko.sh" multi "${EXE:-tko_dgf.exe}" "$BASE $WORDS" "-autostart=$SEL -undead -debugdata ${GAME_EXTRA:-}" "$DEST" "${TIMEOUT_S:-1200}"
else
    GAME_ARGS="-autostart=$SEL -undead -debugdata ${GAME_EXTRA:-}" TIMEOUT_S=${TIMEOUT_S:-2400} "$HERE/rpi5_ab.sh" "$TAG" "$DEST" 150 dgf multi "$WORDS"
fi
python3 -I - "$DEST" <<'PY'
import glob, os, sys
from PIL import Image
for f in sorted(glob.glob(os.path.join(sys.argv[1], "*.ppm"))):
    Image.open(f).save(f[:-4] + ".png")
    os.remove(f)
PY
ls "$DEST"
