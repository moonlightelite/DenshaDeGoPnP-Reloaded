#!/bin/bash
# swf_winpix.sh HOLD AUTOSTART [EXE] [SUFFIX] [EXTRA ENV]: PIXEL frames of the port on the Windows PC for the captures of a hold (a fast proxy while the RPi5 render slots are queued: the draw-stream census needs the RPi5 recorder).
#   pass 1: the natural replay with the plan's env (render skipping, ring windows) and the GPU on: the console's [nat] lines give the swap of every built frame
#   pass 2: the same run with DGF_SHOT_SWAPS = the swaps of the capture rows +- 2 -> sw_NNNNN.ppm in /code/lane_wt/swf/winpix/HOLD/ (the census scratch layout; a copy of tools/lane/win_swf.sh with another task name and directory (cov2 .. cov4) runs a second hold at the same time)
set -eu
HOLD=$1; AUTO=$2; EXE=${3:-swf_dgf1.exe}; SUF=${4:-}; PIXEXTRA=${5:-}
RUN=/code/lane_wt/swf/orig/$HOLD
H=$HOME/agent_data/win_build/h.sh
cd /code/densha_de_go_reimplementation/.claude/worktrees/agent-a62f4af62fd7e9f62
ENVTXT=$(cat $RUN/plan/env.txt)
LV=lever_$HOLD.txt
$H push $RUN/plan/lever.txt swf/$LV
BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_NAT_WEATHER=1 DGF_START_TRACE=1 DGF_LEVER_REPLAY=C:\\Users\\<user>\\densha\\swf\\$LV"
mkdir -p /code/lane_wt/swf/winpix/$HOLD
if [ ! -f /code/lane_wt/swf/winpix/$HOLD/p1/${HOLD}_px1.console.txt ]; then
  # pass 1 ends 700 sim frames after the original's last timeline row (L - f_off of plan.json)
  EXIT1=$(python3 -c "
import csv, json, sys
p = json.load(open('$RUN/plan/plan.json'))
last = int(list(csv.DictReader(open('$RUN/timeline.csv')))[-1]['L'])
print(last - int(p['f_off']) + 700)")
  tools/lane/win_swf.sh ${HOLD}_px1 $EXE "$BASE $ENVTXT DGF_EXIT_AFTER=$EXIT1" "$AUTO -debugdata" /code/lane_wt/swf/winpix/$HOLD/p1 3000 > /code/lane_wt/swf/winpix/$HOLD/p1.out 2>&1
fi
# the plan's env with DGF_EXIT_AFTER (the last capture's sim frame + 700, from the pass-1 trace): without it the port plays on past the original's data to the 3000 s timeout
python3 tools/lane/nat_plan.py "$RUN" --out "$RUN/plan" --port-trace /code/lane_wt/swf/winpix/$HOLD/p1/${HOLD}_px1.console.txt > /dev/null
ENVTXT=$(cat $RUN/plan/env.txt)
MARKS=$(CAPFILTER=${CAPFILTER:-} MARGIN=${MARGIN:-2} python3 - "$HOLD" <<'PY'
import json, os, re, sys
hold = sys.argv[1]
plan = json.load(open("/code/lane_wt/swf/orig/%s/plan/plan.json" % hold))
swap = {}
for ln in open("/code/lane_wt/swf/winpix/%s/p1/%s_px1.console.txt" % (hold, hold), errors="replace"):
    m = re.search(r"\[nat\] f=(\d+) swap=(\d+) seg=(-?\d+) j=(\d+) ", ln)
    if m:
        swap[(int(m.group(3)), int(m.group(4)))] = int(m.group(2))
marks = []
for c in plan["captures"]:
    S = swap.get((c["seg"], c["j"]))
    print(c["tag"], "seg", c["seg"], "j", c["j"], "swap", S, file=sys.stderr)
    if S is not None and c["tag"].startswith(os.environ.get("CAPFILTER", "")):
        mg = int(os.environ.get("MARGIN", "2"))   # MARGIN: swaps around each capture (the replay of a stop window can be several frames off)
        marks += list(range(S - mg, S + mg + 1))
print(",".join(str(m) for m in sorted(set(marks))))
PY
)
echo "marks: $MARKS"
tools/lane/win_swf.sh ${HOLD}_px2$SUF $EXE "$BASE $ENVTXT $PIXEXTRA DGF_SHOT_SWAPS=%SWF_OUT%\\${HOLD}_px2${SUF}_d:$MARKS" "$AUTO -debugdata" /code/lane_wt/swf/winpix/$HOLD/p2$SUF 3000 > /code/lane_wt/swf/winpix/$HOLD/p2$SUF.out 2>&1
ls /code/lane_wt/swf/winpix/$HOLD/p2$SUF/${HOLD}_px2${SUF}_d | head -3
