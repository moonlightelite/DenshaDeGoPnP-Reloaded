#!/bin/bash
# run_one.sh SET VARIANT HOLD
# One replay of HOLD (SET = ATTR or FULL: the tables of holds_fx.sh; SET = OSK: the Osaka autodrive scenario, HOLD ignored) on the Windows tree $WIN_ROOT\fx\trees\VARIANT\Data (VARIANT ARM = the lane's ARM Data).
# Result $FX/win_runs/<set>_<hold>_<variant>/ ; skipped when its .done exists; waits for $FX/abl/VARIANT.ready (compose.sh) for an ablation variant.
# Several runs may be started at once (xargs -P 2 over a list of "SET VARIANT HOLD" lines); the Windows machine is the bottleneck (about 45 swaps per second in total).
HERE=$(cd "$(dirname "$0")" && pwd)
source "$HERE/holds_fx.sh"
FXW=${FX:?}
SET=$1; VAR=$2; HOLD=$3
[ "$SET" = OSK ] && exec bash "$HERE/run_osk.sh" "$VAR"
if [ "$VAR" != ARM ] && [ "$VAR" != PACK ]; then until [ -e "$FXW/abl/$VAR.ready" ]; do sleep 10; done; fi
if [ "$SET" = ATTR ]; then T=("${HOLDS_ATTR[@]}"); else T=("${HOLDS_FULL[@]}"); fi
for h in "${T[@]}"; do
  set -- $h
  [ "$1" = "$HOLD" ] || continue
  N=${SET,,}_${HOLD}_${VAR}
  OUT=$FXW/win_runs
  [ -s "$OUT/$N/$N.done" ] && { echo "$N already done"; exit 0; }
  T0=$(date +%s)
  OUTBASE=$OUT TMO=${TMO:-4000} "$HERE/win_hold_fx.sh" "$N" "$2" "$3" "$VAR" "$4" "$5" > "$FXW/logs/run_$N.out" 2>&1
  echo "$N wall $(( $(date +%s) - T0 )) s: $(head -1 "$FXW/logs/run_$N.out") $(tail -1 "$FXW/logs/run_$N.out")" | tee -a "$FXW/logs/runs.log"
  grep -q "^done: 0" "$FXW/logs/run_$N.out" && echo ok > "$OUT/$N/$N.done"
  exit 0
done
echo "unknown hold $HOLD"
