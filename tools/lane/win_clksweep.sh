#!/bin/bash
# win_clksweep.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# One scripted scenario of the clock regression sweep (2026-11-10) on the user's Windows PC, with MY OWN files and a task per scenario
# (clksweep_NAME; never touch another agent's processes or tasks: check `tasklist` for dgf*.exe first). EXE is a file already in
# C:\Users\<user>\densha (push it with $HOME/agent_data/win_build/h.sh push LOCAL.exe NAME.exe; build it with tools/build_windows.sh;
# never replace the owner's dgf_g.exe). The ENV words are `set` lines in a batch file; %CLKSWEEP_OUT% is C:\Users\<user>\densha\clksweep\out
# (put DGF_SHOT=%CLKSWEEP_OUT%\NAME.ppm and DGF_SHOT_SWAPS=%CLKSWEEP_OUT%\NAME_d:<marks> there; the swap dir is created and copied to
# OUTDIR/NAME_d), DGF_EXIT_AFTER=<loops> ends the game. The console log is copied to OUTDIR/NAME.console.txt, also while the run goes
# (OUTDIR/NAME.live.txt every 60 s) so a long lap can be read before it ends. The run's output is deleted on the PC after the copy.
# STOPPAT="Route complete" (env of this script): the game is stopped (taskkill of EXE, my own image name) once the console holds that text.
# Needs the key $HOME/.ssh/id_windows (the lane convention); no password is stored.
set -u
[ $# -ge 4 ] || { sed -n 2,14p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
TASK=clksweep_$NAME
W=$(mktemp -d)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set CLKSWEEP_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/clksweep_$NAME.env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist clksweep\\out mkdir clksweep\\out\r\nif not exist clksweep\\out\\%s_d mkdir clksweep\\out\\%s_d\r\ndel /q clksweep\\out\\%s.ppm clksweep\\out\\%s.done 2>nul\r\nset CLKSWEEP_OUT=C:\\Users\\<user>\\densha\\clksweep\\out\r\nset PATH=C:\\Users\\<user>\\densha\\clksweep;%%PATH%%\r\ncall clksweep\\clksweep_%s.env.bat\r\n%s %%CLKSWEEP_ARGS%% > clksweep\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > clksweep\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/clksweep_$NAME.run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\clksweep' > /dev/null 2>&1
$H push "$W/clksweep_$NAME.env.bat" clksweep/clksweep_$NAME.env.bat
$H push "$W/clksweep_$NAME.run.bat" clksweep/clksweep_$NAME.run.bat
$H cmd "schtasks /Create /TN $TASK /TR \"C:\\Users\\<user>\\densha\\clksweep\\clksweep_$NAME.run.bat\" /SC ONCE /ST 23:59 /IT /F" > /dev/null
$H run "$TASK" > /dev/null
t0=$(date +%s); tl=$t0
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\clksweep\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\clksweep\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  if [ -n "${STOPPAT:-}" ] && $H cmd "findstr /C:\"$STOPPAT\" C:\\Users\\<user>\\densha\\clksweep\\out\\$NAME.console.txt" 2>/dev/null | grep -q .; then
    sleep 3; echo "STOPPAT: $STOPPAT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break
  fi
  if [ $(( $(date +%s) - tl )) -ge 60 ]; then tl=$(date +%s); $H pull "clksweep/out/$NAME.console.txt" "$OUTDIR/$NAME.live.txt" 2>/dev/null; fi
  sleep 5
done
sleep 2
$H pull "clksweep/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "clksweep/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/clksweep/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
$H cmd "schtasks /Delete /TN $TASK /F" > /dev/null 2>&1
rm -f "$OUTDIR/$NAME.live.txt"
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
