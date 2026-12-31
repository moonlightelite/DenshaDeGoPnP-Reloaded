#!/bin/bash
# orig_leg.sh TREE LINE ROW NAME : the ORIGINAL binary on tree TREE (FVP = the pack-built tree, FVA = the ARM Data): boot, menus, Start Check, departure, a drive to the first station stop,
# the result screens, the next leg's departure (orig_route_multi_fv.sh: STN_MAX=1), under strace -f (openat) in the private mount namespace of aar_val_orig.sh; results copied to
# /code/pc_assets/fv_work/orig_runs/NAME_TREE/.   Holds the original-game mutex (/tmp/dgf_rpi5_orig.lock) for the whole call (< 35 min: HOLD_MAX_S=2100, one tree per call).
set -u
TREE=$1; LINE=$2; ROW=$3; NAME=$4
FV=/code/pc_assets/fv_work
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
export RPI=<user>@<lan-host-1>
scp -q $FV/scripts/orig_route_multi_fv.sh $RPI:aarval/bin/orig_route_multi.sh
W=$FV/tmp/wrap_${NAME}_$TREE.sh
{
  echo "export ROUTE_MULTI=1 LINE=$LINE ROW=$ROW LEGSTART=1 TARGETS=- FRZ=- STN_MAX=${STN_MAX:-1} STOP_AFTER_LAST=0 KEEPLIFE=1 ORIG_TS=${ORIG_TS:-3} ORIG_DRIVE_TMO=${ORIG_DRIVE_TMO:-1500} LIVE_TMO=900 HOLD_MAX_S=2100 PER_TREE_S=100 HUDREGS=0"
  cat $FV/scripts/fv_orig.sh
} > $W
bash -n $W || exit 2
T0=$(date +%s)
$WT/tools/lane/rpi5_orig.sh $W $TREE > $FV/orig_leg_${NAME}_$TREE.log 2>&1
echo "$NAME $TREE rc=$? wall $(( $(date +%s) - T0 )) s" >> $FV/orig_legs.log
mkdir -p $FV/orig_runs/${NAME}_$TREE
scp -q -r $RPI:aarval/orig_runs/$TREE/. $FV/orig_runs/${NAME}_$TREE/ 2>/dev/null
echo "copied $NAME $TREE" >> $FV/orig_legs.log
