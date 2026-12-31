#!/bin/bash
# scan_offsets.sh TAG DEST LINE:ROW P OFFSET... : Mac-lane captures of ONE position at several teleport offsets (the placement fit of the route audit).
#   Names: dp0.050 = chain + 0.050 m, dm0.025 = chain - 0.025 m (fit_offset.py reads them). The PPMs are converted to PNG and removed.
#   OFFSETS are signed metres, e.g. -0.1 -0.05 0 0.05 0.1. Environment: OFFSET (nominal chain = P + OFFSET, default 1237.05), EXTRA (env words).
set -eu
[ $# -ge 5 ] || { sed -n 2,6p "$0"; exit 2; }
TAG=$1; DEST=$2; SEL=$3; P=$4; shift 4
OFFSET=${OFFSET:-1237.05}
EXTRA=${EXTRA:-}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$DEST"
ARGS=()
for d in "$@"; do
    name=$(python3 -c "import sys; d = float(sys.argv[1]); print(('dp' if d >= 0 else 'dm') + '%.3f' % abs(d))" "$d")
    read -r CHAIN MARK <<<"$(python3 -c "import sys; c = float(sys.argv[1]) + float(sys.argv[2]) + float(sys.argv[3]); print('%.3f %.3f' % (c, c - float(sys.argv[4]) - 1.5))" "$P" "$OFFSET" "$d" "${PROG_BASE:-1301.0}")"
    ARGS+=("$name" "DGF_TELEPORT=$CHAIN DGF_SHOT_AT_METERS=$MARK DGF_SHOT_SETTLE=60 $EXTRA")
done
GAME_ARGS="-autostart=$SEL -undead -debugdata" "$HERE/mac_ab.sh" "$TAG" "$DEST" 150 dgf "${ARGS[@]}" > "$DEST/scan.log" 2>&1
python3 -I - "$DEST" <<'PY'
import glob, os, sys
from PIL import Image
for f in sorted(glob.glob(os.path.join(sys.argv[1], "d*.ppm"))):
    Image.open(f).save(f[:-4] + ".png")
    os.remove(f)
PY
