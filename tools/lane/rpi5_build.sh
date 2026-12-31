#!/bin/bash
# rpi5_build.sh TAG WORKTREE [TARGET...]
#
# Sync WORKTREE (a checkout of the repo) to the RPi5 lane tree ~/impl_lane/TAG/src and build
# TARGET... (default: dgf) natively (armhf, Release, same flags as the EC2 build) in
# ~/impl_lane/TAG/build. Incremental: only files whose content changed get a new mtime.
# At most 2 builds run at once on the RPi5 and at most 2 heavy jobs (builds + runs together: a compile
# needs ~0.8 GB and a game run ~1 GB of the 4 GB); extra callers wait their turn (flock slots).
#
#   tools/lane/rpi5_build.sh mylane /path/to/my/worktree            # builds dgf
#   tools/lane/rpi5_build.sh mylane /path/to/my/worktree dgf dgf_visuals_test
#
# TAG must be unique per agent (use your agent/area name); never reuse another agent's TAG.
set -eu
[ $# -ge 2 ] || { sed -n 2,14p "$0"; exit 2; }
TAG=$1; WT=$(cd "$2" && pwd); shift 2
TARGETS="${*:-dgf}"
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG '$TAG'" >&2; exit 2;; esac

ssh -o ConnectTimeout=20 "$RPI" 'mkdir -p ~/impl_lane/bin ~/impl_lane/.locks ~/impl_lane/'"$TAG"'/src ~/impl_lane/out'
# slot.sh is renamed into place, not written in place: a slot.sh that is running cannot be overwritten ("Text file busy")
SLOT_TMP=".slot.sh.$$.tmp"
scp -q "$HERE/slot.sh" "$RPI:impl_lane/bin/$SLOT_TMP"
ssh "$RPI" "chmod +x ~/impl_lane/bin/$SLOT_TMP && mv -f ~/impl_lane/bin/$SLOT_TMP ~/impl_lane/bin/slot.sh"
rsync -rlc --delete \
    --include='/CMakeLists.txt' --include='/cmake/***' --include='/src/***' \
    --include='/tests/***' --include='/tools/***' --exclude='*' \
    "$WT/" "$RPI:impl_lane/$TAG/src/"
echo "[lane] synced $WT -> $RPI:impl_lane/$TAG/src"

ssh -o ServerAliveInterval=30 "$RPI" "TAG='$TAG' TARGETS='$TARGETS' bash -s" <<'REMOTE'
set -u
# /tmp is a 2 GB tmpfs other sessions can fill; compilers write their temporaries to the SD card instead.
mkdir -p "$HOME/xtmp_build"; export TMPDIR="$HOME/xtmp_build"
LANE=$HOME/impl_lane/$TAG
run_build() {
    set -e
    mkdir -p "$LANE/build"
    cd "$LANE"
    if [ ! -f build/build.ninja ]; then
        cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_CXX_FLAGS="-march=armv7-a+fp+simd -mfloat-abi=hard" > build/configure.log 2>&1 \
            || { tail -30 build/configure.log; exit 11; }
    fi
    t0=$(date +%s)
    # shellcheck disable=SC2086
    if ! ninja -C build -j2 $TARGETS > build/build.log 2>&1; then
        grep -E "error|Error|FAILED" build/build.log | head -40
        tail -5 build/build.log
        echo "BUILD_FAILED (see $LANE/build/build.log)"; exit 12
    fi
    report="BUILD_OK in $(( $(date +%s) - t0 )) s"
    # results are tied to exact binaries: every target this build names gets its full md5 on the line
    for T in $TARGETS; do
        if [ -f "build/$T" ]; then m=$(md5sum "build/$T" | cut -c1-32); else m=NO_OUTPUT; fi
        report="$report; $T md5 $m"
    done
    echo "$report"
}
export -f run_build; export LANE TAG TARGETS
"$HOME/impl_lane/bin/slot.sh" build 2 "$HOME/impl_lane/bin/slot.sh" heavy 2 bash -c run_build
REMOTE
