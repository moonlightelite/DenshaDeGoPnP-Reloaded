#!/bin/bash
# at HEAD (default settings): the archives (540 files) of a build from dgf_exact_all.armpack (ARM Data hidden) and of a --arm-data build, against the first pack tree
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
export TMPDIR=$FV/tmp
T0=$(date +%s)
echo "start $(date -Is)" > $FV/check_default.log
rm -rf $FV/tree_chk_pack $FV/tree_chk_arm
$FV/scripts/ns_run.sh env PYTHONPATH=$FV/blockers nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_pack --out $FV/tree_chk_pack --arm-pack /code/pc_assets/armpack/dgf_exact_all.armpack \
  --texel-tolerance 0 --supplement-entries all --jobs 3 --only aar ui.atx cddata.trm cddata.trm2 >> $FV/check_default_pack.log 2>&1
echo "pack build rc $? $(( $(date +%s) - T0 )) s" >> $FV/check_default.log
nice -n 8 python3 $WT/tools/pc_assets/pc_iso_to_arm_data.py \
  --cd1 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD1.iso --cd2 /code/densha_de_go_reimplementation/DENGO_FINAL_JAP_PC_CD2.iso \
  --work $FV/work_ref --out $FV/tree_chk_arm --arm-data /code/dgtyp3zzzz.tar/Data \
  --texel-tolerance 0 --supplement-entries all --jobs 3 --only aar ui.atx cddata.trm cddata.trm2 >> $FV/check_default_arm.log 2>&1
echo "arm-data build rc $? $(( $(date +%s) - T0 )) s" >> $FV/check_default.log
echo "CHECK DEFAULT DONE" >> $FV/check_default.log
