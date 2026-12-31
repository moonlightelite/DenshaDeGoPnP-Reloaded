#!/bin/bash
# aar_val_orig.sh TREE [TREE ...]        (RUN THROUGH rpi5_orig.sh: it holds the original-game mutex for the whole call)
#
# The ORIGINAL ARM dgf on one or more PC-rebuilt Data trees (RPi5): title -> Top Menu -> Yamanote diagram 01 -> route select ->
# Start Check -> departure -> a short drive (orig_inplay_robust.sh: PROGRESS_M metres with mid-drive captures at SNAPS, then a
# standstill capture).  Keep one call under ~30 minutes (one tree takes ~6-9 min under load).
#
# Each TREE is a directory ~/aarval/TREE/Data (a hard-link tree, see tools/pc_assets/aar/val_trees.py).  The game directory is
# ~/aarval/orig_TREE with a COPY of the dgf binary (not a symlink: the game finds ./Data next to its own executable) and Data ->
# the tree.  IMPORTANT: the original reads its *.aar archives NOT from ./Data but through /var/lib/save/../Data (= /var/lib/Data, a
# root-owned symlink to the lane's ARM Data, shared by every agent; only the *.atx / cddata / asn files come from ./Data).  Every run
# therefore goes through a private user+mount namespace (`unshare -Urm`) in which the tree is bind-mounted over the directory that
# symlink points to: nothing outside the process tree sees it, no shared file is changed.  The check prints how many of the *.aar
# files seen through that path are the tree's own inodes.  The run goes under `strace -f --seccomp-bpf -e trace=openat` (exit status and every file open: which archives were
# loaded, which opens failed) through a private copy of run-dgf.sh.  Checks per run: the game's cwd and the opened Data files
# resolve into ~/aarval/TREE/Data (else the run is flagged "NOT THE TREE").  Nothing but exact recorded PIDs is ever signalled.
#
# Environment: PROGRESS (metres of the short drive, default 0 = stand at the Osaki platform after the departure intro: the start flow is what
# a flaky key sequence under load can lose; 300 adds a drive), SNAPS (mid-drive capture marks, default none), ORIG_TS (timing
# scale of orig_inplay_robust.sh, default 3), HOLD_MAX_S (the call stops starting trees when ~PER_TREE_S=780 s would not fit in this
# budget, default 1800 s: holds of the shared mutex stay below 35 min), LIVE_TMO (seconds to wait for the run to go live after the departure, default 600: a
# loaded RPi5 needs minutes to load the map; orig_inplay_robust.sh's own default is 150), OUT_ROOT (default ~/aarval/orig_runs), BASEDIR (default ~/aarval).
# Results per tree in OUT_ROOT/TREE/: orig_TREE.png (stopped frame), orig_TREE_at<N>.png (moving), drive.log, strace.txt,
# summary.txt (rc, crash signal, opened-file census).   Copy back with scp.
set -u
[ $# -ge 1 ] || { sed -n 2,19p "$0"; exit 2; }
BASEDIR=${BASEDIR:-$HOME/aarval}
OUT_ROOT=${OUT_ROOT:-$BASEDIR/orig_runs}
PROGRESS=${PROGRESS:-0}
SNAPS=${SNAPS:--}
export ORIG_TS=${ORIG_TS:-3}
ORIG_BIN=${ORIG_BIN:-$HOME/dgf_orig_run/dgf}
PORT_DIR_SRC=${PORT_DIR_SRC:-$HOME/dgf-port/port}
ROBUST=$BASEDIR/bin/orig_inplay_robust.sh
mkdir -p "$BASEDIR/bin" "$BASEDIR/port" "$OUT_ROOT"
[ -x "$ROBUST" ] || { echo "error: $ROBUST missing (scp tools/lane/orig_inplay_robust.sh there)" >&2; exit 2; }
if pgrep -x dgf >/dev/null; then echo "error: a dgf is already running (pid $(pgrep -x dgf | head -1)); not touching it" >&2; exit 3; fi

# private launcher: the stock run-dgf.sh with the final exec under strace
if [ ! -f "$BASEDIR/port/run-dgf.sh" ] || ! grep -q AARVAL_STRACE "$BASEDIR/port/run-dgf.sh"; then
    sed -e 's|^exec env \\|exec ${AARVAL_STRACE:-} env \\|' "$PORT_DIR_SRC/run-dgf.sh" > "$BASEDIR/port/run-dgf.sh.tmp"
    mv "$BASEDIR/port/run-dgf.sh.tmp" "$BASEDIR/port/run-dgf.sh"; chmod +x "$BASEDIR/port/run-dgf.sh"
    sed -i '1a # AARVAL_STRACE: optional command prefix (strace) for the final exec' "$BASEDIR/port/run-dgf.sh"
fi
ln -sfn "$PORT_DIR_SRC/stubs" "$BASEDIR/port/stubs"
ln -sfn "$PORT_DIR_SRC/libdgf_shim.so" "$BASEDIR/port/libdgf_shim.so"
grep -q 'AARVAL_STRACE:-} env' "$BASEDIR/port/run-dgf.sh" || { echo "error: launcher patch failed" >&2; exit 2; }

HOLD_T0=$(date +%s); HOLD_MAX_S=${HOLD_MAX_S:-1800}; PER_TREE_S=${PER_TREE_S:-780}
for T in "$@"; do
    if [ $(( $(date +%s) - HOLD_T0 + PER_TREE_S )) -gt "$HOLD_MAX_S" ]; then echo "RESULT $T status=skipped (hold budget ${HOLD_MAX_S}s: a tree takes ~${PER_TREE_S}s; queue it again)"; continue; fi
    case "$T" in *[!A-Za-z0-9_.-]*|"") echo "bad tree name '$T'" >&2; continue;; esac
    TREE=$BASEDIR/$T/Data
    [ -d "$TREE" ] || { echo "RESULT $T status=notree"; continue; }
    GD=$BASEDIR/orig_$T
    rm -rf "$GD"; mkdir -p "$GD"
    cp "$ORIG_BIN" "$GD/dgf"; chmod +x "$GD/dgf"
    ln -s "$TREE" "$GD/Data"
    OUT=$OUT_ROOT/$T
    rm -rf "$OUT"; mkdir -p "$OUT"
    t0=$(date +%s)
    # background verifier: at ~110 s the game must have its cwd in GD and mmaps / fds inside the tree
    (
        for i in $(seq 1 100); do P=$(pgrep -x dgf | head -1); [ -n "$P" ] && break; sleep 2; done
        [ -n "$P" ] || exit 0
        echo "$P" > "$OUT/game.pid"
        sleep 110
        [ -d "/proc/$P" ] || exit 0
        { echo "cwd=$(readlink /proc/$P/cwd)"; echo "exe=$(readlink /proc/$P/exe)";
          echo "bind mounts in the game's namespace: $(grep -c "$(readlink -f /var/lib/save/../Data)" /proc/$P/mountinfo 2>/dev/null)"; } > "$OUT/verify_tree.txt"
    ) &
    VER=$!
    AARTARGET=$(readlink -f /var/lib/save/../Data)
    cat > "$OUT/ns_run.sh" <<NS
