#!/bin/bash
# playtest_diagrams.sh — run every non-tutorial diagram of a line through the
# autodrive and collect the pass/fail markers. Usage:
#   playtest_diagrams.sh LINE FIRST_ROW LAST_ROW [WINDOW_SECONDS]
# Outputs per row: the boot line (the diagram id, the stops), the routefail
# count, the arrival count, the walk phases, the exit state.
set -u
LINE=${1:?line}
FIRST=${2:?first row}
LAST=${3:?last row}
WINDOW=${4:-300}
OUT=/tmp/playtest_l${LINE}
mkdir -p "$OUT"
cd $HOME/code/densha_de_go_reimplementation/build || exit 2
for ROW in $(seq "$FIRST" "$LAST"); do
    LOG=$OUT/row${ROW}.log
    pkill -f "./dgf " 2>/dev/null; sleep 1
    DGF_AUTODRIVE=1 DGF_ARRIVE_DBG=1 SDL_AUDIODRIVER=dummy DISPLAY=:0 \
        timeout "$WINDOW" ./dgf -autostart=${LINE}:${ROW} -undead \
        $HOME/code/dgtyp3zzzz.tar/Data > "$LOG" 2>&1
    RC=$?
    BOOT=$(grep -m1 "^autostart:" "$LOG" | head -c 100)
    RUN=$(grep -m1 "Run started" "$LOG" | head -c 130)
    FAILS=$(grep -cE "routefail" "$LOG")
    ARRIVES=$(grep -cE "\[arrive\]" "$LOG")
    SEG=$(grep -cE "Segmentation|SIGSEGV|SIGABRT" "$LOG")
    STUCK=$(grep -cE "\[srmode\] -1 -1" "$LOG")
    FINAL=$(tail -2 "$LOG" | head -1 | head -c 90)
    DONE=$(grep -cE "Result screen done" "$LOG")
    echo "row=${ROW} rc=${RC} fails=${FAILS} arrives=${ARRIVES} seg=${SEG} done=${DONE} | ${BOOT} | ${FINAL}"
done
