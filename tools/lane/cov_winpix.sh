#!/bin/bash
# cov_winpix.sh HOLD AUTOSTART [EXE] [SUFFIX] [EXTRA ENV]: PIXEL frames of the port on the Windows PC for the captures of a hold (a fast proxy while the RPi5 render slots are queued: the draw-stream census needs the RPi5 recorder).
#   pass 1: the natural replay with the plan's env (render skipping, ring windows) and the GPU on: the console's [nat] lines give the swap of every built frame
#   pass 2: the same run with DGF_SHOT_SWAPS = the swaps of the capture rows +- 2 -> sw_NNNNN.ppm in /code/lane_wt/cov/winpix/HOLD/ (the census scratch layout; a copy of tools/lane/win_cov.sh with another task name and directory (cov2 .. cov4) runs a second hold at the same time)
set -eu
HOLD=$1; AUTO=$2; EXE=${3:-cov_dgf5.exe}; SUF=${4:-}; PIXEXTRA=${5:-}
RUN=/code/lane_wt/cov/orig/$HOLD
H=$HOME/agent_data/win_build/h.sh
cd /code/densha_de_go_reimplementation/.claude/worktrees/agent-a71e78b3223dcc365
ENVTXT=$(cat $RUN/plan/env.txt)
LV=lever_$HOLD.txt
$H push $RUN/plan/lever.txt cov/$LV
BASE="DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=16 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_NAT_TRACE=1 DGF_START_TRACE=1 DGF_LEVER_REPLAY=C:\\Users\\<user>\\densha\\cov\\$LV"
mkdir -p /code/lane_wt/cov/winpix/$HOLD
if [ ! -f /code/lane_wt/cov/winpix/$HOLD/p1/${HOLD}_px1.console.txt ]; then
  tools/lane/win_cov.sh ${HOLD}_px1 $EXE "$BASE $ENVTXT" "$AUTO -debugdata" /code/lane_wt/cov/winpix/$HOLD/p1 3000 > /code/lane_wt/cov/winpix/$HOLD/p1.out 2>&1
fi
MARKS=$(python3 - "$HOLD" <<'PY'
import json, re, sys
hold = sys.argv[1]
plan = json.load(open("/code/lane_wt/cov/orig/%s/plan/plan.json" % hold))
swap = {}
for ln in open("/code/lane_wt/cov/winpix/%s/p1/%s_px1.console.txt" % (hold, hold), errors="replace"):
    m = re.search(r"\[nat\] f=(\d+) swap=(\d+) seg=(-?\d+) j=(\d+) ", ln)
    if m:
        swap[(int(m.group(3)), int(m.group(4)))] = int(m.group(2))
marks = []
for c in plan["captures"]:
    S = swap.get((c["seg"], c["j"]))
    print(c["tag"], "seg", c["seg"], "j", c["j"], "swap", S, file=sys.stderr)
    if S is not None:
        marks += list(range(S - 2, S + 3))
print(",".join(str(m) for m in sorted(set(marks))))
PY
)
echo "marks: $MARKS"
tools/lane/win_cov.sh ${HOLD}_px2$SUF $EXE "$BASE $ENVTXT $PIXEXTRA DGF_SHOT_SWAPS=%COV_OUT%\\${HOLD}_px2${SUF}_d:$MARKS" "$AUTO -debugdata" /code/lane_wt/cov/winpix/$HOLD/p2$SUF 3000 > /code/lane_wt/cov/winpix/$HOLD/p2$SUF.out 2>&1
ls /code/lane_wt/cov/winpix/$HOLD/p2$SUF/${HOLD}_px2${SUF}_d | head -3
