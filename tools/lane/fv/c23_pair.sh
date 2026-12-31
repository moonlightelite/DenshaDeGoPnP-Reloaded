#!/bin/bash
# Chuo 23 (hold c23_h4, night, tunnels / roofs / neighbour trains, one long non-stop leg): a short sim run on the ARM tree gives the swap of the first live row, then the marks are the hold's
# capture rows (plan.json: j of the original's freeze frames) + a few uniform rows; both trees run to the last mark.
FV=/code/pc_assets/fv_work
RUN=/code/lane_wt/cov/orig/c23_h4
N0=p1_c23_ARM
if [ ! -s $FV/win_runs/$N0/$N0.done ]; then
  TMO=900 $FV/scripts/win_hold.sh $N0 $RUN -autostart=1:8 ARM 3300 - > $FV/win_runs_$N0.out 2>&1
  echo ok > $FV/win_runs/$N0/$N0.done
fi
SW0=$(grep -m1 "\[nat\] f=.* seg=0 j=1 " $FV/win_runs/$N0/$N0.console.txt | sed -E 's/.*swap=([0-9]+) seg=0 j=1 .*/\1/')
echo "c23: swap of seg 0 j=1: $SW0" | tee -a $FV/c23_pair.log
MARKS=$(python3 -c "
sw=$SW0
js=[1922,5000,10000,20000,25787,27553,27779,29283,29834,31641,33655,34094]
print(','.join(str(sw+j-1) for j in js))")
echo "marks: $MARKS" | tee -a $FV/c23_pair.log
LAST=$(echo $MARKS | awk -F, '{print $NF}')
for T in ARM PACK; do
  N=p2_c23_$T
  [ -s $FV/win_runs/$N/$N.done ] && continue
  T0=$(date +%s)
  TMO=3600 $FV/scripts/win_hold.sh $N $RUN -autostart=1:8 $T $((LAST + 60)) "$MARKS" > $FV/win_runs_$N.out 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 $FV/win_runs_$N.out) $(tail -1 $FV/win_runs_$N.out)" | tee -a $FV/c23_pair.log
  echo ok > $FV/win_runs/$N/$N.done
done
echo "C23 ALL DONE" >> $FV/c23_pair.log
