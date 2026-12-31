#!/bin/bash
# orig_fps_run.sh SECONDS - run the ORIGINAL game (armhf) on a private Xvfb for SECONDS and report its frame rate.
# Self-contained (piped over ssh, like the other orig_*.sh scripts): it builds a tiny LD_PRELOAD frame counter that wraps
# eglSwapBuffers (prints "[fps] t=.. swaps=.. fps=.." once a second), runs the game with the desktop-port shim, then
# summarises: seconds from process start to the first swap, and the mean fps over 0-30 s, 30-60 s and 60 s-end.
#
# Same script on both hosts; the environment selects the layout:
#   RPi5 (native armhf)   tools/lane/rpi5_orig.sh tools/lane/orig_fps_run.sh 90
#                         (defaults below: GAME_DIR=$HOME/dgf_orig_run, port in $HOME/dgf-port/port)
#   Mac Lima guest        tools/lane/mac_vm_orig.sh fps 90      (sets USE_QEMU=1, GAME_DIR=~/orig, CCARM=arm-linux-gnueabihf-gcc)
# Own processes only: one Xvfb and one game, stopped by PID. Refuses to start when a `dgf` is already running (RPi5 rule).
set -u
SECS=${1:-90}
GAME_DIR=${GAME_DIR:-$HOME/dgf_orig_run}
PORT_DIR=${PORT_DIR:-$HOME/dgf-port/port}
SHIM=${SHIM:-$PORT_DIR/libdgf_shim.so}
STUBS=${STUBS:-$PORT_DIR/stubs}
EXTRA_LD=${EXTRA_LD:-}
CCARM=${CCARM:-gcc}
DISP=${DISP:-:97}
OUT=${OUT:-$HOME/orig_fps_out}
mkdir -p "$OUT"; rm -f "$OUT"/*.log "$OUT"/fps.so
if [ -z "${USE_QEMU:-}" ] && pgrep -x dgf >/dev/null; then echo "error: a dgf is already running - not touching it" >&2; exit 3; fi
cat > "$OUT/orig_fps.c" <<'EOF'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <time.h>
static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
unsigned int eglSwapBuffers(void* dpy, void* surf) {
    static unsigned int (*real)(void*, void*);
    static double t0 = 0, tl = 0;
    static unsigned long total = 0, last = 0;
    if (!real) real = (unsigned int (*)(void*, void*))dlsym(RTLD_NEXT, "eglSwapBuffers");
    unsigned int r = real(dpy, surf);
    double t = now();
    if (t0 == 0) { t0 = tl = t; fprintf(stderr, "[fps] first swap\n"); }
    ++total;
    if (t - tl >= 1.0) {
        fprintf(stderr, "[fps] t=%.1f swaps=%lu fps=%.2f\n", t - t0, total, (total - last) / (t - tl));
        last = total; tl = t;
    }
    return r;
}
EOF
$CCARM -shared -fPIC -O2 -o "$OUT/fps.so" "$OUT/orig_fps.c" -ldl || { echo "cannot build the fps preload with $CCARM" >&2; exit 4; }
Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp > "$OUT/xvfb.log" 2>&1 < /dev/null &
XPID=$!
trap '[ -n "${GPID:-}" ] && kill "$GPID" 2>/dev/null; sleep 1; [ -n "${GPID:-}" ] && kill -9 "$GPID" 2>/dev/null; kill "$XPID" 2>/dev/null' EXIT
for i in $(seq 1 40); do DISPLAY=$DISP xdpyinfo >/dev/null 2>&1 && break; sleep 0.5; done
cd "$GAME_DIR" || exit 4
export DISPLAY=$DISP
LDP="$STUBS${EXTRA_LD:+:$EXTRA_LD}"
T0=$(date +%s.%N)
if [ -n "${USE_QEMU:-}" ]; then
    qemu-arm-static -L / -E LD_LIBRARY_PATH="$LDP" -E LD_PRELOAD="$SHIM:$OUT/fps.so" ./dgf > "$OUT/game.log" 2>&1 < /dev/null &
else
    LD_LIBRARY_PATH="$LDP" LD_PRELOAD="$SHIM:$OUT/fps.so" ./dgf > "$OUT/game.log" 2>&1 < /dev/null &
fi
GPID=$!
echo "game pid $GPID, host load at start: $(cut -d' ' -f1-3 /proc/loadavg)"
sleep "$SECS"
kill -0 "$GPID" 2>/dev/null && echo "game still running after $SECS s" || echo "GAME EXITED EARLY"
echo "game cpu time: $(ps -o cputime= -p "$GPID" 2>/dev/null | tr -d ' ')   host load at end: $(cut -d' ' -f1-3 /proc/loadavg)"
grep -a "^\[fps\]" "$OUT/game.log" > "$OUT/fps.log"
FIRST=$(grep -an "first swap" "$OUT/game.log" | head -1 | cut -d: -f1)
echo "fps lines: $(grep -c "fps=" "$OUT/fps.log"); first swap logged: ${FIRST:+yes}${FIRST:-NO}"
awk '/fps=/{split($2,a,"="); split($4,b,"="); t=a[2]; f=b[2]; w=(t<=30)?1:(t<=60)?2:3; s[w]+=f; n[w]++}
     END{names["1"]="0-30s"; names["2"]="30-60s"; names["3"]="60s-end";
         for (w=1; w<=3; w++) if (n[w]) printf("mean fps %-8s %.2f (%d samples)\n", names[w], s[w]/n[w], n[w]);}' "$OUT/fps.log"
echo "last fps lines:"; tail -3 "$OUT/fps.log"
echo "elapsed wall from start to now: $(awk "BEGIN{printf \"%.1f\", $(date +%s.%N) - $T0}") s"
