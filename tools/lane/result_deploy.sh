#!/bin/bash
# result_deploy.sh
#
# Install the result-screen capture lane on the RPi5 under ~/result_lane (nothing else is touched): the frame gate
# (result_gate.c -> result_gate.so), the GL tracer with the ring-arm/stamp patch (tools/gldraw_trace.c + gldt_result.patch ->
# gldt_result.so) and the driver (orig_result_shots.py). Compiled natively (armhf). Run it from anywhere; needs no lock.
#   tools/lane/result_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_result_capture2.sh TAG SEED MODE [GL]
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_result.c"
(cd "$TMPD" && patch -s gldt_result.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/result_lane ~/result_runs"
scp -q "$HERE/result_gate.c" "$TMPD/gldt_result.c" "$RPI:result_lane/"
# the two scripts a running capture may be executing are copied under a .new name and renamed: a running bash reads its script
# incrementally, so a script in use must never be overwritten in place (a rename gives a new inode, the running copy keeps the old one)
scp -q "$HERE/orig_result_shots.py" "$RPI:result_lane/orig_result_shots.py.new"
scp -q "$HERE/orig_result_capture2.sh" "$RPI:result_lane/orig_result_capture2.sh.new"
ssh "$RPI" 'cd ~/result_lane && chmod +x orig_result_shots.py.new orig_result_capture2.sh.new && mv -f orig_result_shots.py.new orig_result_shots.py && mv -f orig_result_capture2.sh.new orig_result_capture2.sh'
ssh "$RPI" 'mkdir -p ~/result_lane/tmp && export TMPDIR=$HOME/result_lane/tmp && cd ~/result_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -o result_gate.so.new result_gate.c -ldl && mv -f result_gate.so.new result_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_result.so.new gldt_result.c -ldl -lpthread -lm && mv -f gldt_result.so.new gldt_result.so && python3 -m py_compile orig_result_shots.py && ls -la result_gate.so gldt_result.so orig_result_shots.py && file result_gate.so | cut -c1-110'
