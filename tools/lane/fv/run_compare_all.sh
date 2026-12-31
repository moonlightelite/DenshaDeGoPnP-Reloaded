#!/bin/bash
# compare every finished pair of replays: hold_compare for ARM vs PACK (and ablation trees against ARM when present)
WT=/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5
FV=/code/pc_assets/fv_work
declare -A TL=( [y01]=/code/lane_wt/nat/orig/y01_n1/timeline.csv [y06]=/code/lane_wt/nat/orig/y06_n1/timeline.csv [c13]=/code/lane_wt/shimaudit/runs/r1/timeline.csv.gz [t44]=/code/lane_wt/nat/orig/t44_n1/timeline.csv [o32]=/code/lane_wt/nat/orig/o32_n1/timeline.csv [c23]=/code/lane_wt/cov/orig/c23_h4/timeline.csv )
mkdir -p $FV/cmp
for h in y01 y06 c13 t44 o32 c23; do
  A=$FV/win_runs/p2_${h}_ARM; B=$FV/win_runs/p2_${h}_PACK
  [ -s $B/p2_${h}_PACK.done ] || continue
  python3 $WT/tools/pc_assets/hold_compare.py $A/p2_${h}_ARM.console.txt $B/p2_${h}_PACK.console.txt --frames $A/p2_${h}_ARM_d $B/p2_${h}_PACK_d --label-a ARM --label-b PACK --orig-timeline ${TL[$h]} --csv $FV/cmp/${h}_ARM_PACK.csv > $FV/cmp/${h}_ARM_PACK.txt 2>&1
  echo "== $h"; sed -n 1,6p $FV/cmp/${h}_ARM_PACK.txt | cut -c1-220; grep "^frames:" $FV/cmp/${h}_ARM_PACK.txt
done
for T in ABLS ABLM ABLA ABLP; do
  B=$FV/win_runs/abl_y01_$T; A=$FV/win_runs/p2_y01_ARM
  [ -s $B/abl_y01_$T.done ] || continue
  python3 $WT/tools/pc_assets/hold_compare.py $A/p2_y01_ARM.console.txt $B/abl_y01_$T.console.txt --frames $A/p2_y01_ARM_d $B/abl_y01_${T}_d --label-a ARM --label-b $T --csv $FV/cmp/y01_ARM_$T.csv > $FV/cmp/y01_ARM_$T.txt 2>&1
  echo "== y01 ARM vs $T"; grep -E "^sw_|^frames:" $FV/cmp/y01_ARM_$T.txt | cut -c1-200
done
