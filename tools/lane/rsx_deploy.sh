#!/bin/bash
# rsx_deploy.sh [LANE_DIR]
#
# The station-RESULT capture lane of the original (2026-11-11, local/research/result_sequence_2d_2026-11-11.md) under ~/LANE_DIR (default rsx_lane; nothing else is touched): the frame gate
# built with -DLEG_GATE (tools/lane/stop_gate.c + leg_words.h: sync1 can be switched OFF again and the engine gets its frame limiter back, which FREE_RUN=1 of orig_stop_shots.py needs),
# the driver (orig_stop_shots.py, orig_stop_capture.sh) and the GL tracer with the ring-arm / stamp patch (the 2026-10-27 ~/hudres_lane/gldt_result.so is copied; its patch no longer
# applies to the current tools/gldraw_trace.c). Needs no lock.
#   tools/lane/rsx_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_stop_capture.sh TAG 1 SL=\$HOME/rsx_lane GATE_SO=\$HOME/rsx_lane/rsx_gate.so ...
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
LANE=${1:-rsx_lane}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/$LANE/tmp ~/result_runs && cp -f ~/hudres_lane/gldt_result.so ~/$LANE/gldt_result.so"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/leg_words.h" "$RPI:$LANE/"
scp -q "$HERE/orig_stop_shots.py" "$RPI:$LANE/orig_stop_shots.py.new"
scp -q "$HERE/orig_stop_capture.sh" "$RPI:$LANE/orig_stop_capture.sh.new"
ssh "$RPI" "cd ~/$LANE && chmod +x orig_stop_shots.py.new orig_stop_capture.sh.new && mv -f orig_stop_shots.py.new orig_stop_shots.py && mv -f orig_stop_capture.sh.new orig_stop_capture.sh && export TMPDIR=\$HOME/$LANE/tmp && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DLEG_GATE -o rsx_gate.so.new stop_gate.c -ldl && mv -f rsx_gate.so.new rsx_gate.so && python3 -m py_compile orig_stop_shots.py && ls -la rsx_gate.so gldt_result.so orig_stop_shots.py"
