#!/bin/bash
# win_fv.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
# FV's own copy of win_nat.sh: own task fv_run, own directory C:\Users\<user>\densha\fv (out in fv\out); %FV_OUT% = fv\out.
# EXE is a file already in C:\Users\<user>\densha (own copy). Never replaces dgf_g.exe.
set -u
[ $# -ge 4 ] || { sed -n 2,5p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
D=fv
W=$(mktemp -d -p /code/pc_assets/fv_work/tmp)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set FV_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/fv_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist fv\\out mkdir fv\\out\r\nif not exist fv\\out\\%s_d mkdir fv\\out\\%s_d\r\ndel /q fv\\out\\%s.ppm fv\\out\\%s.done 2>nul\r\nset FV_OUT=C:\\Users\\<user>\\densha\\fv\\out\r\ncall fv\\fv_env.bat\r\n%s %%FV_ARGS%% > fv\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > fv\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/fv_run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\fv' > /dev/null 2>&1
$H push "$W/fv_env.bat" $D/fv_env.bat
$H push "$W/fv_run.bat" $D/fv_run.bat
$H cmd 'schtasks /Create /TN fv_run /TR "C:\Users\<user>\densha\fv\fv_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run fv_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\fv\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\fv\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "$D/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "$D/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 600 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/fv/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* 2>/dev/null | head -5
echo "frames: $(ls "$OUTDIR/${NAME}_d" 2>/dev/null | wc -l)"
