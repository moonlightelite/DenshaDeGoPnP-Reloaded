# tools/lane/fx - why the frames of a pack-built tree were not identical, and the checks of the fix (round 7, 2026-11-15)

Lane glue (recipes) of the frame-identity work: ablation trees on the Windows PC, replays of the natural-drive holds with frames at fixed swaps, the frame comparison, the attribution table.
No data is in this directory.  The scripts read their machine-specific locations from the environment (nothing personal is hard-coded):

| variable | meaning |
|---|---|
| `FX` | local work directory (trees, ablation archives, frames, logs; never committed) |
| `ARM_DATA` | the owner's ARM Data directory (reference trees and ablation archives only; the pack BUILD never reads it) |
| `WIN_H`, `WIN_HOST`, `WIN_SSH_KEY`, `WIN_ROOT` | the Windows lane helper (`h.sh push / pull / run / cmd`), `user@host`, ssh key, the lane directory (backslash form) |
| `HOLD_RUNS` | directory of the natural-drive hold plans (`<hold>/plan/lever.txt`, `plan/env.txt`) of the original's captures |

| file | what |
|---|---|
| `frame_mae.py DIR_A DIR_B [--marks ...]` | pixel comparison of two directories of `sw_<swap>.ppm` frames: MAE, pixels >= 24 levels, identical |
| `attr_table.py REF RUNS` | the attribution table (variant x hold: mean / max MAE against the reference frames) |
| `win_fx.sh`, `win_hold_fx.sh` | one run / one replay on the Windows PC (own exe copy, own task per run so that runs can overlap) |
| `compose.sh`, `mk_abl.py` | ablation trees: the pack tree with the ARM archives / the ARM entry of every differing model entry of a class (`mk_abl.py` classes: approx, full_a..d) |
| `holds_fx.sh`, `run_one.sh`, `run_osk.sh`, `scn_hy.sh` | the hold tables (attribution set, final-verification set), one run of a (set, variant, hold), the Osaka autodrive scenario, the early-frame scenarios of the older HY check |

The analysis tools are `tools/pc_assets/fx_attrib.py` (decode-level causes per entry) and `tools/pc_assets/aar/models_draw.py` (decode-level render equivalence);
the result and the numbers: `tools/pc_assets/README.md`, section "Why a PC-derived model draws other pixels".
