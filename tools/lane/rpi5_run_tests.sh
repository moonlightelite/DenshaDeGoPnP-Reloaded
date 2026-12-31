#!/bin/bash
# rpi5_run_tests.sh TAG TEST... [-- LOGDIR]
#
# Run already-built test binaries (rpi5_build.sh TAG ... dgf_foo_test) of the lane tree ~/impl_lane/TAG/build on the RPi5 under the
# heavy slot, one after the other, and print "test NAME rc=N" (the log of each goes to ~/impl_lane/out/TAG_NAME.log and its tail is
# printed for a failing test).
#   tools/lane/rpi5_run_tests.sh mylane dgf_oracle_test dgf_main_test
set -u
[ $# -ge 2 ] || { sed -n 2,10p "$0"; exit 2; }
TAG=$1; shift
RPI=${RPI:-<user>@<lan-host-1>}
for T in "$@"; do
    rc=$(timeout 1800 ssh -o ConnectTimeout=20 -o BatchMode=yes "$RPI" \
      "cd ~/impl_lane/$TAG/build && DGF_DATA_DIR=$HOME/dgf_orig_run/Data ALSOFT_DRIVERS=null ~/impl_lane/bin/slot.sh heavy 2 ./$T > ~/impl_lane/out/${TAG}_$T.log 2>&1; echo \$?" 2>&1 | tr -d '\r' | tail -1)
    echo "test $T rc=$rc"
    if [ "$rc" != 0 ]; then
        ssh -o ConnectTimeout=20 "$RPI" "grep -v '^\[PASS\]' ~/impl_lane/out/${TAG}_$T.log | tail -12" 2>&1 | cut -c1-220
    fi
done
