#!/bin/bash
# the reference for the new policy: --arm-data, the archives only (aar classes, ui.atx, cddata.trm/trm2), work dir work_ref (finished layout + PC products)
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
echo "start $(date -Is)" > $FV/build_ref3_tree.log
nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_ref --out $FV/tree_ref3 --arm-data /code/dgtyp3zzzz.tar/Data \
  --texel-tolerance 0 --supplement-entries all --supplement-approx arm --jobs 3 --only aar ui.atx cddata.trm cddata.trm2 >> $FV/build_ref3_tree.log 2>&1
echo "rc $? wall $(( $(date +%s) - T0 )) s end $(date -Is)" >> $FV/build_ref3_tree.log
