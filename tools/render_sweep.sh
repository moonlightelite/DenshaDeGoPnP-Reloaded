#!/bin/bash
# The render-blank sweep: one DGF_SHOT per diagram at the frame 2000 (past
# the departure), the process killed as soon as the shot file lands, then
# the top-half brightness verdict. Usage: render_sweep.sh LINE ROW [ROW...]
LINE=$1; shift
cd "$(dirname "$0")/../build"
for R in "$@"; do
  rm -f /tmp/rs_${LINE}_$R
  DGF_SHOT=/tmp/rs_${LINE}_$R DGF_SHOT_AT_FRAME=2000 DGF_SHOT_FORCE=1 DGF_AUTODRIVE=1 \
    SDL_AUDIODRIVER=dummy DISPLAY=:0 timeout 140 \
    ./dgf -autostart=${LINE}:$R -undead \
    $HOME/code/dgtyp3zzzz.tar/Data > /tmp/rs_${LINE}_$R.log 2>&1 &
  pid=$!
  for i in $(seq 1 70); do
    sleep 2
    [ -s /tmp/rs_${LINE}_$R ] && break
    kill -0 $pid 2>/dev/null || break
  done
  kill $pid 2>/dev/null; wait $pid 2>/dev/null
  python3 -c "
p='/tmp/rs_${LINE}_$R'
try:
    data=open(p,'rb').read()
    toks=data.split(b'\n',3)
    w,h=map(int,toks[1].split())
    px=toks[3]
    tot=0;n=0;dark=0
    for y in range(0,h//2,6):
        for x in range(0,w,6):
            o=(y*w+x)*3
            l=(px[o]+px[o+1]+px[o+2])/3
            tot+=l;n+=1
            if l<12:dark+=1
    d=100*dark/n; a=tot/n
    print(f'${LINE}:$R avg={a:.0f} dark={d:.0f}% {\"BLANK\" if d>60 else \"ok\"}')
except Exception as e:
    print(f'${LINE}:$R NOSHOT ({e})')
"
done
