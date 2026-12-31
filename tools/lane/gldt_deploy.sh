#!/bin/bash
# gldt_deploy.sh [TAG]
#
# Compile tools/gldraw_trace.c (the per-draw GL state recorder) natively on the RPi5 (armhf) into
# ~/impl_lane/TAG/gldt.so (TAG defaults to gl_diff) and copy tools/lane/orig_inplay_robust.sh next to it.
# Nothing outside ~/impl_lane/TAG is touched.
#
#   tools/lane/gldt_deploy.sh gl_diff
#
# Use: the original   tools/lane/rpi5_orig.sh tools/lane/orig_gldt_inplay.sh RUNTAG
#      the impl       tools/lane/rpi5_inplay.sh TAG OUTTAG DEST FRAME=150 \
#                       LD_PRELOAD=$HOME/impl_lane/TAG/gldt.so GLDT_OUT=... GLDT_FROM=148 GLDT_TO=152
set -eu
TAG=${1:-gl_diff}
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
case "$TAG" in *[!A-Za-z0-9_.-]*|"") echo "bad TAG '$TAG'" >&2; exit 2;; esac
ssh "$RPI" "mkdir -p ~/impl_lane/$TAG/out"
scp -q "$REPO/tools/gldraw_trace.c" "$REPO/tools/lane/orig_inplay_state.sh" "$RPI:impl_lane/$TAG/"
ssh "$RPI" "mkdir -p ~/xtmp_build && cd ~/impl_lane/$TAG && TMPDIR=~/xtmp_build gcc -O2 -Wall -shared -fPIC -o gldt.so.new gldraw_trace.c -ldl -lpthread -lm && mv -f gldt.so.new gldt.so && ls -la gldt.so && file gldt.so | cut -c1-120"
