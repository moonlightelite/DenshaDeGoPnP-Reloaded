#!/bin/bash
# orig_result_batch.sh "SPEC" ["SPEC" ...]      or      orig_result_batch.sh @queue [MAXATTEMPTS]
#
# Several orig_result_capture2.sh runs under ONE hold of the RPi5 original-game lock (each run is 7-10 minutes and the lock queue of the
# shared host can be an hour long). SPEC is the argument list of orig_result_capture2.sh in one string: "TAG SEED MODE [GL [VAR=VAL ...]]".
# The runs go one after the other (the capture script itself waits for any foreign dgf to be gone and uses only its own Xvfb/dgf).
# A SPEC starting with '-' only reports a failure; otherwise the batch stops after a failed run.
# A run that returns 20 (the game died during the result lane: the known timing-dependent SIGSEGV of the original after the "No" decision)
# is kept as TAG.failN and retried (MAXTRY, default 3).
#
# "@queue": the specs are popped one at a time from the text file ~/result_lane/queue.txt on the RPi5 (one SPEC per line, # = comment), so the
# list can still be edited (replace the file atomically: write queue.txt.new, mv) while this job waits for the lock. At most MAXATTEMPTS
# (default 4) capture runs, retries included, are made per lock hold: the lock is shared with other agents.
#   tools/lane/result_deploy.sh        # installs the capture script, the libraries and the queue file template
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_batch.sh "w1 Z watch" "-rsZ Z gate"
#   tools/lane/rpi5_orig.sh tools/lane/orig_result_batch.sh @queue 4
set -u
RL=${RL:-$HOME/result_lane}
ROOT=${OUT_ROOT:-$HOME/result_runs}
Q=$RL/queue.txt
attempts=0
MAXA=${2:-4}

run_spec() {   # run_spec SPEC ; sets rc
    local spec=$1 tag try=1
    tag=${spec%% *}
    while :; do
        attempts=$((attempts + 1))
        echo "=== batch run: $spec (attempt $try, run $attempts, $(date '+%F %T'))"
        # shellcheck disable=SC2086
        bash "$RL/orig_result_capture2.sh" $spec < /dev/null
        rc=$?
        echo "=== batch run rc=$rc: $spec ($(date '+%F %T'))"
        if [ $rc -eq 20 ] && [ $try -lt "${MAXTRY:-3}" ] && [ $attempts -lt "$MAXA" ]; then
            mv "$ROOT/$tag" "$ROOT/$tag.fail$try" 2>/dev/null
            try=$((try + 1))
            case "$spec" in *FINISH=*) ;; *) spec="$spec FINISH=1";; esac     # a retry also waits for the rasteriser after every swap
            continue
        fi
        break
    done
}

if [ "${1:-}" = "@queue" ]; then
    while [ $attempts -lt "$MAXA" ]; do
        spec=$(grep -v -E '^[[:space:]]*(#|$)' "$Q" 2>/dev/null | head -1)
        [ -n "$spec" ] || { echo "=== queue empty"; break; }
        # pop exactly that line (the first non-comment line)
        awk -v s="$spec" 'BEGIN{d=0} { if (!d && $0 == s) { d=1; next } print }' "$Q" > "$Q.new" && mv -f "$Q.new" "$Q"
        soft=0
        case "$spec" in -*) soft=1; spec=${spec#-};; esac
        run_spec "$spec"
    done
    echo "=== batch finished ($attempts capture runs)"
    exit 0
fi

for spec in "$@"; do
    soft=0
    case "$spec" in -*) soft=1; spec=${spec#-};; esac
    run_spec "$spec"
    if [ $rc -ne 0 ] && [ $soft = 0 ]; then echo "=== batch stops after a failed run"; exit $rc; fi
done
echo "=== batch finished"
