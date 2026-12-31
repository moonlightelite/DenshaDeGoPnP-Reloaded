#!/bin/bash
# ABLA (pack tree + all ARM rebuilt archives) on Chuo 13 (all marks) and Tokaido 44 (the first marks): is everything that differs from the ARM render in the archives?
FV=/code/pc_assets/fv_work
N=abl_c13_ABLA
if [ ! -s $FV/win_runs/$N/$N.done ]; then
  mkdir -p $FV/win_runs/$N
  M=$(python3 /code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets/hold_marks.py $FV/win_runs/p1_c13_ARM/p1_c13_ARM.console.txt --plan /code/lane_wt/shimaudit/runs/r1/plan/plan.json 2>/dev/null | sed 's/^MARKS=//')
  TMO=1800 $FV/scripts/win_hold.sh $N /code/lane_wt/shimaudit/runs/r1 -autostart=1:1 ABLA 19500 "$M" > $FV/win_runs_$N.out 2>&1
  echo "$N wall: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/abla_more.log
  echo ok > $FV/win_runs/$N/$N.done
fi
N=abl_t44_ABLA
if [ ! -s $FV/win_runs/$N/$N.done ]; then
  mkdir -p $FV/win_runs/$N
  TMO=1800 $FV/scripts/win_hold.sh $N /code/lane_wt/nat/orig/t44_n1 -autostart=3:1 ABLA 8100 "400,2090,2692,5067,8044" > $FV/win_runs_$N.out 2>&1
  echo "$N wall: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/abla_more.log
  echo ok > $FV/win_runs/$N/$N.done
fi
echo "ABLA MORE DONE" >> $FV/abla_more.log
