#!/bin/bash
# cam_deploy.sh
#
# Install the moving-frame camera capture lane on the RPi5 under ~/cam_lane (nothing else is touched, no lock needed): the frame gate with the camera word
# set (tools/lane/stop_gate.c + stop_hooks.h + cam_words.h -> cam_gate.so, one CSV row per logic frame of the camera / physics registers), the GL tracer
# with the ring-arm patch (tools/gldraw_trace.c + gldt_result.patch -> gldt_cam.so) and the driver (orig_cam_sync.sh). Compiled natively (armhf).
#   tools/lane/cam_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_cam_sync.sh TARGETS TAG LINE ROW FREEZE
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_cam.c"
(cd "$TMPD" && patch -s gldt_cam.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/cam_lane/tmp ~/cam_runs"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/cam_words.h" "$TMPD/gldt_cam.c" "$RPI:cam_lane/"
ssh "$RPI" 'export TMPDIR=$HOME/cam_lane/tmp && cd ~/cam_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DRG_WORDS_H=\"cam_words.h\" -o cam_gate.so.new stop_gate.c -ldl && mv -f cam_gate.so.new cam_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_cam.so.new gldt_cam.c -ldl -lpthread -lm && mv -f gldt_cam.so.new gldt_cam.so && ls -la cam_gate.so gldt_cam.so && file cam_gate.so | cut -c1-110'
