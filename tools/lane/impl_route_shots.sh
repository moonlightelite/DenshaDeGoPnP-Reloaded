#!/bin/bash
# impl_route_shots.sh TAG DEST LINE:ROW P1 [P2 ...]
#
# The implementation side of the route audit (local/research/route_audit_2026-10-21.md): one teleported standstill capture per marker
# position, through rpi5_ab.sh (one launch per position, one game at a time, 1280x720, DGF_FIXED_DT_MS=100).
#   TAG       lane tree built by rpi5_build.sh
#   DEST      local output directory (n_<p>.ppm + console logs; the PPMs are converted to PNG and removed)
#   LINE:ROW  the -autostart selector (0:1 = Yamanote diagram 01)
#   Pn        cumulative marker metres from the first departure, as logged by orig_route_multi.sh (captures.jsonl p_marker); "Pn@R" also pins
#             the cloud phase (DGF_SKY_ROTY=R radians, the original's BgRend()::roty from captures.jsonl "pre"."roty")
# The teleport recipe (route_reference_2026-10-19.md): DGF_TELEPORT chain = p + OFFSET (OFFSET 1237.05 on Yamanote 01: verified by the HUD stop
# distance and the far-scene patch grid at 497 / 2049 / 6000), progress = chain - 1301.0 (run frame), DGF_SHOT_AT_METERS = progress - 1.5,
# DGF_SHOT_SETTLE=60, -undead. A position of 0 or below is the departure itself (no teleport; swap 150, as the Osaki gate frame).
# Environment: OFFSET (1237.05), PROG_BASE (1301.0 = the run frame's start on Yamanote 01, evAbsStart 1300.82: progress = chain - PROG_BASE; on the other
# lines progress = chain - runStartAbs, the number "starts at X (NNNNm)" prints, and OFFSET = runStartAbs + the chain gap the teleport line shows), EXTRA (more env words for every configuration), GAME_EXTRA (more game args), KEEP_PPM=1,
# LANE=mac (default rpi5): the Mac lane (mac_ab.sh, 4 s per capture; the same frame as the RPi5 within MAE 0.5, see the audit note) for
# placement work and fast iteration; every number against the original is taken on the RPi5.
set -eu
[ $# -ge 4 ] || { sed -n 2,16p "$0"; exit 2; }
TAG=$1; DEST=$2; SEL=$3; shift 3
OFFSET=${OFFSET:-1237.05}
EXTRA=${EXTRA:-}
GAME_EXTRA=${GAME_EXTRA:-}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$DEST"
ARGS=()
for p in "$@"; do
    SKY=""
    case "$p" in *@*) SKY="DGF_SKY_ROTY=${p#*@}"; p=${p%%@*};; esac
    name=$(python3 -c "import sys; print('p%05d' % round(float(sys.argv[1]) * 10))" "$p")
    if python3 -c "import sys; sys.exit(0 if float(sys.argv[1]) <= 0 else 1)" "$p"; then
        ARGS+=("$name" "$SKY $EXTRA")
    else
        read -r CHAIN MARK <<<"$(python3 -c "import sys; c = float(sys.argv[1]) + float(sys.argv[2]); print('%.2f %.2f' % (c, c - float(sys.argv[3]) - 1.5))" "$p" "$OFFSET" "${PROG_BASE:-1301.0}")"
        ARGS+=("$name" "DGF_TELEPORT=$CHAIN DGF_SHOT_AT_METERS=$MARK DGF_SHOT_SETTLE=60 $SKY $EXTRA")
    fi
done
AB=rpi5_ab.sh
[ "${LANE:-rpi5}" = mac ] && AB=mac_ab.sh
GAME_ARGS="-autostart=$SEL -undead -debugdata $GAME_EXTRA" TIMEOUT_S=${TIMEOUT_S:-900} \
    "$HERE/$AB" "$TAG" "$DEST" 150 dgf "${ARGS[@]}"
python3 -I - "$DEST" <<'PY'
import glob, os, sys
from PIL import Image
for f in sorted(glob.glob(os.path.join(sys.argv[1], "p*.ppm"))):
    Image.open(f).save(f[:-4] + ".png")
    if os.environ.get("KEEP_PPM") != "1":
        os.remove(f)
PY
