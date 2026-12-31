#!/usr/bin/env bash
# Facade A/B capture: build, run one -gameloop frame capture, convert to PNG.
# Usage: facade_capture.sh <out_base> [ENV=1 ...]
set -uo pipefail
cd $HOME/code/densha_de_go_reimplementation
OUT="${1:?out_base required}"; shift || true
for p in $(pgrep -x dgf 2>/dev/null); do kill "$p" 2>/dev/null; done
sleep 1
cmake --build build --target dgf -j4 > /tmp/build_fac.log 2>&1
echo "build exit: $?"; grep -iE "error" /tmp/build_fac.log | head -3
DATA=$HOME/code/dgtyp3zzzz.tar/Data
rm -f "$OUT.ppm"
setsid nice -n -15 env -u DGF_SHOT_AT_METERS "$@" \
  DISPLAY=:0 SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null DGF_NO_AUDIO=1 \
  DGF_ATTRACT_LINE=0 DGF_ATTRACT_DIAGRAM=1 \
  DGF_SHOT="$OUT.ppm" DGF_SHOT_AT_FRAME=120 \
  ./build/dgf $DATA -gameloop > "$OUT.log" 2>&1 < /dev/null &
PID=$!
for i in $(seq 1 100); do
  if [ -f "$OUT.ppm" ]; then
    sz1=$(stat -c %s "$OUT.ppm" 2>/dev/null || echo 0); sleep 2
    sz2=$(stat -c %s "$OUT.ppm" 2>/dev/null || echo 0)
    if [ "$sz1" = "$sz2" ] && [ "$sz1" -gt 100000 ]; then break; fi
  fi
  sleep 1
done
python3 -c "
import struct,zlib,os,sys
p='$OUT.ppm'; o='$OUT.png'
if not os.path.exists(p): print('MISSING'); sys.exit(1)
d=open(p,'rb').read(); i=0; t=[]
while len(t)<4:
    if d[i:i+1]==b'#':
        while d[i:i+1]!=b'\n': i+=1
        i+=1; continue
    s=i
    while i<len(d) and d[i:i+1].isspace(): i+=1
    while i<len(d) and not d[i:i+1].isspace(): i+=1
    t.append(d[s:i])
w,h=int(t[1]),int(t[2]); i+=1
px=d[i:i+w*h*3]
raw=b''.join(b'\x00'+px[y*w*3:(y+1)*w*3] for y in range(h))
def ch(typ,data):
    c=typ+data; return struct.pack('>I',len(data))+c+struct.pack('>I',zlib.crc32(c)&0xffffffff)
png=b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(raw,9))+ch(b'IEND',b'')
open(o,'wb').write(png); print('wrote',o,f'({w}x{h})')
"
kill $PID 2>/dev/null || true
