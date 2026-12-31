#!/bin/bash
# scn_hy.sh TREE [scenario ...]
# The early-frame scenarios of the older HY check (osaki_matched, start0..3, move0..3: a few hundred swaps into a run, fixed step 100 ms / 16 ms with fast forward) with exe dgf_fx.exe on the tree
# $WIN_ROOT\fx\trees\TREE\Data (TREE=ARM: the lane's ARM Data); frames to $FX/win_runs/hy_TREE/<scenario>*.ppm.  Environment: see win_fx.sh.
HERE=$(cd "$(dirname "$0")" && pwd)
FXW=${FX:?}; R=${WIN_ROOT:?}
T=$1; shift
SCEN=("$@"); [ ${#SCEN[@]} -gt 0 ] || SCEN=(osaki_matched start0 start1 start2 start3 move0 move1 move2 move3)
if [ "$T" = ARM ]; then DATA="$R\\Data"; else DATA="$R\\fx\\trees\\$T\\Data"; fi
BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1"
OUT=$FXW/win_runs/hy_$T
mkdir -p "$OUT"
for sc in "${SCEN[@]}"; do
  N=hy_${T}_$sc
  D='%FX_OUT%'"\\${N}_d"
  case "$sc" in
    osaki_matched) GA="$DATA -autostart=0:1 -debugdata"
      ENVW="$BASE DGF_SHOT=%FX_OUT%\\$N.ppm DGF_NO_AUTODECIDE=1 DGF_KEYSCRIPT=F146:enter:6 DGF_FIXED_DT_MS=16 DGF_FIXED_DT_FAST=100:124,100:200-262 DGF_START_TRACE=1 DGF_HUD_STATE=life=90 DGF_HUD_STATE_INTRO=1 DGF_EXIT_AFTER=347 DGF_SHOT_SWAPS=$D:334"; TMO=900;;
    start[0-3]) L=${sc#start}; GA="$DATA -autostart=$L:1 -debugdata"; ENVW="$BASE DGF_SHOT=%FX_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=150 DGF_EXIT_AFTER=152"; TMO=600;;
    move[0-3]) L=${sc#move}; GA="$DATA -autostart=$L:1 -undead -debugdata"
      ENVW="$BASE DGF_SHOT=%FX_OUT%\\$N.ppm DGF_SHOT_AT_FRAME=500 DGF_AUTODRIVE=1 DGF_KEYSCRIPT=200:x:30 DGF_SHOT_SWAPS=$D:150,330 DGF_EXIT_AFTER=900"; TMO=1200;;
    *) echo "unknown scenario $sc"; continue;;
  esac
  "$HERE/win_fx.sh" "$N" dgf_fx.exe "$ENVW" "$GA" "$OUT/_w_$sc" "$TMO" > "$FXW/logs/$N.out" 2>&1
  [ -s "$OUT/_w_$sc/$N.ppm" ] && mv -f "$OUT/_w_$sc/$N.ppm" "$OUT/$sc.ppm"
  for f in "$OUT/_w_$sc/${N}_d/"*.ppm; do [ -e "$f" ] && mv -f "$f" "$OUT/${sc}_s$(basename "$f" .ppm | sed 's/sw_0*//').ppm"; done
  echo "$N: $(head -1 "$FXW/logs/$N.out") $(ls "$OUT/$sc"*.ppm 2>/dev/null | wc -l) frames"
done
echo "HY SCN $T DONE"
