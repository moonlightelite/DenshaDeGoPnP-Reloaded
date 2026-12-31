#!/bin/bash
# the tolerance-0 reference: --arm-data (the owner's whole ARM Data), the finished layout chain of HY's work dir (copied: work_ref), entries all, tolerance 0
set -u
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
echo "start $(date -Is)" > $FV/build_ref_tree.log
nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_ref --out $FV/tree_ref --arm-data /code/dgtyp3zzzz.tar/Data \
  --texel-tolerance 0 --supplement-entries all --jobs 3 >> $FV/build_ref_tree.log 2>&1
RC=$?
echo "rc $RC wall $(( $(date +%s) - T0 )) s end $(date -Is)" >> $FV/build_ref_tree.log
