#!/bin/bash
# CONSUMER (canonical) — each worker gets its OWN Xvfb display + tracked PID
# so parallel consumers don't collide. Per testcase: spawn a live -gameloop
# run, write the testcase state into its arena, the pin (pre-physics) +
# synchronous pack reload move the render to the pinned chain, the mark's
# screenshot fires, TERMINATE, next cycle.
QUEUE=$HOME/dep/queue
WORKER="$1"
DISP=":$(( 27 + WORKER * 3 ))"     # :27, :30, :33, ... per worker
IMG="$HOME/dep/cw${WORKER}.ppm"
while true; do
  PENDING=$(ls $QUEUE/*.state 2>/dev/null | head -1)
  [ -z "$PENDING" ] && { echo "worker$WORKER: queue empty, done"; break; }
  CH=$(grep -oP 'chain=\K[0-9]+' "$PENDING")
  SP=$(grep -oP 'speed=\K[0-9.]+' "$PENDING")
  MARKLIST="0,$CH"
  echo "worker$WORKER: testcase chain $CH (display $DISP)"
  pkill -9 -x dgf_cr.new 2>/dev/null; pkill -9 Xvfb 2>/dev/null; sleep 10
  Xvfb "$DISP" -screen 0 800x480x24 > /tmp/xw${WORKER}.log 2>&1 & sleep 4
  PID=""
  for a in $(seq 1 8); do
    rm -f ${IMG}_*.ppm "$IMG"
    ( cd $HOME/code/dsg_cr && DISPLAY=$DISP \
        DGF_SHOT="$IMG" DGF_SHOT_AT_METERS=$MARKLIST \
        DGF_GLOW_ALL=0.74 DGF_HUE_G=0.34 DGF_HUE_B=1.6 \
        stdbuf -oL -eL setsid $HOME/dgf-src/dgf_cr.new -gameloop \
        > /tmp/ccw${WORKER}_${CH}.log 2>&1 ) &
    sleep 16; PID=$(pgrep -x dgf_cr.new | head -1)
    [ -z "$PID" ] && continue
    grep -q "Run started" /tmp/ccw${WORKER}_${CH}.log && break
    pkill -9 -x dgf_cr.new 2>/dev/null; sleep 3
  done
  if [ -z "$PID" ]; then echo "worker$WORKER: no live run for $CH"; rm -f "$PENDING"; continue; fi
  python3 /tmp/write_state.py $PID $SP $CH > /tmp/ccw${WORKER}_${CH}.write 2>&1
  OUT="${IMG%.ppm}_${CH}m.ppm"   # the checkpoint base strips the .ppm suffix
  # LIVE-PRESENT VALIDATION: the RPi's software GL intermittently stalls after
  # ~3 presents -> the '_CHm' mark is only trustworthy if the render kept
  # presenting (swap counter >= 45, the mark's own settle). Reject a stale
  # frame and retry the chain until a live-present run captures it.
  captured=0
  for a in $(seq 1 10); do
    for n in $(seq 1 60); do [ -s "$OUT" ] && break; sleep 3; done
    maxswap=$(grep -oE "DGF_SHOT swap [0-9]+" /tmp/ccw${WORKER}_${CH}.log 2>/dev/null \
              | grep -oE "[0-9]+" | sort -n | tail -1)
    maxswap=${maxswap:-0}
    if [ -s "$OUT" ] && [ "$maxswap" -ge 45 ]; then
      cp "$OUT" $HOME/dep/cmp_${CH}.ppm
      echo "worker$WORKER: CAPTURED chain $CH (live, swap=$maxswap)"
      captured=1; break
    fi
    # stale/stalled run -> kill, respawn, re-pin
    rm -f "$OUT" ${IMG}_*m.ppm
    pkill -9 -x dgf_cr.new 2>/dev/null; sleep 10
    [ -z "$PID" ] && continue
    PID2=""
    for b in $(seq 1 6); do
      ( cd $HOME/code/dsg_cr && DISPLAY=$DISP \
          DGF_SHOT="$IMG" DGF_SHOT_AT_METERS=$MARKLIST \
        DGF_GLOW_ALL=0.74 DGF_HUE_G=0.34 DGF_HUE_B=1.6 \
          stdbuf -oL -eL setsid $HOME/dgf-src/dgf_cr.new -gameloop \
          > /tmp/ccw${WORKER}_${CH}.log 2>&1 ) &
      sleep 16; PID2=$(pgrep -x dgf_cr.new | head -1)
      [ -z "$PID2" ] && continue
      grep -q "Run started" /tmp/ccw${WORKER}_${CH}.log && { PID=$PID2; break; }
      pkill -9 -x dgf_cr.new 2>/dev/null; sleep 3
    done
    [ -z "$PID" ] && { echo "worker$WORKER: giving up chain $CH"; break; }
    python3 /tmp/write_state.py $PID $SP $CH > /tmp/ccw${WORKER}_${CH}.write 2>&1
  done
  if [ "$captured" = "0" ]; then echo "worker$WORKER: NO valid (live-present) capture for $CH"; fi
  pkill -9 -x dgf_cr.new 2>/dev/null; pkill -9 Xvfb 2>/dev/null; sleep 2
  rm -f "$PENDING"
done
