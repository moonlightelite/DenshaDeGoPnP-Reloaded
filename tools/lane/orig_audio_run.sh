#!/bin/bash
# orig_audio_run.sh [ORIG_INPLAY_ARGS...]   (runs LOCALLY, then execs tools/lane/rpi5_orig.sh)
#
# The ORIGINAL's sound events: tools/lane/orig_inplay_robust.sh (the load-tolerant drive of the original to a run progress) with the OpenAL logger
# tools/lane/alspy.c preloaded into the game (not into the driver) and OpenAL Soft's wave backend writing the original's mix into a WAV:
#
#   arm-linux-gnueabihf-gcc -O1 -fPIC -shared -U_FILE_OFFSET_BITS -U_TIME_BITS -o libalspy.so tools/lane/alspy.c -ldl -lpthread
#   ssh <user>@<lan-host-1> mkdir -p inplay_runs/TAG; scp libalspy.so <user>@<lan-host-1>:inplay_runs/TAG/     (TAG = the third argument below)
#   ORIG_TS=4 tools/lane/orig_audio_run.sh 1500 0 TAG 16.5 - 0.6 30 0      # PROGRESS_M SPEED_M/S TAG VCRUISE SNAPS ASERV HOLD_S STATION
#   scp '<user>@<lan-host-1>:inplay_runs/TAG/{alspy.log,orig.wav,drive.log}' .
#   python3 tools/lane/audio_timeline.py alspy.log          # the original's event list (compare the order / assets / gains, not the times)
#
# Serialised with every other run of the original by rpi5_orig.sh's mutex. alspy.log t is RPi5 wall time (the original runs far slower than
# real time while other jobs load the RPi5); orig.wav is the wave backend's real-time mix (22050 Hz, OpenAL Soft's default context rate).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
GEN=$(mktemp)
python3 -I - "$HERE/orig_inplay_robust.sh" "$GEN" <<'PY'
import sys
src, dst = sys.argv[1:3]
s = open(src).read()
a = 'mkdir -p "$OUT" || exit 4\n'
b = 'DGF_VBOUT=${DGF_VBOUT:-/nonexistent/vb} DISPLAY=$DISP'
if a not in s or b not in s:
    sys.exit("orig_inplay_robust.sh changed: the insertion points were not found")
s = s.replace(a, a + '[ -f "$OUT/libalspy.so" ] || { echo "error: copy libalspy.so to $OUT first" >&2; exit 4; }\n'
              'printf \'[general]\\ndrivers=wave\\nfrequency=22050\\nchannels=stereo\\nsample-type=int16\\n[wave]\\nfile=%s/orig.wav\\n\' "$OUT" > "$OUT/alsoft.conf"\n', 1)
import os
ts = os.environ.get("ORIG_TS", "2.0")   # the drive's time scale (the RPi5 is slow under load); the remote shell does not see our environment
s = s.replace('os.environ.get("ORIG_TS", "2.0")', 'os.environ.get("ORIG_TS", "%s")' % ts, 1)
# ORIG_PROBE=hexaddr,hexaddr,...: a thread of the driver samples these 32-bit words of the game's memory every 0.25 s into probe.log
# ("<epoch seconds> <word> <word> ..."; alspy.log's first line gives its epoch0, so the two logs line up)
probe = os.environ.get("ORIG_PROBE", "")
if probe:
    thr = '''
import threading
_PADDR = [int(x, 16) for x in "%s".split(",") if x]
def _probe_loop():
    pl = open(os.path.join(OUT, "probe.log"), "w")
    while os.path.isdir("/proc/%%d" %% PID):
        try:
            with open("/proc/%%d/mem" %% PID, "rb") as f:
                vals = []
                for a in _PADDR:
                    f.seek(a); vals.append(struct.unpack("<I", f.read(4))[0])
            pl.write("%%.3f " %% time.time() + " ".join("%%08x" %% v for v in vals) + "\\n"); pl.flush()
        except Exception:
            pass
        time.sleep(0.25)
threading.Thread(target=_probe_loop, daemon=True).start()
''' % probe
    key = 'LOG = open(os.path.join(OUT, "drive.log"), "w")\n'
    if key not in s:
        sys.exit("orig_inplay_robust.sh changed: the probe insertion point was not found")
    s = s.replace(key, key + thr, 1)
s = s.replace(b, 'ALSOFT_CONF=$OUT/alsoft.conf ALSOFT_DRIVERS=wave ALSPY_LOG=$OUT/alspy.log LD_PRELOAD=$OUT/libalspy.so ' + b, 1)
open(dst, 'w').write(s)
PY
exec "$HERE/rpi5_orig.sh" "$GEN" "$@"
