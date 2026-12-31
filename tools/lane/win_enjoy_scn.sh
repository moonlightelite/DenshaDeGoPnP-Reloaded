#!/bin/bash
# win_enjoy_scn.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# Private copy of win_scn.sh for the Enjoy-mode port (task enjw_run, files C:\Users\<user>\densha\enjw; never touch another agent's processes or
# tasks: check `tasklist` for dgf*.exe first, run only my own EXE name pushed with $HOME/agent_data/win_build/h.sh push LOCAL.exe NAME.exe).
# %ENJW_OUT% is C:\Users\<user>\densha\enjw\out (DGF_SHOT_SWAPS=%ENJW_OUT%\NAME_d:<marks>; the dir is copied to OUTDIR/NAME_d).
set -u
[ $# -ge 4 ] || { sed -n 2,6p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
W=$(mktemp -d)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set ENJW_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/enjw_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist enjw\\out mkdir enjw\\out\r\nif not exist enjw\\out\\%s_d mkdir enjw\\out\\%s_d\r\ndel /q enjw\\out\\%s.ppm enjw\\out\\%s.done 2>nul\r\nset ENJW_OUT=C:\\Users\\<user>\\densha\\enjw\\out\r\ncall enjw\\enjw_env.bat\r\n%s %%ENJW_ARGS%% > enjw\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > enjw\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/enjw_run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\enjw' > /dev/null 2>&1
$H push "$W/enjw_env.bat" enjw/enjw_env.bat
$H push "$W/enjw_run.bat" enjw/enjw_run.bat
$H cmd 'schtasks /Create /TN enjw_run /TR "C:\Users\<user>\densha\enjw\enjw_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run enjw_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\enjw\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\enjw\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "enjw/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "enjw/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/enjw/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
