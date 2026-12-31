#!/bin/bash
# pause_gate_deploy.sh [LANE_DIR]
#
# Install the per-logic-frame gate with the pause-menu / game-over words on the RPi5 under LANE_DIR (default ~/hudres_lane; the shared ~/stop_lane is not touched):
# tools/lane/stop_gate.c compiled with -DPAUSE_WORDS (tools/lane/pause_words.h) -> pause_gate.so, plus the driver tools/lane/orig_stop_shots.py. Use it with
#   tools/lane/rpi5_orig.sh tools/lane/orig_stop_capture.sh TAG 0 SL=$LANE GATE_SO=$LANE/pause_gate.so MODE=pause PHASES='in=Return@mnkey/0x800@0-79,80-160/2;out=Return@mnkey/0x800@0-79' ...
# (the wrapper reads its VAR=VAL words after the GL flag; outputs in OUT_ROOT/TAG: <phase>_ev<NNNN>.png, shots.jsonl with the whole word snapshot of every stop, timeline.csv).
# Needs no lock.
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
LANE=${1:-hudres_lane}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/$LANE/tmp"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/pause_words.h" "$RPI:$LANE/"
scp -q "$HERE/orig_stop_shots.py" "$RPI:$LANE/orig_stop_shots.py.new"
scp -q "$HERE/orig_stop_capture.sh" "$RPI:$LANE/orig_stop_capture.sh.new"
ssh "$RPI" "export TMPDIR=\$HOME/$LANE/tmp && cd ~/$LANE && mv -f orig_stop_shots.py.new orig_stop_shots.py && mv -f orig_stop_capture.sh.new orig_stop_capture.sh && chmod +x orig_stop_shots.py orig_stop_capture.sh && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DPAUSE_WORDS -o pause_gate.so.new stop_gate.c -ldl && mv -f pause_gate.so.new pause_gate.so && python3 -m py_compile orig_stop_shots.py && ls -la pause_gate.so && file pause_gate.so | cut -c1-110"
