#!/bin/bash
# mac_ab.sh TAG DEST FRAME BIN NAME1 "ENV1" [NAME2 "ENV2" ...]
#
# Frame capture on the Mac, same shape as tools/lane/rpi5_ab.sh: for each configuration the lane build's BIN is started
# with its ENV words, the DGF_SHOT capture at swap FRAME is taken (1280x720, DGF_FIXED_DT_MS=100), and wall time, process
# CPU time and RSS are recorded; the PPMs and console logs are copied to DEST, their md5s are printed, and every capture
# is compared with the first. The window is HIDDEN by default (MAC_HIDDEN=0 shows it on the console user's screen) and
# SDL_MAC_BACKGROUND_APP=1 keeps the process out of the Dock.
#
#   tools/lane/mac_ab.sh mylane /tmp/macab 150 dgf def ""                 # the gate's default Osaki frame
#   GAME_ARGS="-debugdata" tools/lane/mac_ab.sh mylane /tmp/macab 240 dgf t "DGF_SKIP_WARNING=1 DGF_SHOT_AT_MENU=1"
#
# Environment: MAC, MAC_PORT, DGF_ARCH (default x86_64), GAME_ARGS (default "-autostart=0:1 -debugdata"), TIMEOUT_S,
# MAC_HIDDEN, MAC_SEGV (1 = print a crash backtrace into the console log), REF_PPM (a local reference PPM to compare with and report md5/pixel error against).
# Needs the game data on the Mac (tools/lane/mac_data_sync.sh) and a built BIN (tools/lane/mac_build.sh).
set -eu
[ $# -ge 6 ] || { sed -n 2,18p "$0"; exit 2; }
TAG=$1; DEST=$2; FRAME=$3; BINNAME=$4; shift 4
MAC=${MAC:-chunkila@127.0.0.1}
MAC_PORT=${MAC_PORT:-8822}
GAME_ARGS=${GAME_ARGS:--autostart=0:1 -debugdata}
TIMEOUT_S=${TIMEOUT_S:-900}
NAMES=(); ENVS=()
while [ $# -ge 2 ]; do NAMES+=("$1"); ENVS+=("$2"); shift 2; done
case "$TAG$BINNAME" in *[!A-Za-z0-9_.-]*) echo "bad TAG/BIN" >&2; exit 2;; esac
for n in "${NAMES[@]}"; do case "$n" in *[!A-Za-z0-9_.-]*) echo "bad config name '$n'" >&2; exit 2;; esac; done
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$DEST"
SSHCMD="ssh -p $MAC_PORT -o BatchMode=yes -o ConnectTimeout=20 -o ServerAliveInterval=30"
OUTTAG=ab_$$
CFG=""
for i in "${!NAMES[@]}"; do CFG="$CFG$(printf '%q' "${NAMES[$i]}") $(printf '%q' "${ENVS[$i]}") "; done
$SSHCMD "$MAC" "mkdir -p dgf_lab/bin"
scp -q -P "$MAC_PORT" -o BatchMode=yes "$HERE/mac_env.sh" "$HERE/mac_ab_remote.sh" "$HERE/mac_slot.py" "$HERE/mac_segv.c" "$MAC:dgf_lab/bin/"
# the config word list travels through a file, not the command line (it holds quotes and spaces)
printf 'CFG=%q\nGAME_ARGS=%q\n' "$CFG" "$GAME_ARGS" > "$DEST/.cfg.$$"
scp -q -P "$MAC_PORT" -o BatchMode=yes "$DEST/.cfg.$$" "$MAC:dgf_lab/tmp/cfg.$OUTTAG"
rm -f "$DEST/.cfg.$$"
$SSHCMD "$MAC" "/bin/bash -c '. dgf_lab/tmp/cfg.$OUTTAG; export CFG GAME_ARGS DGF_ARCH=${DGF_ARCH:-x86_64} TIMEOUT_S=$TIMEOUT_S MAC_HIDDEN=${MAC_HIDDEN:-1} MAC_SEGV=${MAC_SEGV:-0}; exec /bin/bash dgf_lab/bin/mac_ab_remote.sh $TAG $OUTTAG $FRAME $BINNAME'"
rc=$?
scp -q -P "$MAC_PORT" -o BatchMode=yes "$MAC:dgf_lab/out/$OUTTAG/*.ppm" "$MAC:dgf_lab/out/$OUTTAG/*.console.log" "$DEST/" 2>/dev/null || true
$SSHCMD "$MAC" "rm -f dgf_lab/tmp/cfg.$OUTTAG" || true
for n in "${NAMES[@]}"; do
    if [ -s "$DEST/$n.ppm" ]; then echo "md5 $n $(md5sum "$DEST/$n.ppm" | cut -d' ' -f1)"; else echo "md5 $n NO_CAPTURE"; fi
done
python3 -I - "$DEST" "${REF_PPM:-}" "${NAMES[@]}" <<'PY'
import sys
import numpy as np
from PIL import Image
dest, refp, names = sys.argv[1], sys.argv[2], sys.argv[3:]


def load(path):
    try:
        return np.asarray(Image.open(path).convert("RGB")).astype(int)
    except Exception:
        return None


def report(label, a, b):
    if a is None or b is None or a.shape != b.shape:
        print("%-12s no capture to compare" % label)
        return
    d = np.abs(a - b)
    print("%-12s differing pixels: %d  (MAE %.4f, max channel error %d)" % (label, int((d.sum(axis=2) > 0).sum()), d.mean(), int(d.max())))


first = load("%s/%s.ppm" % (dest, names[0]))
for n in names:
    report("%s vs %s" % (n, names[0]), load("%s/%s.ppm" % (dest, n)), first)
if refp:
    ref = load(refp)
    for n in names:
        report("%s vs REF" % n, load("%s/%s.ppm" % (dest, n)), ref)
PY
exit $rc
