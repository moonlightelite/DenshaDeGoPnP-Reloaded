#!/bin/bash
# the departure intro of Yamanote 01 with AUDIO ON (OpenAL) and DGF_AUDIO_LOG=1 on both trees: the converted sounds load / play / end through the reimplementation's mixer
FV=/code/pc_assets/fv_work
for T in ARM PACK; do
  N=aud_y01_$T
  [ -s $FV/win_runs/$N/$N.done ] && continue
  NOAUDIO_WORD="" TMO=1200 $FV/scripts/win_hold.sh $N /code/lane_wt/nat/orig/y01_n1 -autostart=0:1 $T 5200 - "DGF_AUDIO_LOG=1" > $FV/win_runs_$N.out 2>&1
  echo "$N: $(head -1 $FV/win_runs_$N.out)" | tee -a $FV/aud_scn.log
  echo ok > $FV/win_runs/$N/$N.done
done
echo "AUD ALL DONE" >> $FV/aud_scn.log
