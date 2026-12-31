#!/bin/bash
# the archives of a default-mode build (no --supplement-approx) from dgf_exact_all_approxarm.armpack (ARM Data hidden), against the first pack tree
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
rm -rf $FV/tree_chk_ap
$FV/scripts/ns_run.sh env PYTHONPATH=$FV/blockers nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_pack --out $FV/tree_chk_ap --arm-pack /code/pc_assets/armpack/dgf_exact_all_approxarm.armpack \
  --texel-tolerance 0 --supplement-entries all --jobs 3 --only aar ui.atx cddata.trm cddata.trm2 > $FV/check_approxpack_default.log 2>&1
echo "rc $? $(( $(date +%s) - T0 )) s" >> $FV/check_approxpack_default.log
