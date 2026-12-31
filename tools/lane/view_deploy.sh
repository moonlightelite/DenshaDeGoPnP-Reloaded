#!/bin/bash
# view_deploy.sh
#
# Install the view audit lane on the RPi5 under ~/view_lane (nothing else is touched, no lock needed): the frame gate with the camera + view word set
# (tools/lane/stop_gate.c + stop_hooks.h + view_words.h -> view_gate.so), the GL tracer with the ring-arm patch (tools/gldraw_trace.c + gldt_result.patch -> gldt_cam.so).
# Compiled natively (armhf). The private KEY_S shim (tools/lane/dgf_shim_key_s.patch) is the one of ~/impl_lane/ext/shim/libdgf_shim.so (built once for orig_exterior_gldt.sh).
#   tools/lane/view_deploy.sh && tools/lane/rpi5_orig.sh <wrapper with ORIG_TS=3 ...> tools/lane/orig_view_sync.sh TARGETS TAG LINE ROW 0 1 FREEZE
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_cam.c"
(cd "$TMPD" && patch -s gldt_cam.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/view_lane/tmp ~/view_runs"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/view_words.h" "$TMPD/gldt_cam.c" "$RPI:view_lane/"
ssh "$RPI" 'export TMPDIR=$HOME/view_lane/tmp && cd ~/view_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DRG_WORDS_H=\"view_words.h\" -o view_gate.so.new stop_gate.c -ldl && mv -f view_gate.so.new view_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_cam.so.new gldt_cam.c -ldl -lpthread -lm && mv -f gldt_cam.so.new gldt_cam.so && ls -la view_gate.so gldt_cam.so && file view_gate.so | cut -c1-110'
