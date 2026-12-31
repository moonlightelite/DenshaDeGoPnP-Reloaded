#!/bin/bash
# rpi5_physics_trace.sh TAG PROBE.csv OUT.csv [FORMATION JOSYARITSU]
#
# Replay the (frame, notch, brake) inputs of an original-game probe (tools/lane/orig_physics_probe.sh -> probe.csv; only the live rows,
# gc == 1) through the lane build of dgf_physics_trace (built by rpi5_build.sh TAG ... dgf_physics_trace) on the RPi5 and write the
# per-frame trace to OUT.csv. Default formation 23 / Josyaritsu 80 = Yamanote diagram 01 at Osaki (the original reads
# TrnFormation_=23, Josyaritsu_=80, TrnAllWeight=394.612 there).
#   python3 tools/lane/physics_compare.py PROBE.csv OUT.csv --units
set -eu
[ $# -ge 3 ] || { sed -n 2,11p "$0"; exit 2; }
TAG=$1; PROBE=$2; OUT=$3; FORM=${4:-23}; JOSY=${5:-80}
RPI=${RPI:-<user>@<lan-host-1>}
TMP=$(mktemp -d)
python3 -I - "$PROBE" "$TMP/inputs.csv" <<'PY'
import csv, sys
rows = [r for r in csv.DictReader(open(sys.argv[1])) if r["gc"] == "1"]
with open(sys.argv[2], "w", newline="") as f:
    w = csv.writer(f, lineterminator="\n")
    w.writerow(["frame", "notch", "brake"])
    for r in rows:
        w.writerow([r["frame"], r["notch"], r["brake"]])
print("%d live rows" % len(rows), file=sys.stderr)
PY
scp -q "$TMP/inputs.csv" "$RPI:impl_lane/$TAG/inputs_$$.csv"
ssh "$RPI" "cd ~/impl_lane/$TAG/build && ./dgf_physics_trace $FORM $JOSY ~/impl_lane/$TAG/inputs_$$.csv; rm -f ~/impl_lane/$TAG/inputs_$$.csv" > "$OUT"
rm -rf "$TMP"
echo "wrote $OUT ($(wc -l < "$OUT") lines)"
