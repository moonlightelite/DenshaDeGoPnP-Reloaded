#!/bin/bash
# win_shimaudit.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# One scripted scenario on the user's Windows PC, with MY OWN files and task name (shimaudit_run, directory C:\\Users\\<user>\\densha\\shimaudit; the shared win_seq.sh task sq_run collides with other agents; never touch another agent's processes or
# tasks: check `tasklist` for dgf*.exe first). EXE is a file already in C:\Users\<user>\densha (push it with
# $HOME/agent_data/win_build/h.sh push LOCAL.exe NAME.exe; build it with tools/build_windows.sh). The ENV words are `set`
# lines in a batch file; %SHA_OUT% is C:\Users\<user>\densha\shimaudit\out (put DGF_SHOT=%SHA_OUT%\NAME.ppm and
# DGF_SHOT_SWAPS=%SHA_OUT%\NAME_d:<marks> there; the swap dir is created and copied to OUTDIR/NAME_d), DGF_EXIT_AFTER=<loops> ends the game.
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
  echo "set SHA_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/shimaudit_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist shimaudit\\out mkdir shimaudit\\out\r\nif not exist shimaudit\\out\\%s_d mkdir shimaudit\\out\\%s_d\r\ndel /q shimaudit\\out\\%s.ppm shimaudit\\out\\%s.done 2>nul\r\nset SHA_OUT=C:\\Users\\<user>\\densha\\shimaudit\\out\r\ncall shimaudit\\shimaudit_env.bat\r\n%s %%SHA_ARGS%% > shimaudit\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > shimaudit\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/shimaudit_run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\shimaudit' > /dev/null 2>&1
$H push "$W/shimaudit_env.bat" shimaudit/shimaudit_env.bat
$H push "$W/shimaudit_run.bat" shimaudit/shimaudit_run.bat
$H cmd 'schtasks /Create /TN shimaudit_run /TR "C:\Users\<user>\densha\shimaudit\shimaudit_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run shimaudit_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\shimaudit\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\shimaudit\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "shimaudit/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "shimaudit/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/shimaudit/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
