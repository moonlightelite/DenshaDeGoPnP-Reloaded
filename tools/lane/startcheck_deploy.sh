#!/bin/bash
# startcheck_deploy.sh
#
# Install the Start Check capture lane on the RPi5 under ~/startcheck_lane (nothing else is touched): the GL command-stream tracer
# with the per-swap game-word stamps (tools/glxtrace.c, env GLXTRACE_WORDS) built natively (armhf) as glxtrace_w.so.
# Needs no lock. Then:  tools/lane/rpi5_orig.sh tools/lane/orig_startcheck_capture.sh TAG ...
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
ssh "$RPI" "mkdir -p ~/startcheck_lane/src/tools ~/startcheck_lane/src/src/graphics ~/startcheck_lane/runs ~/startcheck_lane/tmp"
scp -q "$REPO/tools/glxtrace.c" "$RPI:startcheck_lane/src/tools/glxtrace.c"
scp -q "$REPO/src/graphics/gfx_sha256.h" "$RPI:startcheck_lane/src/src/graphics/gfx_sha256.h"
ssh "$RPI" 'export TMPDIR=$HOME/startcheck_lane/tmp && cd ~/startcheck_lane/src && gcc -O2 -Wall -shared -fPIC -o ../glxtrace_w.so.new tools/glxtrace.c -ldl -lpthread && mv -f ../glxtrace_w.so.new ../glxtrace_w.so && ls -la ../glxtrace_w.so && nm -D ../glxtrace_w.so | grep -c " T egl"'
