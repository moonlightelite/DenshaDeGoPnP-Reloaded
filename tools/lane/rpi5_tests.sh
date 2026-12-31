#!/bin/bash
# rpi5_tests.sh TAG TEST... - run built lane tests (tools/lane/rpi5_build.sh TAG . TEST...) one after the other in the lane's heavy slots
# (slot.sh heavy 2) and print one `name rc=N` line each; the logs stay in ~/impl_lane/out/TAG_NAME.log on the RPi5 and the last lines are printed on a failure.
#   tools/lane/rpi5_tests.sh legend dgf_game_result_test dgf_save_flow_test
set -u
[ $# -ge 2 ] || { sed -n 2,6p "$0"; exit 2; }
TAG=$1; shift
RPI=${RPI:-<user>@<lan-host-1>}
for t in "$@"; do
    ssh -o ServerAliveInterval=30 "$RPI" "cd ~/impl_lane/$TAG/build && DGF_DATA_DIR=$HOME/dgf_orig_run/Data ALSOFT_DRIVERS=null ~/impl_lane/bin/slot.sh heavy 2 ./$t > ~/impl_lane/out/${TAG}_$t.log 2>&1; rc=\$?; echo \"$t rc=\$rc\"; [ \$rc != 0 ] && tail -n 12 ~/impl_lane/out/${TAG}_$t.log; exit 0"
done
