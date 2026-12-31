#!/bin/bash
# stop_deploy.sh
#
# Install the station-stop capture lane on the RPi5 under ~/stop_lane (nothing else is touched): the frame gate with the timeline CSV and the audio
# hooks (stop_gate.c + stop_hooks.h -> stop_gate.so), the GL tracer with the ring-arm/stamp patch (tools/gldraw_trace.c + gldt_result.patch ->
# gldt_result.so) and the driver (orig_stop_shots.py, orig_stop_capture.sh). Compiled natively (armhf). Needs no lock.
#   tools/lane/stop_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_stop_capture.sh TAG [GL]
# stop_hooks.h is generated: python3 -I tools/lane/stop_hooks_gen.py > tools/lane/stop_hooks.h (needs capstone and the original ELF; the generated
# file is checked in next to the gate).
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_result.c"
(cd "$TMPD" && patch -s gldt_result.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/stop_lane ~/result_runs"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$TMPD/gldt_result.c" "$RPI:stop_lane/"
# the scripts a running capture may be executing are copied under a .new name and renamed (a running bash reads its script incrementally)
scp -q "$HERE/orig_stop_shots.py" "$RPI:stop_lane/orig_stop_shots.py.new"
scp -q "$HERE/orig_stop_capture.sh" "$RPI:stop_lane/orig_stop_capture.sh.new"
ssh "$RPI" 'cd ~/stop_lane && chmod +x orig_stop_shots.py.new orig_stop_capture.sh.new && mv -f orig_stop_shots.py.new orig_stop_shots.py && mv -f orig_stop_capture.sh.new orig_stop_capture.sh'
ssh "$RPI" 'mkdir -p ~/stop_lane/tmp && export TMPDIR=$HOME/stop_lane/tmp && cd ~/stop_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -o stop_gate.so.new stop_gate.c -ldl && mv -f stop_gate.so.new stop_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_result.so.new gldt_result.c -ldl -lpthread -lm && mv -f gldt_result.so.new gldt_result.so && python3 -m py_compile orig_stop_shots.py && ls -la stop_gate.so gldt_result.so orig_stop_shots.py && file stop_gate.so | cut -c1-110'
