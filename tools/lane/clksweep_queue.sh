#!/bin/bash
# clksweep_queue.sh QUEUEFILE OUTDIR [EXE]
#
# Runs the scenarios listed in QUEUEFILE one after the other on the Windows PC (tools/lane/win_clksweep.sh) and checks each console log with
# tools/lane/clock_visible_check.py (the summary line + the findings go to OUTDIR/NAME.check.txt, one line per scenario to OUTDIR/queue.summary).
# One scenario per line, fields separated by `|`:   NAME|ENV words|GAME ARGS|TIMEOUT_S|STOPPAT|CHECK FLAGS
# New lines may be appended while the queue runs; the line `END` stops it. Lines starting with # are skipped. A scenario whose NAME already has a
# console file in OUTDIR is skipped (re-queue it by deleting the file).
set -u
Q=$1; OUT=$2; EXE=${3:-dgf_sweep2.exe}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
n=0
while :; do
  n=$((n + 1))
  line=$(sed -n "${n}p" "$Q")
  if [ -z "$line" ]; then n=$((n - 1)); sleep 10; continue; fi
  case "$line" in
    END) echo "queue end" >> "$OUT/queue.summary"; break;;
    \#*) continue;;
  esac
  IFS='|' read -r NAME ENVW GARGS TMO STOPPAT CHK <<< "$line"
  [ -e "$OUT/$NAME.console.txt" ] && continue
  echo "$(date +%T) start $NAME" >> "$OUT/queue.summary"
  STOPPAT="$STOPPAT" "$HERE/win_clksweep.sh" "$NAME" "$EXE" "$ENVW" "$GARGS" "$OUT" "${TMO:-600}" > "$OUT/$NAME.run.log" 2>&1
  python3 -I "$HERE/clock_visible_check.py" "$OUT/$NAME.console.txt" $CHK > "$OUT/$NAME.check.txt" 2>&1
  echo "$(date +%T) $NAME: $(head -1 "$OUT/$NAME.check.txt")" >> "$OUT/queue.summary"
done
