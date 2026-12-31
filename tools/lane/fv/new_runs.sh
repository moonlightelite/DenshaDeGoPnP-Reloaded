#!/bin/bash
# the rebuilt tree (NEW = pack dgf_exact_all_untex): its frames against the ARM frames of p2: y01 first (the roofs), then the other holds
FV=/code/pc_assets/fv_work
until [ -f $FV/newtree_pushed.flag ]; do sleep 20; done
# ablation by verdict: the pc-approximate scenery entries (verdict geometry) from the ARM Data
N=abl_y01_ABLP
if [ ! -s $FV/win_runs/$N/$N.done ]; then
  mkdir -p $FV/win_runs/$N
  TMO=1800 $FV/scripts/win_hold.sh $N /code/lane_wt/nat/orig/y01_n1 -autostart=0:1 ABLP 22100 "400,2662,5266,7870,12380,13079,16308,17906,21999" > $FV/win_runs_$N.out 2>&1
  echo "$N wall: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/new_runs.log
  echo ok > $FV/win_runs/$N/$N.done
fi
for h in y01; do
  case $h in
    y01) RUN=/code/lane_wt/nat/orig/y01_n1; AUTO=-autostart=0:1; EX=22700;;
    y06) RUN=/code/lane_wt/nat/orig/y06_n1; AUTO=-autostart=0:6; EX=19700;;
    c13) RUN=/code/lane_wt/shimaudit/runs/r1; AUTO=-autostart=1:1; EX=19500;;
    t44) RUN=/code/lane_wt/nat/orig/t44_n1; AUTO=-autostart=3:1; EX=29000;;
  esac
  MARKS=$(python3 /code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets/hold_marks.py $FV/win_runs/p1_${h}_ARM/p1_${h}_ARM.console.txt --plan $RUN/plan/plan.json 2>/dev/null | sed 's/^MARKS=//')
  N=p2_${h}_NEW
  [ -s $FV/win_runs/$N/$N.done ] && continue
  T0=$(date +%s)
  TMO=3600 $FV/scripts/win_hold.sh $N $RUN $AUTO NEW $EX "$MARKS" > $FV/win_runs_$N.out 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/new_runs.log
  echo ok > $FV/win_runs/$N/$N.done
  [ $h = y01 ] && echo "NEW Y01 DONE" >> $FV/new_runs.log
done
echo "NEW ALL DONE" >> $FV/new_runs.log
