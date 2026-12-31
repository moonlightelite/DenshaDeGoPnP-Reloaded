#!/bin/bash
# run_osk.sh TREE
# The Osaka autodrive scenario (diagram 3 row 3, "Osaka 33"; DGF_AUTODRIVE) on the Windows tree $WIN_ROOT\fx\trees\TREE\Data (TREE=ARM: the lane's ARM Data) with exe dgf_fx.exe:
# frames every 1200 swaps from 600 to 13800, [nat] / [arrive] console lines; result $FX/win_runs/osk_TREE/.  Environment: see win_fx.sh.
HERE=$(cd "$(dirname "$0")" && pwd)
FXW=${FX:?}; R=${WIN_ROOT:?}
T=$1
MARKS=$(python3 -c "print(','.join(str(x) for x in range(600,15000,1200)))")
if [ "$T" = ARM ]; then DATA="$R\\Data"; else DATA="$R\\fx\\trees\\$T\\Data"; fi
N=osk_$T
[ -s "$FXW/win_runs/$N/$N.done" ] && { echo "$N done"; exit 0; }
mkdir -p "$FXW/win_runs/$N"
T0=$(date +%s)
"$HERE/win_fx.sh" "$N" dgf_fx.exe "DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_START_TRACE=1 DGF_AUTODRIVE=1 DGF_ARRIVE_DBG=1 DGF_EXIT_AFTER=15000 DGF_SHOT_SWAPS=%FX_OUT%\\${N}_d:$MARKS" "$DATA -autostart=2:3 -undead -debugdata" "$FXW/win_runs/$N" 3000 > "$FXW/logs/run_$N.out" 2>&1
echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 "$FXW/logs/run_$N.out") $(tail -1 "$FXW/logs/run_$N.out")" | tee -a "$FXW/logs/runs.log"
grep -q "^done: 0" "$FXW/logs/run_$N.out" && echo ok > "$FXW/win_runs/$N/$N.done"
