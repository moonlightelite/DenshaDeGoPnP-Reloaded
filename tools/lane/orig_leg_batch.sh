#!/bin/bash
# orig_leg_batch.sh [TAGPREFIX]
#
# Two leg-end captures of the ORIGINAL (tools/lane/orig_leg_capture.sh, installed in ~/leg_lane by leg_deploy.sh) under ONE hold of the RPi5 original-run lock
# (the lock queue is hours long: a batch pays the wait once). Run it through the wrapper:
#   tools/lane/rpi5_orig.sh tools/lane/orig_leg_batch.sh lg
# Capture 1 (TAGPREFIXo3): Osaka Loop Line diagram 33 (OSA C03), route-select chip 0 = rows 0..3, 4 stops (3 judged stops, the legs 120 / 60 / 180 s of the timetable).
# Capture 2 (TAGPREFIXy2): Yamanote diagram 02 (YAM A02), chip 0 = rows 0..4, 5 stops (4 judged stops). Never the tutorial rows. A8 / A1 are the constant-step
# decelerations of the diagrams' formations from the lane build of dgf_physics_trace (formation 0: B8 1.39 / B1 0.22 m/s^2; formation 8: 1.59 / 0.25).
set -u
P=${1:-lg}
SL=${SL:-$HOME/leg_lane}
bash "$SL/orig_leg_capture.sh" "${P}o3" DIAGRAM_LINE=2 DIAGRAM_ROW=3 DIAGRAM_CHIP=0 EXPECT_DIA=33 EXPECT_CHIP=0 A8=1.39 A1=0.22 BRAKE_MARGIN_M=5 < /dev/null
echo "== capture ${P}o3 finished: rc=$?"
bash "$SL/orig_leg_capture.sh" "${P}y2" DIAGRAM_LINE=0 DIAGRAM_ROW=2 DIAGRAM_CHIP=0 EXPECT_DIA=2 EXPECT_CHIP=0 A8=1.59 A1=0.25 < /dev/null
echo "== capture ${P}y2 finished: rc=$?"
