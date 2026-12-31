#!/bin/bash
# mac_exec_remote.sh TAG [ARGS...] - runs ON THE MAC: lab environment, cwd = the lane build-$DGF_ARCH dir of TAG, then runs the
# script on stdin with ARGS as $1... (started by tools/lane/mac_exec.sh).
. "$(dirname "$0")/mac_env.sh"
TAG=$1; shift
LANE=$DGF_LAB/impl_lane/$TAG
mkdir -p "$LANE/build-$DGF_ARCH"
cd "$LANE/build-$DGF_ARCH" || exit 3
export LANE
exec /bin/bash -s -- "$@"
