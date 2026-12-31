#!/bin/bash
# Osaka (diagram 3 = row 3: "Osaka 33") autodrive scenario on both trees: frames every 1200 swaps, [nat] / [arrive] console lines (station stops, legs)
FV=/code/pc_assets/fv_work
H=$HOME/agent_data/win_build/h.sh
MARKS=$(python3 -c "print(','.join(str(x) for x in range(600,15000,1200)))")
for T in ARM PACK; do
  N=osk_auto_$T
  [ -s $FV/win_runs/$N/$N.done ] && continue
  if [ "$T" = ARM ]; then DATA='C:\Users\<user>\densha\Data'; else DATA="C:\\Users\\<user>\\densha\\fvtrees\\$T\\Data"; fi
  mkdir -p $FV/win_runs/$N
  T0=$(date +%s)
  $FV/scripts/win_fv.sh $N dgf_fv.exe "DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_START_TRACE=1 DGF_AUTODRIVE=1 DGF_ARRIVE_DBG=1 DGF_EXIT_AFTER=15000 DGF_SHOT_SWAPS=%FV_OUT%\\${N}_d:$MARKS" "$DATA -autostart=2:3 -undead -debugdata" $FV/win_runs/$N 3000 > $FV/win_runs_$N.out 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/osk_auto.log
  echo ok > $FV/win_runs/$N/$N.done
done
echo "OSK ALL DONE" >> $FV/osk_auto.log
