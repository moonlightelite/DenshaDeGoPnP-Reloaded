#!/bin/bash
# win_evs.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# One scripted scenario on the user's Windows PC, with MY OWN files and task name (evs_run, directory C:\\Users\\<user>\\densha\\evs; the shared win_seq.sh task sq_run collides with other agents; never touch another agent's processes or
# tasks: check `tasklist` for dgf*.exe first). EXE is a file already in C:\Users\<user>\densha (push it with
# $HOME/agent_data/win_build/h.sh push LOCAL.exe NAME.exe; build it with tools/build_windows.sh). The ENV words are `set`
# lines in a batch file; %EVS_OUT% is C:\Users\<user>\densha\evs\out (put DGF_SHOT=%EVS_OUT%\NAME.ppm and
# DGF_SHOT_SWAPS=%EVS_OUT%\NAME_d:<marks> there; the swap dir is created and copied to OUTDIR/NAME_d), DGF_EXIT_AFTER=<loops> ends the game.
# Same words as mac_scn.sh / rpi_scn.sh (DGF_KEYSCRIPT, DGF_MENU_STEP, DGF_AUTODRIVE, DGF_TELEPORT ...). The console log is copied to
# OUTDIR/NAME.console.txt. Needs the key $HOME/.ssh/id_windows (the lane convention); no password is stored.
set -u
[ $# -ge 4 ] || { sed -n 2,12p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
W=$(mktemp -d)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set EVS_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/evs_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist evs\\out mkdir evs\\out\r\nif not exist evs\\out\\%s_d mkdir evs\\out\\%s_d\r\ndel /q evs\\out\\%s.ppm evs\\out\\%s.done 2>nul\r\nset EVS_OUT=C:\\Users\\<user>\\densha\\evs\\out\r\ncall evs\\evs_env.bat\r\n%s %%EVS_ARGS%% > evs\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > evs\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/evs_run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\evs' > /dev/null 2>&1
$H push "$W/evs_env.bat" evs/evs_env.bat
$H push "$W/evs_run.bat" evs/evs_run.bat
$H cmd 'schtasks /Create /TN evs_run /TR "C:\Users\<user>\densha\evs\evs_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run evs_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\evs\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\evs\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "evs/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "evs/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/evs/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
