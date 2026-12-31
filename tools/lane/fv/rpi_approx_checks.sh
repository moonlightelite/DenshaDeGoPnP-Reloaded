#!/bin/bash
source /code/pc_assets/aar_work/val/winenv.sh
until grep -q "^done" /code/pc_assets/fv_work/push_rpi_APPROX.log 2>/dev/null; do sleep 15; done
ssh $RPI 'cd ~/aarval/FVX/Data && find . -type f -print0 | sort -z | xargs -0 md5sum' > /code/pc_assets/fv_work/md5_rpi_approx.txt
(cd /code/pc_assets/fv_work/tree_approx && find . -type f ! -name '*.mp4' ! -name '.pc_assets_*' -print0 | sort -z | xargs -0 md5sum) > /code/pc_assets/fv_work/md5_approx_nomp4.txt
diff -q /code/pc_assets/fv_work/md5_approx_nomp4.txt /code/pc_assets/fv_work/md5_rpi_approx.txt > /code/pc_assets/fv_work/md5_rpi_approx_diff.txt && echo "rpi copy identical" > /code/pc_assets/fv_work/md5_rpi_approx_diff.txt
ssh $RPI 'cd ~ && (time ~/impl_lane/bin/slot.sh heavy 2 ~/aarval/bin/aar_tree_sweep_fv ~/aarval/FVX/Data -v) > ~/aarval/fv_sweep_APPROX.log 2>&1; grep -E "TOTAL|real" ~/aarval/fv_sweep_APPROX.log' > /code/pc_assets/fv_work/sweep_approx_summary.txt 2>&1
/code/pc_assets/fv_work/scripts/rpi_tests.sh APPROX $HOME/aarval/FVX/Data
echo "NEW CHECKS DONE" >> /code/pc_assets/fv_work/rpi_tests/APPROX/rc.txt
