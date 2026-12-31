#!/bin/bash
# win_unit_tests.sh OUTDIR TEST... : cross-compile single-file unit tests (tests/TEST.cpp, header-only game library) with MinGW and run them on the
# Windows PC (own directory C:\Users\<user>\densha\aud\ut\, cwd of the run = C:\Users\<user>\densha so Data\ is visible). A second test lane while the
# RPi5 lane is saturated. Prints "TEST: exit=N K FAIL lines"; OUTDIR/ut_TEST.out.txt has the output.
#
# The RPi5 lane (tools/lane/rpi5_run_tests.sh) stays the authority: the tests that keep game pointers in 32-bit ints (chainscore_test, MAP_32BIT arenas) crash on
# 64-bit Windows, and the tests that read Data\ files fail where the PC's Data tree differs. Tests that call setenv need
#   EXTRA='-include stdlib.h -Dsetenv(n,v,o)=_putenv_s(n,v)'
set -u
OUT=$1; shift
H=${WIN_H:-$HOME/agent_data/win_build/h.sh}
SRC=$(cd "$(dirname "$0")/../.." && pwd)
cd "$SRC"
export TMPDIR=${TMPDIR:-/tmp}
mkdir -p "$OUT"
for t in "$@"; do
  # shellcheck disable=SC2086
  ( x86_64-w64-mingw32-g++ -std=gnu++17 -O1 -w -fno-fast-math -frounding-math -ffp-contract=off ${EXTRA:-} -Isrc -Itests "tests/$t.cpp" -static \
      -o "$OUT/ut_$t.exe" > "$OUT/ut_$t.build.txt" 2>&1; echo "built $t rc=$?" ) &
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 2; done
done
wait
W=$(mktemp -d)
printf '@echo off\r\ncd /d C:\\Users\\<user>\\densha\r\naud\\ut\\%%1.exe > aud\\ut\\%%1.out.txt 2>&1\r\necho exit=%%ERRORLEVEL%% >> aud\\ut\\%%1.out.txt\r\n' > "$W/runut.bat"
$H cmd 'if not exist C:\Users\<user>\densha\aud\ut mkdir C:\Users\<user>\densha\aud\ut' > /dev/null 2>&1
$H push "$W/runut.bat" aud/ut/runut.bat > /dev/null 2>&1
for t in "$@"; do
  [ -f "$OUT/ut_$t.exe" ] || { echo "$t: BUILD FAILED"; head -5 "$OUT/ut_$t.build.txt"; continue; }
  $H push "$OUT/ut_$t.exe" "aud/ut/ut_$t.exe" > /dev/null 2>&1
  $H cmd "C:\\Users\\<user>\\densha\\aud\\ut\\runut.bat ut_$t" > /dev/null 2>&1
  $H pull "aud/ut/ut_$t.out.txt" "$OUT/ut_$t.out.txt" > /dev/null 2>&1
  echo "$t: $(tail -1 "$OUT/ut_$t.out.txt" | tr -d '\r') $(grep -a -c FAIL "$OUT/ut_$t.out.txt") FAIL lines"
done
rm -rf "$W"
