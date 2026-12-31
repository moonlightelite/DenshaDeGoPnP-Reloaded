#!/bin/bash
# pass 2: per hold, the ARM tree and the PACK tree with frames at the marks chosen from the P1 console of the ARM tree
# usage: p2_pair.sh [hold ...]   (default: all holds of holds.sh)
source /code/pc_assets/fv_work/scripts/holds.sh
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
WANT="$*"
for h in "${HOLDS[@]}"; do
  set -- $h
  HN=$1
  if [ -n "$WANT" ] && ! echo " $WANT " | grep -q " $HN "; then continue; fi
  P1=$FV/win_runs/p1_${HN}_ARM/p1_${HN}_ARM.console.txt
  [ -s $P1 ] || { echo "no P1 for $HN"; continue; }
  MARKS=$(python3 $WT/tools/pc_assets/hold_marks.py $P1 --plan $2/plan/plan.json 2> $FV/marks_$HN.txt | sed 's/^MARKS=//')
  echo "$HN marks: $MARKS" | tee -a $FV/p2_pair.log
  for T in ARM PACK; do
    N=p2_${HN}_$T
    [ -s $FV/win_runs/$N/$N.done ] && continue
    T0=$(date +%s)
    TMO=3600 $FV/scripts/win_hold.sh $N $2 $3 $T $4 "$MARKS" > $FV/win_runs_$N.out 2>&1
    echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/p2_pair.log
    echo ok > $FV/win_runs/$N/$N.done
  done
done
echo "P2 ALL DONE ($WANT)" >> $FV/p2_pair.log
