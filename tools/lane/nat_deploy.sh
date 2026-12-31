#!/bin/bash
# nat_deploy.sh [LANE_DIR]
#
# Install the NATURAL-DRIVE census lane on the RPi5 under LANE_DIR (default ~/nat_lane; own directory, the shared ~/cam_lane / ~/seq_lane of other agents are not touched, no lock needed):
#   nat_gate.so   the frame gate (tools/lane/stop_gate.c) with the word set cam_words.h + nat_extra_words.h (generated nat_words.h), one CSV row per logic frame
#   gldt_nat.so   the GL recorder (tools/gldraw_trace.c + tools/lane/gldt_result.patch: GLDT_ARM, GLDT_STAMP; GLDT_SKIP / GLDT_SKIP_LOG)
#   rand_log.so   the libc rand() logger (tools/lane/rand_log.c)
# Compiled natively (armhf). Then:  tools/lane/rpi5_orig.sh <wrapper> TARGETS TAG LINE ROW LEGSTART GLDT FREEZE   with tools/lane/orig_nat_census.sh as the script.
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
LANE=${1:-nat_lane}
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
TMPD=$(mktemp -d)
trap 'rm -rf "$TMPD"' EXIT
cp "$REPO/tools/gldraw_trace.c" "$TMPD/gldt_nat.c"
(cd "$TMPD" && patch -s gldt_nat.c "$HERE/gldt_result.patch")
# nat_words.h = cam_words.h minus its closing "};" + nat_extra_words.h + "};"
# EXTRA_WORDS=<file.h>[,<file.h>...] appends more word files (e.g. tools/lane/carlight_extra_words.h) to the set (their entries end with a comma)
python3 - "$HERE/cam_words.h" "$HERE/nat_extra_words.h" "$TMPD/nat_words.h" "${EXTRA_WORDS:-}" <<'PY'
import re, sys
cam, extra, out = sys.argv[1:4]
more = [f for f in sys.argv[4].split(",") if f] if len(sys.argv) > 4 else []
c = open(cam).read().rstrip()
assert c.endswith("};"), "cam_words.h must end with the closing brace of WORDS"
txt = c[:-2] + "\n" + open(extra).read().rstrip() + "\n"
for f in more:
    txt += open(f).read().rstrip() + "\n"
txt += "};\n"
names = re.findall(r'\{"([A-Za-z0-9_]+)",\s*0x[0-9a-f]+', txt)
dup = sorted({n for n in names if names.count(n) > 1})
assert not dup, "duplicate word names: %s" % dup
open(out, "w").write(txt)
print("nat_words.h: %d words" % len(names))
PY
ssh "$RPI" "mkdir -p ~/$LANE/tmp"
scp -q "$HERE/stop_gate.c" "$HERE/stop_hooks.h" "$TMPD/nat_words.h" "$HERE/rand_log.c" "$TMPD/gldt_nat.c" "$RPI:$LANE/"
ssh "$RPI" "export TMPDIR=\$HOME/$LANE/tmp && cd ~/$LANE && gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -DRG_WORDS_H=\\\"nat_words.h\\\" -o nat_gate.so.new stop_gate.c -ldl && mv -f nat_gate.so.new nat_gate.so && gcc -O2 -Wall -shared -fPIC -o gldt_nat.so.new gldt_nat.c -ldl -lpthread -lm && mv -f gldt_nat.so.new gldt_nat.so && gcc -O2 -Wall -funwind-tables -fvisibility=hidden -shared -fPIC -o rand_log.so.new rand_log.c -ldl && mv -f rand_log.so.new rand_log.so && ls -la nat_gate.so gldt_nat.so rand_log.so"
