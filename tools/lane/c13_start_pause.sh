#!/bin/bash
# c13_start_pause.sh [TAG]: the Chuo 13 start frame of the original (census c13_c1, clock 52081:38) reproduced on the exact RPi5 lane: matched-phase F153 start + ONE pause (Return at F1390 = N 97, resume Return at F1426, 73 HUD ticks under the frozen clock) +
# the audit horn pin; configs pz3 (no pin), pz3h (horn=1390: fires 70 frames late, useless), pz3g (horn=1389). local/research/chuo13_carlight_2026-11-12.md section 6. Output: swaps 508-518 in ~/impl_lane/out/c3p_*
# port: Chuo 13 matched-phase start (F153) + ONE pause after the departure: Return opens it at clock N = 97 (F1390), the resume Return at F1429 (P_tot = 73 HUD ticks), shots of swaps 508-518;
# config pz3 = no pin (the horn popup only if the port raises it with the Return), pz3h = DGF_HUD_STATE horn=1390 (audit pin: the popup raised at the pause opening frame)
cd "$(dirname "$0")/../.."
TAG=${1:-c3a}
OUT=$HOME/impl_lane/out
ssh -o BatchMode=yes <user>@<lan-host-1> "mkdir -p $OUT/c3p_pz3 $OUT/c3p_pz3h $OUT/c3p_pz3g"
C="DGF_VBOUT=/nonexistent/vb DGF_FIXED_DT_MS=16 DGF_NO_AUTODECIDE=1 DGF_START_TRACE=1 DGF_HUD_STATE_INTRO=1"
K="$C DGF_EXIT_AFTER=523 DGF_AUTOSTART_SEL=1:1 DGF_FIXED_DT_FAST=100:124,100:200-380 DGF_KEYSCRIPT=F153:enter:6,F1390:enter:3,F1426:enter:3 DGF_GUIDE_DBG=1 DGF_PAUSE_DBG=1"
TIMEOUT_S=3000 GAME_ARGS="-autostart=1:1 -debugdata" tools/lane/rpi5_ab.sh "$TAG" ${HOLD_DIR:-/tmp/c13_pause_hold} 530 dgf \
  pz3 "$K DGF_HUD_STATE=life=60,brake=0,notch=0 DGF_SHOT_SWAPS=$OUT/c3p_pz3:508-518" \
  pz3h "$K DGF_HUD_STATE=life=60,brake=0,notch=0,horn=1390 DGF_SHOT_SWAPS=$OUT/c3p_pz3h:508-518" \
  pz3g "$K DGF_HUD_STATE=life=60,brake=0,notch=0,horn=1389 DGF_SHOT_SWAPS=$OUT/c3p_pz3g:508-518"
