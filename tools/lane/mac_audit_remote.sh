#!/bin/bash
# mac_audit_remote.sh [clean-crash-reports] - runs ON THE MAC: list what this effort may have left under the real $HOME
# outside $HOME/dgf_lab (newer than the lab's start stamp $HOME/dgf_lab/.stamp_start) and report the lab's size.
# The user's own applications (browsers, Photos, OneDrive, the managed-laptop agents) keep writing under ~/Library all the
# time, so the listing is narrowed: top-level entries of $HOME, and anything under ~/Library whose NAME mentions dgf/lima/mamba/SDL.
# The only strays of this effort are macOS crash-reporter files of our own binaries: ~/Library/Logs/DiagnosticReports/*.ips
# and ~/Library/Application Support/CrashReporter/<name>_<uuid>.plist, written by the OS when a test or the game segfaults (and
# `date`/`rm`/`env` once, when they aborted at start because an inserted dylib was missing). The .ips files are redacted by the OS
# (no lab path inside), so cleaning goes by process name: with "clean-crash-reports" every report newer than the stamp whose process
# name starts with dgf (the game and the unit tests), mac_hello, pz, or is one of date/rm/env, is deleted with its bookkeeping plist.
LAB=$HOME/dgf_lab
STAMP=$LAB/.stamp_start
DR=$HOME/Library/Logs/DiagnosticReports
CRD=$HOME/Library/Application\ Support/CrashReporter
echo "== top-level entries of \$HOME newer than the stamp (outside the lab)"
find "$HOME" -maxdepth 2 -newer "$STAMP" -not -path "$LAB/*" -not -path "$LAB" -not -path "$HOME/Library/*" 2>/dev/null | head -40
ls -la "$HOME/.zsh_history" 2>/dev/null
echo "== ~/Library entries newer than the stamp whose name mentions dgf, lima, mamba, SDL or densha"
find "$HOME/Library" -newer "$STAMP" -not -path "$DR/*" \( -iname '*dgf*' -o -iname '*lima*' -o -iname '*mamba*' -o -iname '*SDL*' -o -iname '*densha*' \) 2>/dev/null | head -40
echo "== crash reports newer than the stamp, by binary"
find "$DR" -newer "$STAMP" -type f 2>/dev/null | sed 's|.*/||' | sed -E 's/-20[0-9][0-9]-.*//' | sort | uniq -c | sort -rn
if [ "${1:-}" = clean-crash-reports ]; then
    n=0; m=0
    for f in $(find "$DR" -newer "$STAMP" -type f 2>/dev/null); do
        b=$(basename "$f" | sed -E 's/-20[0-9][0-9]-.*//')
        case "$b" in
            dgf*|mac_hello*|pz*|date|rm|env)
                rm -f "$f"; n=$((n + 1))
                for p in "$CRD"/${b}_*.plist; do
                    if [ -f "$p" ] && [ "$p" -nt "$STAMP" ]; then rm -f "$p"; m=$((m + 1)); fi
                done;;
        esac
    done
    echo "removed $n crash reports of our binaries and $m CrashReporter bookkeeping plists"
fi
echo "== lab size"
du -sh "$LAB"
du -sh "$LAB"/* "$LAB"/.[a-z]* 2>/dev/null | sort -rh | head -20
