#!/bin/bash
# start_scene_check.sh TAG OUTDIR [CASES]
#
# Regression check of the 3D scene at the START frame of the diagrams (the 2026-11-05 blank Yamanote row 2 start: the rain streak pass flooded
# the frame with its colour, HUD only). Each case L:R (= -autostart=L:R, line 0..3, list row 1..) is run on the RPi5 lane build TAG with
# rpi5_ab.sh (capture at swap 150), then tools/lane/start_scene_cmp.py reports per case the scene luma / uniformity (BLANK when the scene area
# is uniform) and, where an original start frame is present in ORIG_DIR (NAME.png, default /code/lane_wt/audit_scratch/orig_starts:
# yd2.png = Yamanote row 2 ... sc_L1R1.png = line 1 row 1), the HUD-masked scene MAE against it. A BLANK case or a MAE above MAE_MAX (default 14: the known residuals are Tokaido row 5 12.8, the standing taikou train at the platform, and Yamanote row 6 10.8) fails.
#
#   tools/lane/start_scene_check.sh rta /tmp/ssc                      # Yamanote rows 1-10 + Chuo 1, Osaka 1, Tokaido 1
#   tools/lane/start_scene_check.sh rta /tmp/ssc "0:2 2:3"
# CASES default: 0:1 .. 0:10 1:1 2:1 3:1 (each case waits for a lane run slot; the whole check takes a while on a loaded lane).
set -u
TAG=${1:?TAG}; OUT=${2:?OUTDIR}
CASES=${3:-"0:1 0:2 0:3 0:4 0:5 0:6 0:7 0:8 0:9 0:10 1:1 2:1 3:1"}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
mkdir -p "$OUT"
rm -f "$OUT/done.txt"
for c in $CASES; do
    L=${c%%:*}; R=${c##*:}
    ( cd "$ROOT" && GAME_ARGS="-autostart=$L:$R -debugdata" "$HERE/rpi5_ab.sh" "$TAG" "$OUT/s${L}_${R}" 150 dgf f "" > "$OUT/s${L}_${R}.log" 2>&1; echo "s${L}_${R} rc=$?" >> "$OUT/done.txt" ) &
done
wait
python3 -I "$HERE/start_scene_cmp.py" "$OUT" ${ORIG_DIR:+"$ORIG_DIR"}
