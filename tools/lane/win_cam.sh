#!/bin/bash
# win_cam.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
# Private copy of win_tko.sh for the moving-frame camera audit (task cam_run, files C:\Users\<user>\densha\cam; my own exe copy, never dgf_g.exe; check `tasklist` first).
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win}; TMO=${6:-240}
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
W=$(mktemp -d)
mkdir -p "$OUTDIR"
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set CAM_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/cam_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist cam\\out mkdir cam\\out\r\nif not exist cam\\out\\%s_d mkdir cam\\out\\%s_d\r\ndel /q cam\\out\\%s.ppm cam\\out\\%s.done 2>nul\r\ndel /q cam\\out\\m*.ppm 2>nul\r\nset CAM_OUT=C:\\Users\\<user>\\densha\\cam\\out\r\ncall cam\\cam_env.bat\r\n%s %%CAM_ARGS%% > cam\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > cam\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/cam_run.bat"
$H cmd 'mkdir C:\Users\<user>\densha\cam' > /dev/null 2>&1
# a stale shot of the previous run must not satisfy the wait below (the task's own del runs only when the PC gets to it)
$H cmd "del /q C:\\Users\\<user>\\densha\\cam\\out\\$NAME.ppm C:\\Users\\<user>\\densha\\cam\\out\\$NAME.done C:\\Users\\<user>\\densha\\cam\\out\\$NAME.console.txt" > /dev/null 2>&1
$H push "$W/cam_env.bat" cam/cam_env.bat
$H push "$W/cam_run.bat" cam/cam_run.bat
$H cmd 'schtasks /Create /TN cam_run /TR "C:\Users\<user>\densha\cam\cam_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run cam_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\cam\\out\\$NAME.ppm /b" 2>/dev/null | grep -q "$NAME.ppm"; then sleep 3; echo "shot written"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; sleep 1; break; fi
  if $H cmd "dir C:\\Users\\<user>\\densha\\cam\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: $($H cmd "type C:\\Users\\<user>\\densha\\cam\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "cam/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
$H pull "cam/out/$NAME.ppm" "$OUTDIR/$NAME.ppm" 2>/dev/null
timeout 300 scp -q -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/cam/out/m*.ppm" "$OUTDIR/" 2>/dev/null
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/cam/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null
rm -rf "$W"
ls "$OUTDIR/$NAME".* "$OUTDIR/${NAME}_d" 2>/dev/null | head -40
