#!/bin/bash
# pass 1 of the natural-drive replays on the ARM tree: console only (the swap <-> (seg, j) map)
source /code/pc_assets/fv_work/scripts/holds.sh
for h in "${HOLDS[@]}"; do
  set -- $h
  N=p1_$1_ARM
  [ -f /code/pc_assets/fv_work/win_runs/$N/$N.console.txt ] && [ -s /code/pc_assets/fv_work/win_runs/$N/$N.done ] && continue
  T0=$(date +%s)
  TMO=3000 /code/pc_assets/fv_work/scripts/win_hold.sh $N $2 $3 ARM $4 - "DGF_NAT_PHYS=1" > /code/pc_assets/fv_work/win_runs_$N.out 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 /code/pc_assets/fv_work/win_runs_$N.out)" | tee -a /code/pc_assets/fv_work/p1_arm.log
  echo ok > /code/pc_assets/fv_work/win_runs/$N/$N.done
done
echo "P1 ALL DONE" >> /code/pc_assets/fv_work/p1_arm.log
