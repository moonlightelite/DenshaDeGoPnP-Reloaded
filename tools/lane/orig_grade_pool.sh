#!/bin/bash
# orig_grade_pool.sh - run the ORIG through a station stop and dump the grade
# sprite pool + the gradestg value grid per frame (the manner-row slot-conflict
# resolution). Runs on the RPi5 via rpi5_orig.sh.
#
# Usage (via rpi5_orig.sh): orig_grade_pool.sh TAG
# Outputs: $HOME/inplay_runs/<TAG>/fp.log (the frame probe CSV)
set -u
TAG=${1:-gradepool}
DISP=${DISP:-:97}
OUT_ROOT=${OUT_ROOT:-$HOME/inplay_runs}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
OUT=$OUT_ROOT/$TAG
mkdir -p "$OUT"
cd "$GAME_DIR" || exit 4
export DISPLAY=$DISP
export SDL_AUDIODRIVER=dummy
# The frame probe: the gradestg state/frame + the 15-word value grid + the sprite
# pool slots 28-42 (the subjects, the manner targets, the digits).
FP_ADDRS="gstate:0x6d40f8:u,gframe:0x6d40fc:u,gv00:0x6d4110:u,gv01:0x6d4114:u,gv02:0x6d4118:u,gv03:0x6d411c:u,gv04:0x6d4120:u,gv05:0x6d4124:u,gv06:0x6d4128:u,gv07:0x6d412c:u,gv08:0x6d4130:u,gv09:0x6d4134:u,gv10:0x6d4138:u,gv11:0x6d413c:u,gv12:0x6d4140:u,gv13:0x6d4144:u,gv14:0x6d4148:u,sp28:0x6d41c0:u,sp29:0x6d41c4:u,sp30:0x6d41c8:u,sp31:0x6d41cc:u,sp32:0x6d41d0:u,sp33:0x6d41d4:u,sp34:0x6d41d8:u,sp35:0x6d41dc:u,sp36:0x6d41e0:u,sp37:0x6d41e4:u,sp38:0x6d41e8:u,sp39:0x6d41ec:u,sp40:0x6d41f0:u,sp41:0x6d41f4:u,sp42:0x6d41f8:u"
export FP_ADDRS
export FP_OUT=$OUT/fp.log
LD_PRELOAD=$PORT_DIR/frame_probe.so:$PORT_DIR/libdgf_shim.so $PORT_DIR/../dgf_orig_run/dgf &
DGF_PID=$!
# Drive: P5 to speed, coast, brake into the first stop (the stopsta program).
sleep 3
for i in 1 2 3 4 5 6 7 8 9 10; do xdotool key --window $(xdotool search --name dgf | head -1) keyP 2>/dev/null; sleep 0.1; done
sleep 25
for i in 1 2 3 4 5 6 7 8; do xdotool key --window $(xdotool search --name dgf | head -1) keyB 2>/dev/null; sleep 0.35; done
sleep 25
kill $DGF_PID 2>/dev/null
wait $DGF_PID 2>/dev/null
echo "done, log: $(wc -l < $OUT/fp.log 2>/dev/null || echo 0) lines"
