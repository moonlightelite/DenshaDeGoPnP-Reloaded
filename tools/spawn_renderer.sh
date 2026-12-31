#!/bin/bash
# SPAWN THE SHARED RENDERER: ONE long-lived impl instance armed with the
# multi-mark capture. The parallel consumers write their testcase state
# directly into its native arena cells; each mark's screenshot fires when the
# pinned run-dist crosses it. The renderer stays in one run while consumers
# race the marks.
MARKS="$1"
pkill -9 -x dgf_cr.new 2>/dev/null; sleep 2
rm -f $HOME/dep/shot_*m.ppm
DISPLAY=:0 DGF_SHOT=$HOME/dep/shot.ppm DGF_SHOT_AT_METERS="$MARKS" \
  setsid $HOME/dgf-src/dgf_cr.new > /tmp/renderer.log 2>&1 &
sleep 8
P=$(pgrep -x dgf_cr.new | head -1)
python3 /tmp/statewalk.py $P > /tmp/rendererwalk.log 2>&1
echo "$P" > /tmp/renderer.pid
echo "renderer pid $P armed with marks $MARKS"
