#!/bin/bash
# matched_phase_ab.sh TAG OUTDIR NAME1 "ENVEXTRA1" [NAME2 "ENVEXTRA2" ...]
#
# The gate's matched-phase Osaki step ($HOME/agent_data/win_build/gate.sh: key F146, life 90, swap 334, the frame orig_p0.png is the reference of) for several configurations in ONE slot hold of rpi5_ab.sh.
# Each configuration NAME gets its own shot directory on the RPi5 and its frame OUTDIR/NAME_m334.ppm; DGF_OKI_KEYLOG is set to a per-configuration file that is fetched as OUTDIR/NAME_keylog.txt
# (tools/lane/oki_order_cmp.py reads it; KEYLOG=0 in the environment turns the log off). Measure a frame with tools/lane/frame_px_list.py FRAME [--list].
#   tools/lane/matched_phase_ab.sh scl6 /code/lane_wt/scl/m6 def "" legacy "DGF_OKI_ORDER_LEGACY=1" leq "DGF_GL_DEPTH_LEQUAL=1"
set -u
[ $# -ge 4 ] || { sed -n 2,12p "$0"; exit 2; }
TAG=$1; OUT=$2; shift 2
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
RPI=${RPI:-<user>@<lan-host-1>}
BASE="DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F146:enter:6 DGF_FIXED_DT_MS=16 DGF_FIXED_DT_FAST=100:124,100:200-262 DGF_START_TRACE=1 DGF_HUD_STATE=life=90 DGF_HUD_STATE_INTRO=1 DGF_EXIT_AFTER=347"
mkdir -p "$OUT"
ARGS=()
NAMES=()
while [ $# -ge 2 ]; do
  n=$1; e=$2; shift 2
  MR=$HOME/impl_lane/out/mpab_${TAG}_$n
  ssh -o BatchMode=yes $RPI "rm -rf $MR; mkdir -p $MR"
  KL="DGF_OKI_KEYLOG=$MR/keylog.txt"
  [ "${KEYLOG:-1}" = 0 ] && KL=""   # KEYLOG=0: no key log (the log writes 40 .. 70 MB per configuration; the gate runs without it)
  ARGS+=("$n" "$BASE DGF_SHOT_SWAPS=$MR:334 $KL $e")
  NAMES+=("$n")
done
cd "$REPO"
GAME_ARGS="-autostart=0:1 -debugdata" tools/lane/rpi5_ab.sh "$TAG" "$OUT/ab" 346 dgf "${ARGS[@]}" > "$OUT/ab.log" 2>&1
for n in "${NAMES[@]}"; do
  MR=$HOME/impl_lane/out/mpab_${TAG}_$n
  scp -q "$RPI:$MR/sw_00334.ppm" "$OUT/${n}_m334.ppm" 2>/dev/null
  scp -q "$RPI:$MR/keylog.txt" "$OUT/${n}_keylog.txt" 2>/dev/null
  echo "$n: $(md5sum "$OUT/${n}_m334.ppm" | cut -d' ' -f1) $(python3 -I "$HERE/frame_px_list.py" "$OUT/${n}_m334.ppm" 2>&1 | tail -1)"
done
