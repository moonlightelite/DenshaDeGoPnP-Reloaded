#!/bin/bash
# mac_build.sh TAG WORKTREE [TARGET...]
#
# Sync WORKTREE (a checkout of the repo) to the Mac lane tree $HOME/dgf_lab/impl_lane/TAG/src and build TARGET...
# (default: dgf) with the lab clang (Release) in .../TAG/build-$DGF_ARCH. DGF_ARCH=x86_64 (default) is cross-compiled
# and runs under Rosetta 2 (needed: the game keeps pointers in u32 fields, so it needs memory below 4 GB, which macOS
# arm64 cannot give); DGF_ARCH=arm64 is native. Incremental: only files whose
# content changed get a new mtime. One build at a time on the Mac (flock-style slot, JOBS=10 cores by default).
# Run tools/lane/mac_setup.sh once first. Mirrors tools/lane/rpi5_build.sh.
#
#   tools/lane/mac_build.sh mylane /path/to/my/worktree                      # builds dgf
#   tools/lane/mac_build.sh mylane /path/to/my/worktree dgf dgf_train_model_test
#   KEEP_GOING=1 tools/lane/mac_build.sh mylane /path/to/my/worktree all     # keep going past failing targets
#
# Everything lands under $HOME/dgf_lab on the Mac (see mac_env.sh); nothing else on the Mac is touched.
# TAG must be unique per agent. Environment: MAC, MAC_PORT, DGF_ARCH, JOBS, FORCE_CONFIGURE, KEEP_GOING, MAC_CXXFLAGS (one word), MAC_LDX (one extra linker word, e.g. -Wl,-segaddr,__TEXT,0x200000000 = statics above 4 GB like Windows).
set -eu
[ $# -ge 2 ] || { sed -n 2,18p "$0"; exit 2; }
TAG=$1; WT=$(cd "$2" && pwd); shift 2
TARGETS="${*:-dgf}"
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG$TARGETS" in *[!A-Za-z0-9_.+\ -]*|"") echo "bad TAG/TARGET" >&2; exit 2;; esac
SSHCMD="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
SCP="scp -q -P $MAC_PORT -o BatchMode=yes"

$SSHCMD "$MAC" "mkdir -p dgf_lab/bin dgf_lab/impl_lane/$TAG/src"
$SCP "$HERE/mac_env.sh" "$HERE/mac_build_remote.sh" "$HERE/mac_slot.py" "$MAC:dgf_lab/bin/"
# the lab's rsync 3.x (conda) on both ends; /usr/bin/rsync on the Mac is openrsync (protocol 29)
rsync -rlc --delete -e "$SSHCMD" --rsync-path=dgf_lab/env/bin/rsync \
    --include='/CMakeLists.txt' --include='/cmake/***' --include='/src/***' \
    --include='/tests/***' --include='/tools/***' --exclude='*' \
    "$WT/" "$MAC:dgf_lab/impl_lane/$TAG/src/"
echo "[lane] synced $WT -> $MAC:dgf_lab/impl_lane/$TAG/src"

ENVW="DGF_ARCH=${DGF_ARCH:-x86_64} JOBS=${JOBS:-10} FORCE_CONFIGURE=${FORCE_CONFIGURE:-0} KEEP_GOING=${KEEP_GOING:-0} MAC_CXXFLAGS=${MAC_CXXFLAGS:-} MAC_LDX=${MAC_LDX:-}"
exec $SSHCMD "$MAC" "env $ENVW /bin/bash dgf_lab/bin/mac_build_remote.sh $TAG $TARGETS"
