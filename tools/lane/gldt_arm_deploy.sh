#!/bin/bash
# gldt_arm_deploy.sh [TAG]
#
# Compile tools/gldraw_trace.c + tools/lane/gldt_arm.patch (GLDT_ARM=<file>: record only while the file exists) natively on the RPi5 (armhf) into
# ~/impl_lane/TAG/gldt_arm.so (TAG defaults to rsx). Nothing outside ~/impl_lane/TAG is touched. For the IMPLEMENTATION side of a walk series: the port creates / removes
# the arm file itself around the DGF_SHOT_SWAPS marks (DGF_GLARM=<file>, DGF_GLARM_SPAN), so a recorded series needs no knowledge of the swap numbers:
#   LD_PRELOAD=$HOME/impl_lane/TAG/gldt_arm.so GLDT_OUT=DIR GLDT_ARM=DIR/arm GLDT_FROM=0 GLDT_TO=99999999 GLDT_SHOT=1 DGF_GLARM=DIR/arm DGF_SHOT_SWAPS=...
# (window mode keeps every armed frame; ring mode would delete all but the newest GLDT_KEEP).
set -eu
TAG=${1:-rsx}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG '$TAG'" >&2; exit 2;; esac
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_arm.c"
(cd "$TMPD" && patch -s gldt_arm.c "$HERE/gldt_arm.patch")
ssh "$RPI" "mkdir -p ~/impl_lane/$TAG/out"
scp -q "$TMPD/gldt_arm.c" "$RPI:impl_lane/$TAG/"
ssh "$RPI" "cd ~/impl_lane/$TAG && gcc -O2 -Wall -shared -fPIC -o gldt_arm.so.new gldt_arm.c -ldl -lpthread -lm && mv -f gldt_arm.so.new gldt_arm.so && ls -la gldt_arm.so && file gldt_arm.so | cut -c1-120"
