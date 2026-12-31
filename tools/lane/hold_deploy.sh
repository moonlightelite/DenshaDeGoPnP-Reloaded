#!/bin/bash
# hold_deploy.sh
#
# Build the frame gate for the key repeat measurement on the RPi5 under ~/hold_lane (nothing else is touched, no lock needed): stop_gate.c
# compiled with the word set of hold_words.h -> hold_gate.so (one CSV row per logic frame with the pad pipeline, the menu key and the menu words).
#   tools/lane/hold_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_submenu_capture.sh kr1 0 1 hold 0 ht=90
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/hold_lane/tmp"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/hold_words.h" "$RPI:hold_lane/"
ssh "$RPI" 'export TMPDIR=$HOME/hold_lane/tmp && cd ~/hold_lane && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DRG_WORDS_H=\"hold_words.h\" -o hold_gate.so.new stop_gate.c -ldl && mv -f hold_gate.so.new hold_gate.so && ls -la hold_gate.so && file hold_gate.so | cut -c1-110'
