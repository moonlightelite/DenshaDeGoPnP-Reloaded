#!/bin/bash
# win_fx.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
# One run of the reimplementation on the Windows PC: own task fx_<NAME>, own directory $WIN_ROOT\fx (output in fx\out, batch files per NAME so that runs can overlap); %FX_OUT% = fx\out.
# EXE is a file already in $WIN_ROOT (an own copy of a master build; never another agent's exe).  Pulls NAME.console.txt, NAME.ppm and NAME_d/ to OUTDIR and deletes the Windows copies.
# Environment: WIN_H (the helper: push / pull / run / cmd), WIN_HOST (user@host), WIN_SSH_KEY, WIN_ROOT (e.g. C:\Users\NAME\densha), FX (local work dir, for temporary files).
set -u
[ $# -ge 4 ] || { sed -n 2,6p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:?}; HOST=${WIN_HOST:?}; KEY=${WIN_SSH_KEY:?}; R=${WIN_ROOT:?}; FXW=${FX:?}
W=$(mktemp -d -p "$FXW/tmp")
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set FX_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/fx_env_$NAME.bat"
{
  printf '%s\r\n' '@echo off' "cd /d $R" 'if not exist fx\out mkdir fx\out' "if not exist fx\\out\\${NAME}_d mkdir fx\\out\\${NAME}_d" \
    "del /q fx\\out\\$NAME.ppm fx\\out\\$NAME.done 2>nul" "set FX_OUT=$R\\fx\\out" "call fx\\fx_env_$NAME.bat" \
    "$EXE %FX_ARGS% > fx\\out\\$NAME.console.txt 2>&1" "echo %ERRORLEVEL% > fx\\out\\$NAME.done"
} > "$W/fx_run_$NAME.bat"
$H cmd "mkdir $R\\fx" > /dev/null 2>&1
$H push "$W/fx_env_$NAME.bat" fx/fx_env_$NAME.bat
$H push "$W/fx_run_$NAME.bat" fx/fx_run_$NAME.bat
$H cmd "schtasks /Create /TN fx_$NAME /TR \"$R\\fx\\fx_run_$NAME.bat\" /SC ONCE /ST 23:59 /IT /F" > /dev/null
$H run fx_$NAME > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir $R\\fx\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type $R\\fx\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; break; fi
  sleep 5
done
$H pull "fx/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "fx/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 600 scp -q -r -i "$KEY" -o IdentitiesOnly=yes -o BatchMode=yes "$HOST:$(echo "$R" | sed 's#\\#/#g')/fx/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
$H cmd "rmdir /s /q $R\\fx\\out\\${NAME}_d" > /dev/null 2>&1
$H cmd "schtasks /Delete /TN fx_$NAME /F" > /dev/null 2>&1
rm -rf "$W"
ls "$OUTDIR/$NAME".* 2>/dev/null | head -5
echo "frames: $(ls "$OUTDIR/${NAME}_d" 2>/dev/null | wc -l)"
