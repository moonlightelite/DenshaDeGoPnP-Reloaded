#!/bin/bash
# slot.sh NAME COUNT CMD...  - run CMD while holding one of COUNT flock slots called NAME.
# Installed on the RPi5 as ~/impl_lane/bin/slot.sh by rpi5_build.sh. Slot files live in
# ~/impl_lane/.locks. The slot index is exported to CMD as LANE_SLOT.
set -u
name=$1; n=$2; shift 2
dir=$HOME/impl_lane/.locks
mkdir -p "$dir"
told=0
while :; do
    for i in $(seq 0 $((n - 1))); do
        exec 9>"$dir/$name.$i"
        if flock -n 9; then
            export LANE_SLOT=$i
            "$@"; rc=$?
            exec 9>&-
            exit $rc
        fi
        exec 9>&-
    done
    [ $told -eq 0 ] && echo "[slot] waiting for a free '$name' slot (of $n)..." >&2
    told=1
    sleep 5
done
