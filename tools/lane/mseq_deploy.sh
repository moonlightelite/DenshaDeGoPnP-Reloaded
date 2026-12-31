#!/bin/bash
# mseq_deploy.sh [LANE_DIR]
#
# Install the MENU SEQUENCE capture lane on the RPi5 under LANE_DIR (default ~/mseq_lane; nothing else is touched, no lock needed): the per-logic-frame gate with the
# default + menu / title / museum / viewer words (tools/lane/stop_gate.c -DMENU_WORDS -DPAUSE_WORDS -> seq_gate.so), the GL tracer with the ring-arm patch
# (tools/gldraw_trace.c + tools/lane/gldt_result.patch -> gldt_seq.so; GLDT_ARM file, GLDT_GEOMAX), the libc rand() logger (rand_log.so). Compiled natively (armhf).
# Driver: tools/lane/orig_gldt_menuseq.sh (tick-exact menu transition series).
#   tools/lane/mseq_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_gldt_menuseq.sh TAG SCENARIO
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
LANE=${1:-mseq_lane}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_seq.c"
(cd "$TMPD" && patch -s gldt_seq.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/$LANE/tmp"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/pause_words.h" "$HERE/menu_words.h" "$HERE/seq_words.h" "$HERE/rand_log.c" "$TMPD/gldt_seq.c" "$RPI:$LANE/"
ssh "$RPI" "export TMPDIR=\$HOME/$LANE/tmp && cd ~/$LANE && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DMENU_WORDS -DPAUSE_WORDS -o seq_gate.so.new stop_gate.c -ldl && mv -f seq_gate.so.new seq_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_seq.so.new gldt_seq.c -ldl -lpthread -lm && mv -f gldt_seq.so.new gldt_seq.so && gcc -O2 -Wall -funwind-tables -fvisibility=hidden -shared -fPIC -o rand_log.so.new rand_log.c -ldl && mv -f rand_log.so.new rand_log.so && ls -la seq_gate.so gldt_seq.so rand_log.so && file seq_gate.so | cut -c1-110"
