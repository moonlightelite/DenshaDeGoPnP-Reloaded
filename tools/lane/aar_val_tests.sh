#!/bin/bash
# aar_val_tests.sh LANETAG TREEDIR_ON_RPI5 TEST [TEST ...]
#
# Runs already built test binaries of a lane tree (rpi5_build.sh LANETAG ... TEST...) with DGF_DATA_DIR pointing at a Data tree on the RPi5,
# one heavy slot each (the gate.sh way), and prints "test rc=N" lines: the Data-reading tests (train model / sign / ams block kinds /
# bg sky / oki multimesh / model cull ...) are a loader sweep over every car archive, atlas and sky model of the tree.
# Compare the rc lines of a rebuilt tree with those of the known-good tree: a test that fails only on the rebuilt tree names a loader
# expectation the rebuilt archives do not meet.  Environment: RPI (required).
set -u
[ $# -ge 3 ] || { sed -n 2,9p "$0"; exit 2; }
TAG=$1; TREE=$2; shift 2
RPI=${RPI:?set RPI=user@host of the RPi5 lane}
for t in "$@"; do
    rc=$(timeout 1500 ssh -o ConnectTimeout=20 -o BatchMode=yes "$RPI" \
        "cd ~/impl_lane/$TAG/build && DGF_DATA_DIR=$TREE ALSOFT_DRIVERS=null ~/impl_lane/bin/slot.sh heavy 2 ./$t > ~/impl_lane/out/aarval_${TAG}_$t.log 2>&1; echo \$?" 2>&1 | tr -d '\r' | tail -1)
    echo "test $t rc=$rc"
done
