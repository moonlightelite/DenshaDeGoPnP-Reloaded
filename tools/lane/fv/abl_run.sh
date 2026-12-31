#!/bin/bash
# ablation runs: y01 with the ablation trees (frames at a subset of the y01 marks)
FV=/code/pc_assets/fv_work
MARKS=400,2662,5266,7870,12380,13079,16308,17906,21999
for T in ABLS ABLM ABLA; do
  N=abl_y01_$T
  [ -s $FV/win_runs/$N/$N.done ] && continue
  T0=$(date +%s)
  TMO=1800 $FV/scripts/win_hold.sh $N /code/lane_wt/nat/orig/y01_n1 -autostart=0:1 $T 22100 "$MARKS" > $FV/win_runs_$N.out 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/abl_run.log
  echo ok > $FV/win_runs/$N/$N.done
done
echo "ABL ALL DONE" >> $FV/abl_run.log
