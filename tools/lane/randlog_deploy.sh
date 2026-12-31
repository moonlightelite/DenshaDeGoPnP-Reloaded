#!/bin/bash
# randlog_deploy.sh
#
# Build tools/lane/rand_log.c (the LD_PRELOAD rand()/srand() logger of the ORIGINAL game) into ~/randlog_lane/rand_log.so on the RPi5. Touches nothing else.
#   tools/lane/randlog_deploy.sh
#   tools/lane/rpi5_orig.sh tools/lane/orig_randlog.sh rl1          (outputs in ~/submenu_runs/rl1/: rand.log, flow.log)
set -eu
RPI=${RPI:-<user>@<lan-host-1>}
HERE=$(cd "$(dirname "$0")" && pwd)
ssh "$RPI" "mkdir -p ~/randlog_lane/tmp"
scp -q "$HERE/rand_log.c" "$RPI:randlog_lane/"
ssh "$RPI" 'export TMPDIR=$HOME/randlog_lane/tmp && cd ~/randlog_lane && gcc -O2 -Wall -funwind-tables -fvisibility=hidden -shared -fPIC -o rand_log.so.new rand_log.c -ldl && mv -f rand_log.so.new rand_log.so && ls -la rand_log.so'
