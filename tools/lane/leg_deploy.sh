#!/bin/bash
# leg_deploy.sh
#
# Install the leg-end capture lane on the RPi5 under ~/leg_lane (its own directory: ~/stop_lane belongs to the station-stop lane and is never touched): the frame gate
# stop_gate.c built with -DLEG_GATE (+ leg_words.h, stop_hooks.h) as leg_gate.so, the driver orig_leg_end.py and the wrapper orig_leg_capture.sh. Compiled natively
# (armhf). Needs no lock.
#   tools/lane/leg_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_leg_capture.sh TAG DIAGRAM_LINE=2 DIAGRAM_ROW=3 DIAGRAM_CHIP=0
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/leg_lane/tmp ~/leg_runs"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/leg_words.h" "$RPI:leg_lane/"
# the scripts a running capture may be executing are copied under a .new name and renamed (a running bash reads its script incrementally)
scp -q "$HERE/orig_leg_end.py" "$RPI:leg_lane/orig_leg_end.py.new"
scp -q "$HERE/orig_leg_capture.sh" "$RPI:leg_lane/orig_leg_capture.sh.new"
ssh "$RPI" 'cd ~/leg_lane && chmod +x orig_leg_end.py.new orig_leg_capture.sh.new && mv -f orig_leg_end.py.new orig_leg_end.py && mv -f orig_leg_capture.sh.new orig_leg_capture.sh'
ssh "$RPI" 'export TMPDIR=$HOME/leg_lane/tmp && cd ~/leg_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DLEG_GATE -o leg_gate.so.new stop_gate.c -ldl && mv -f leg_gate.so.new leg_gate.so && python3 -m py_compile orig_leg_end.py && ls -la leg_gate.so orig_leg_end.py && file leg_gate.so | cut -c1-110'
