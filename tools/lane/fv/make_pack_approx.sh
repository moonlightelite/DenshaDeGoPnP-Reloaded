#!/bin/bash
# a NEW pack (different name) with the untextured-block policy: from HY's finished layout work dir (my copy work_ref), ARM Data visible, tolerance 0, entries all
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
echo "start $(date -Is)" > $FV/make_pack_approx.log
nice -n 8 python3 $WT/tools/pc_assets/arm_pack.py make --arm-data /code/dgtyp3zzzz.tar/Data \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_ref --out /code/pc_assets/armpack/dgf_exact_all_approxarm.armpack --pack-tolerance 0 --entries all --approx-entries arm --jobs 3 --force >> $FV/make_pack_approx.log 2>&1
echo "rc $? wall $(( $(date +%s) - T0 )) s end $(date -Is)" >> $FV/make_pack_approx.log
