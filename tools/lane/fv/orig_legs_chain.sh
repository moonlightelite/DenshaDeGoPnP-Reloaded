#!/bin/bash
# 4b: one leg to the station stop + result screens + next departure on two lines, pack tree and ARM tree, one original session at a time
FV=/code/pc_assets/fv_work
$FV/scripts/orig_leg.sh FVP 0 1 y01
$FV/scripts/orig_leg.sh FVA 0 1 y01
$FV/scripts/orig_leg.sh FVP 1 1 c13
$FV/scripts/orig_leg.sh FVA 1 1 c13
echo "LEGS ALL DONE" >> $FV/orig_legs.log
