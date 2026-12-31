#!/bin/bash
source /code/pc_assets/aar_work/val/winenv.sh
ssh $RPI 'cd ~ && (time ~/impl_lane/bin/slot.sh heavy 2 ~/aarval/bin/aar_tree_sweep_fv ~/aarval/FVP/Data -v) > ~/aarval/fv_sweep_PACK.log 2>&1; grep -E "TOTAL|real" ~/aarval/fv_sweep_PACK.log' > /code/pc_assets/fv_work/sweep_pack_summary.txt 2>&1
scp -q $RPI:aarval/fv_sweep_PACK.log /code/pc_assets/fv_work/rpi_tests/sweep/PACK.log; scp -q $RPI:aarval/fv_sweep_ARM.log /code/pc_assets/fv_work/rpi_tests/sweep/ARM.log
/code/pc_assets/fv_work/scripts/rpi_tests.sh PACK $HOME/aarval/FVP/Data
echo CHECKS DONE >> /code/pc_assets/fv_work/rpi_tests/PACK/rc.txt
