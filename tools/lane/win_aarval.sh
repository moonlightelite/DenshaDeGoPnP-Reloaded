#!/bin/bash
# win_aarval.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# A private copy of win_scn.sh for the progressive aar integration tests (own directory WIN_ROOT\aarv, own task aarv_run; never touch
# another agent's processes or tasks: check `tasklist` for dgf*.exe first). EXE is a file already in WIN_ROOT (push it with
# `$WIN_H push LOCAL.exe NAME.exe`; build it with tools/build_windows.sh). The ENV words are `set` lines in a batch file; %AARV_OUT% is
# WIN_ROOT\aarv\out (put DGF_SHOT=%AARV_OUT%\NAME.ppm and DGF_SHOT_SWAPS=%AARV_OUT%\NAME_d:<marks> there; the swap dir is created and
# copied to OUTDIR/NAME_d), DGF_EXIT_AFTER=<loops> ends the game. The console log is copied to OUTDIR/NAME.console.txt.
# Environment (all required, no defaults: the lane's Windows host is not part of the repository):
#   WIN_HOST      user@host of the Windows PC (ssh, key based)       WIN_SSH_KEY   the ssh key file
#   WIN_H         the lane helper `h.sh push|pull|run|cmd` (files below WIN_ROOT, `schtasks /Run`, one cmd line)
#   WIN_ROOT      the lane's working directory on the PC, backslash form, e.g. C:\Users\NAME\densha
set -u
[ $# -ge 4 ] || { sed -n 2,14p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:?set WIN_H (see the header)}
WIN_HOST=${WIN_HOST:?set WIN_HOST}
WIN_SSH_KEY=${WIN_SSH_KEY:?set WIN_SSH_KEY}
WIN_ROOT=${WIN_ROOT:?set WIN_ROOT}
RB=${WIN_ROOT//\\/\\\\}       # backslashes doubled for printf formats
RF=${WIN_ROOT//\\//}          # forward-slash form for scp
W=$(mktemp -d)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set AARV_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/aarv_env.bat"
printf '@echo off\r\ncd /d '"$RB"'\r\nif not exist aarv\\out mkdir aarv\\out\r\nif not exist aarv\\out\\%s_d mkdir aarv\\out\\%s_d\r\ndel /q aarv\\out\\%s.ppm aarv\\out\\%s.done 2>nul\r\nset AARV_OUT='"$RB"'\\aarv\\out\r\ncall aarv\\aarv_env.bat\r\n%s %%AARV_ARGS%% > aarv\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > aarv\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/aarv_run.bat"
$H cmd "mkdir $WIN_ROOT\\aarv" > /dev/null 2>&1
$H push "$W/aarv_env.bat" aarv/aarv_env.bat
$H push "$W/aarv_run.bat" aarv/aarv_run.bat
$H cmd "schtasks /Create /TN aarv_run /TR \"$WIN_ROOT\\aarv\\aarv_run.bat\" /SC ONCE /ST 23:59 /IT /F" > /dev/null
$H run aarv_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir $WIN_ROOT\\aarv\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type $WIN_ROOT\\aarv\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "aarv/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "aarv/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "$WIN_HOST:$RF/aarv/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
