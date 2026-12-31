#!/bin/bash
# survey_recap.sh — one command: capture the calibrated impl at a chain and
# print the convergence dashboard (whole-frame mean + channels + bands) vs the
# footage references. Uses the live-present consumer so the capture is
# trustworthy. Default chain 8519 (the absolute Oosaki 12480 relative).
# Usage: survey_recap.sh [relative-chain]
set -u
CH="${1:-8519}"
export DGF_GLOW_ALL=0.74 DGF_HUE_G=0.34 DGF_HUE_B=1.6
pkill -9 -x dgf_cr.new 2>/dev/null; pkill -9 Xvfb 2>/dev/null; sleep 12
Xvfb :50 -screen 0 800x480x24 > /tmp/recap_x.log 2>&1 & sleep 4
( cd $HOME/code/dsg_cr && DISPLAY=:50 \
    DGF_GLOW_ALL=0.74 DGF_HUE_G=0.34 DGF_HUE_B=1.6 \
    DGF_SHOT=$HOME/dep/recap.ppm DGF_SHOT_AT_METERS=0,$CH \
    stdbuf -oL -eL setsid $HOME/dgf-src/dgf_cr.new -gameloop \
    > /tmp/recap.log 2>&1 ) &
P=""
for a in $(seq 1 8); do
  sleep 16; P=$(pgrep -x dgf_cr.new | head -1)
  [ -n "$P" ] && grep -q "Run started" /tmp/recap.log && break
  pkill -9 -x dgf_cr.new 2>/dev/null; sleep 8
done
[ -z "$P" ] && { echo "no live run"; exit 1; }
python3 /tmp/write_state.py $P 16.7 $CH > /dev/null 2>&1
for n in $(seq 1 60); do [ -s $HOME/dep/recap_${CH}m.ppm ] && break; sleep 3; done
pkill -9 -x dgf_cr.new 2>/dev/null; pkill -9 Xvfb 2>/dev/null
[ -s $HOME/dep/recap_${CH}m.ppm ] || { echo "no capture of chain $CH"; exit 1; }
python3 -c "
from PIL import Image
import sys
im=Image.open('$HOME/dep/recap_${CH}m.ppm').convert('RGB'); px=list(im.resize((128,72)).getdata()); n=len(px)
R=round(sum(p[0] for p in px)/n); G=round(sum(p[1] for p in px)/n); B=round(sum(p[2] for p in px)/n)
def bl(r): return tuple(round(sum(px[y*128+x][c] for y in range(*r) for x in range(128))/(len(range(*r))*128)) for c in range(3))
print('chain ${CH} (rel): R=%d G=%d B=%d | whole=%d'%(R,G,B,(R+G+B)//3))
print('  real-sky(p)>: %s   mid: %s   bottom: %s'%(str(bl((56,72))),str(bl((28,44))),str(bl((0,12)))))
print('footage refs: Oosaki whole ~102 ; 4652 channels R=115 G=74 B=133')
"
