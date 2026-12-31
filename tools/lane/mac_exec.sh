#!/bin/bash
# mac_exec.sh TAG [-c 'CMD' | SCRIPTFILE] [ARGS...]
#
# Run a shell command (or a local script file, piped over ssh) ON THE MAC inside the lane tree of TAG with the lab
# environment (mac_env.sh: HOME/XDG/TMPDIR/PATH/SDKROOT all inside $HOME/dgf_lab). The working directory is
# $HOME/dgf_lab/impl_lane/TAG/build-$DGF_ARCH (DGF_ARCH default x86_64). Examples:
#   tools/lane/mac_exec.sh mylane -c 'ctest -j8 --output-on-failure 2>&1 | tail -30'
#   tools/lane/mac_exec.sh mylane tools/lane/mac_capture.sh 150
# Environment: MAC, MAC_PORT, DGF_ARCH.
set -eu
[ $# -ge 2 ] || { sed -n 2,11p "$0"; exit 2; }
TAG=$1; shift
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
HERE=$(cd "$(dirname "$0")" && pwd)
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG" >&2; exit 2;; esac
SSHCMD="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
$SSHCMD "$MAC" "mkdir -p dgf_lab/bin"
scp -q -P "$MAC_PORT" -o BatchMode=yes "$HERE/mac_env.sh" "$HERE/mac_exec_remote.sh" "$MAC:dgf_lab/bin/"
if [ "$1" = "-c" ]; then
    [ $# -ge 2 ] || { echo "-c needs a command" >&2; exit 2; }
    CMD=$2; shift 2
    printf '%s\n' "$CMD" | $SSHCMD "$MAC" "env DGF_ARCH=${DGF_ARCH:-x86_64} /bin/bash dgf_lab/bin/mac_exec_remote.sh $TAG"
else
    SCRIPT=$1; shift
    ARGS=""
    for a in "$@"; do ARGS="$ARGS $(printf '%q' "$a")"; done
    $SSHCMD "$MAC" "env DGF_ARCH=${DGF_ARCH:-x86_64} /bin/bash dgf_lab/bin/mac_exec_remote.sh $TAG $ARGS" < "$SCRIPT"
fi
