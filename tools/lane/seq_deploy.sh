#!/bin/bash
# seq_deploy.sh [LANE_DIR]
#
# Install the SEQUENCE capture lane on the RPi5 under LANE_DIR (default ~/seq_lane; nothing else is touched, no lock needed): the per-logic-frame gate with the
# default + pause / game-over + departure-intro / camera words (tools/lane/stop_gate.c -DPAUSE_WORDS -DSEQ_WORDS -> seq_gate.so), the GL tracer with the ring-arm
# patch (tools/gldraw_trace.c + tools/lane/gldt_result.patch -> gldt_seq.so; GLDT_ARM file, GLDT_GEOMAX), the libc rand() logger (tools/lane/rand_log.c ->
# rand_log.so) and the driver tools/lane/orig_gldt_seq.sh. Compiled natively (armhf).
#   tools/lane/seq_deploy.sh && tools/lane/rpi5_orig.sh tools/lane/orig_gldt_seq.sh TAG intro 0 1
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
LANE=${1:-seq_lane}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_seq.c"
(cd "$TMPD" && patch -s gldt_seq.c "$HERE/gldt_result.patch")
ssh "$RPI" "mkdir -p ~/$LANE/tmp"
# EXTRA_SEQ_WORDS=<file.h>[,<file.h>...] (2026-11-14): more words appended to seq_words.h (entries ending with a comma, e.g. tools/lane/hl3_words.h = the ATS signal records)
cp "$HERE/seq_words.h" "$TMPD/seq_words.h"
for f in $(echo "${EXTRA_SEQ_WORDS:-}" | tr ',' ' '); do cat "$f" >> "$TMPD/seq_words.h"; done
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$HERE/pause_words.h" "$TMPD/seq_words.h" "$HERE/rand_log.c" "$TMPD/gldt_seq.c" "$RPI:$LANE/"
ssh "$RPI" "export TMPDIR=\$HOME/$LANE/tmp && cd ~/$LANE && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DPAUSE_WORDS -DSEQ_WORDS -o seq_gate.so.new stop_gate.c -ldl && mv -f seq_gate.so.new seq_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_seq.so.new gldt_seq.c -ldl -lpthread -lm && mv -f gldt_seq.so.new gldt_seq.so && gcc -O2 -Wall -funwind-tables -fvisibility=hidden -shared -fPIC -o rand_log.so.new rand_log.c -ldl && mv -f rand_log.so.new rand_log.so && ls -la seq_gate.so gldt_seq.so rand_log.so && file seq_gate.so | cut -c1-110"
