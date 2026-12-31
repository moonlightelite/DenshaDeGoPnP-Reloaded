#!/bin/bash
# win_audio_scn.sh NAME EXE "ENV words" "GAME ARGS" [OUTDIR] [TIMEOUT_S]
#
# One scripted AUDIO scenario on the user's Windows PC with the audio build (tools/build_windows.sh with the audio deps), with its own
# directory (C:\Users\<user>\densha\aud\: EXE, SDL2.dll, OpenAL32.dll and the out\ files) and its own scheduled task `aud_run`; other agents'
# tasks (x64a_run, g_*) and processes are never touched. Before it starts it checks `tasklist` for a running dgf*/aud_* image of ANY name
# and refuses to launch when one exists; on a timeout it kills only its own image name (EXE, which must be unique: dgf_audio*.exe).
#
# Push the files first:   h.sh push BUILD/dgf.exe aud/dgf_audio.exe ; h.sh push BUILD/SDL2.dll aud/SDL2.dll ; h.sh push BUILD/OpenAL32.dll aud/OpenAL32.dll
# (h.sh = $HOME/agent_data/win_build/h.sh; `h.sh cmd 'mkdir C:\Users\<user>\densha\aud'` once).
#
# ENV words are `set` lines of the run's batch file; %AUD_OUT% is C:\Users\<user>\densha\aud\out. Typical words:
#   DGF_HIDDEN_WINDOW=1                                  no window on the user's screen
#   DGF_AUDIO_RENDER=%AUD_OUT%\NAME.wav                  deterministic WAV render of the whole mix (OpenAL Soft loopback device)
#   ALSOFT_DRIVERS=wave ALSOFT_CONF=C:\...\aud\alsoft.ini   the REAL OpenAL Soft device path rendered into a file instead (wave backend)
#   DGF_AUDIO_LOG=1 DGF_EXIT_AFTER=<loops> DGF_AUTODRIVE=1 DGF_KEYSCRIPT=...   the scenario (same words as mac_scn.sh / rpi_scn.sh)
# Copies NAME.console.txt, every file named NAME*.wav and the directory NAME_d (DGF_SHOT_SWAPS=%AUD_OUT%\NAME_d:<swap>,... frames) from aud\out to OUTDIR (default ./scn_win_audio).
set -u
[ $# -ge 4 ] || { sed -n 2,19p "$0"; exit 2; }
NAME=$1; EXE=$2; ENVW=$3; GARGS=$4; OUTDIR=${5:-$PWD/scn_win_audio}; TMO=${6:-300}
case "$EXE" in dgf_audio*.exe) ;; *) echo "EXE must be dgf_audio*.exe (a unique image name that is ours)" >&2; exit 2;; esac
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
WIN_SSH_KEY=${WIN_SSH_KEY:-$HOME/.ssh/id_windows}
W=$(mktemp -d)
mkdir -p "$OUTDIR"
busy=$($H cmd 'tasklist' 2>/dev/null | tr -d '\r' | grep -i -E '^(dgf|phys_|aud_)' | head -3)
if [ -n "$busy" ]; then echo "a dgf*/phys_* process is running on the PC, not launching:"; echo "$busy"; exit 3; fi
{
  echo '@echo off'
  for kv in $ENVW; do echo "set $kv"; done
  echo "set AUD_ARGS=$GARGS"
} | sed 's/$/\r/' > "$W/aud_env.bat"
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\nif not exist aud\\out mkdir aud\\out\r\nif not exist aud\\out\\%s_d mkdir aud\\out\\%s_d\r\ndel /q aud\\out\\%s.console.txt aud\\out\\%s*.wav aud\\out\\%s.done 2>nul\r\nset AUD_OUT=C:\\Users\\<user>\\densha\\aud\\out\r\ncall aud\\aud_env.bat\r\naud\\%s %%AUD_ARGS%% > aud\\out\\%s.console.txt 2>&1\r\necho %%ERRORLEVEL%% > aud\\out\\%s.done\r\n' "$NAME" "$NAME" "$NAME" "$NAME" "$NAME" "$EXE" "$NAME" "$NAME" > "$W/aud_run.bat"
$H cmd 'if not exist C:\Users\<user>\densha\aud mkdir C:\Users\<user>\densha\aud' > /dev/null 2>&1
$H push "$W/aud_env.bat" aud/aud_env.bat
$H push "$W/aud_run.bat" aud/aud_run.bat
$H cmd 'schtasks /Create /TN aud_run /TR "C:\Users\<user>\densha\aud\aud_run.bat" /SC ONCE /ST 23:59 /IT /F' > /dev/null
$H run aud_run > /dev/null
t0=$(date +%s)
while :; do
  if $H cmd "dir C:\\Users\\<user>\\densha\\aud\\out\\$NAME.done /b" 2>/dev/null | grep -q "$NAME.done"; then echo "done: exit $($H cmd "type C:\\Users\\<user>\\densha\\aud\\out\\$NAME.done" | tr -d '\r\n')"; break; fi
  if [ $(( $(date +%s) - t0 )) -gt "$TMO" ]; then echo "TIMEOUT"; $H cmd "taskkill /F /IM $EXE" > /dev/null 2>&1; break; fi
  sleep 4
done
$H pull "aud/out/$NAME.console.txt" "$OUTDIR/$NAME.console.txt"
for f in $($H cmd "dir C:\\Users\\<user>\\densha\\aud\\out\\$NAME*.wav /b" 2>/dev/null | tr -d '\r'); do $H pull "aud/out/$f" "$OUTDIR/$f"; done
# the frames of DGF_SHOT_SWAPS=%AUD_OUT%\NAME_d:<marks>, when the scenario asked for any
mkdir -p "$OUTDIR/${NAME}_d"
timeout 300 scp -q -r -i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes "<user>@<lan-host-2>:C:/Users/<user>/densha/aud/out/${NAME}_d/." "$OUTDIR/${NAME}_d/" 2>/dev/null || true
rmdir "$OUTDIR/${NAME}_d" 2>/dev/null || true
rm -rf "$W"
ls -la "$OUTDIR/$NAME"* 2>/dev/null | head
