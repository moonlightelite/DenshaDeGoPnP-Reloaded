#!/bin/bash
# menu_gate_deploy.sh
#
# Install the per-logic-frame MENU gate on the RPi5 under ~/menu_lane (nothing else is touched; the station-stop lane in ~/stop_lane is left
# alone): tools/lane/stop_gate.c compiled with -DMENU_WORDS (tools/lane/menu_words.h adds the menu / route-select page / menuwk words to the
# per-frame timeline). Use it with the menu capture driver:
#   tools/lane/menu_gate_deploy.sh
#   GATE=1 TRACE=0 tools/lane/rpi5_orig.sh tools/lane/orig_submenu_capture.sh mg1 0 1 full 1     (GATE=1 is read ON the RPi5: prefix with env through ssh,
#   see the header of orig_submenu_capture.sh; outputs in ~/submenu_runs/mg1/timeline.csv: one row per logic frame, L = the frame index)
# Needs no lock.
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/menu_lane/tmp"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/menu_words.h" "$RPI:menu_lane/"
ssh "$RPI" 'export TMPDIR=$HOME/menu_lane/tmp && cd ~/menu_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DMENU_WORDS -o menu_gate.so.new stop_gate.c -ldl && mv -f menu_gate.so.new menu_gate.so && ls -la menu_gate.so && file menu_gate.so | cut -c1-110'
