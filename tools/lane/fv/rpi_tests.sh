#!/bin/bash
# rpi_tests.sh LABEL TREE_ON_RPI5 : the Data-reading loader tests of lane tree fvtests (tools/lane/aar_val_tests.sh's method) on one Data tree;
# the log of every test is copied to /code/pc_assets/fv_work/rpi_tests/LABEL/NAME.log, rc lines to rc.txt
set -u
source /code/pc_assets/aar_work/val/winenv.sh
LABEL=$1; TREE=$2
D=/code/pc_assets/fv_work/rpi_tests/$LABEL
mkdir -p $D
: > $D/rc.txt
TESTS="dgf_area_objects_test dgf_ams_block_kinds_test dgf_ams_decode_test dgf_area_object_visibility_test dgf_continue_seat_test dgf_join_car_decode_test dgf_menu_alias_atlas_test dgf_menu_bg_upload_test dgf_rail_bed_model_test dgf_rail_select_test dgf_run_stations_test dgf_oki_multimesh_test dgf_pack_swap_anchor_test dgf_pdb_decode_test dgf_train_sign_test dgf_rail_models_test dgf_run_init_pack_test dgf_pack_select_test dgf_txm_decode_test dgf_train_model_test dgf_wall_span_staleness_test"
for t in $TESTS; do
  t0=$(date +%s)
  rc=$(timeout 1500 ssh -o ConnectTimeout=20 -o BatchMode=yes "$RPI" "cd ~/impl_lane/fvtests/build && DGF_DATA_DIR=$TREE ALSOFT_DRIVERS=null ~/impl_lane/bin/slot.sh heavy 2 ./$t > ~/impl_lane/out/fv_${LABEL}_$t.log 2>&1; echo \$?" 2>&1 | tr -d '\r' | tail -1)
  scp -q "$RPI:impl_lane/out/fv_${LABEL}_$t.log" "$D/$t.log" 2>/dev/null
  echo "$t rc=$rc secs=$(( $(date +%s) - t0 )) lines=$(wc -l < $D/$t.log 2>/dev/null) fail_lines=$(grep -c 'FAIL' $D/$t.log 2>/dev/null)" | tee -a $D/rc.txt
done
echo "ALL DONE $LABEL" >> $D/rc.txt