#!/bin/bash
# runs inside the private namespace
mount --bind "$TREE" "$AARTARGET" || { echo "bind mount failed" > "$OUT/verify_ns.txt"; exit 90; }
n=0; m=0
for f in "$TREE"/*.aar; do b=\$(basename "\$f"); m=\$((m+1)); [ "\$(stat -c %i "/var/lib/save/../Data/\$b" 2>/dev/null)" = "\$(stat -c %i "\$f")" ] && n=\$((n+1)); done
echo "aar files seen through /var/lib/save/../Data that are the tree's own: \$n of \$m (bind target $AARTARGET)" > "$OUT/verify_ns.txt"
[ "\$n" = "\$m" ] || exit 91
export ROUTE_MULTI="${ROUTE_MULTI:-}" TARGETS="${TARGETS:--}" LINE="${LINE:-0}" ROW="${ROW:-1}" LEGSTART="${LEGSTART:-1}" FRZ="${FRZ:--}" BASEDIR="$BASEDIR" OUT_ROOT="$OUT_ROOT" GAME_DIR="$GD" PORT_DIR="$BASEDIR/port" START_ATTEMPTS="${START_ATTEMPTS:-4}" LIVE_TMO="${LIVE_TMO:-600}" ORIG_DRIVE_TMO="${ORIG_DRIVE_TMO:-420}"
export AARVAL_STRACE="strace -f --seccomp-bpf -tt -o $OUT/strace.txt -e trace=openat,exit_group,kill,tgkill,tkill"
if [ -n "${ROUTE_MULTI:-}" ]; then
exec bash "$BASEDIR/bin/orig_route_multi.sh" "${TARGETS:--}" "$T" "${LINE:-0}" "${ROW:-1}" "${LEGSTART:-1}" 0 "${FRZ:--}"
else
exec bash "$ROBUST" "$PROGRESS" 0 "$T" 16.5 "$SNAPS"
fi
NS
    unshare -Urm bash "$OUT/ns_run.sh" > "$OUT/runner.log" 2>&1
    RC=$?
    wait "$VER" 2>/dev/null
    # robust.sh wrote into $OUT_ROOT/$T (TAG = tree name)
    {
        echo "tree=$T rc=$RC secs=$(( $(date +%s) - t0 ))"
        cat "$OUT/verify_ns.txt" "$OUT/verify_tree.txt" 2>/dev/null
        if [ -s "$OUT/strace.txt" ]; then
            echo "strace: $(wc -l < "$OUT/strace.txt") lines"
            echo "killed/exit: $(grep -E 'exit_group|SIGSEGV|SIGABRT|SIGBUS|SIGILL|killed by' "$OUT/strace.txt" | tail -3 | tr '\n' ' ')"
            echo "opened under the tree (successful, distinct): $(grep -F "$BASEDIR/$T/Data" "$OUT/strace.txt" | grep -v ENOENT | grep -o '"[^"]*"' | sort -u | wc -l)"
            echo "opened .aar/.atx (distinct): $(grep -E '\.(aar|atx)"' "$OUT/strace.txt" | grep -v ENOENT | grep -o '[A-Za-z0-9_]*\.\(aar\|atx\)' | sort -u | wc -l)"
            echo "failed opens under Data/ (ENOENT):"
            grep -E 'ENOENT' "$OUT/strace.txt" | grep -E 'Data/|\.\./Data|\.aar|\.atx|cddata' | grep -o '"[^"]*"' | sort | uniq -c | sort -rn | head -15
        fi
        tail -3 "$OUT/drive.log" 2>/dev/null
    } > "$OUT/summary.txt"
    cat "$OUT/summary.txt"
    echo "RESULT $T rc=$RC"
    # kill leftovers by exact recorded pid only
    if [ -s "$OUT/game.pid" ]; then P=$(cat "$OUT/game.pid"); [ -d "/proc/$P" ] && tr '\0' '\n' < /proc/$P/environ 2>/dev/null | grep -q "DGF_DIR=$GD" && kill "$P" 2>/dev/null; fi
    sleep 5
done
