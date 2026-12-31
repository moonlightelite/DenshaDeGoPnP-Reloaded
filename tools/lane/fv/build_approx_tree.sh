#!/bin/bash
# THE owner's tree: both ISOs + dgf_exact_all_approxarm.armpack, tolerance 0, entries all, ARM Data hidden (namespace), scipy/PIL blocked
set -u
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
echo "start $(date -Is)" > $FV/build_approx_tree.log
mkdir -p $FV/blockers/PIL $FV/blockers/scipy
for m in PIL scipy; do
  [ -f $FV/blockers/$m/__init__.py ] || echo "raise ImportError('$m blocked (FV: the pack build must not need it)')" > $FV/blockers/$m/__init__.py
done
$FV/scripts/ns_run.sh env PYTHONPATH=$FV/blockers nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_approx --out $FV/tree_approx --arm-pack /code/pc_assets/armpack/dgf_exact_all_approxarm.armpack \
  --texel-tolerance 0 --supplement-entries all --supplement-approx arm --jobs 3 >> $FV/build_approx_tree.log 2>&1
RC=$?
echo "rc $RC wall $(( $(date +%s) - T0 )) s end $(date -Is)" >> $FV/build_approx_tree.log
