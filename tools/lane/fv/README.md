# tools/lane/fv - the final verification of the pack-built Data tree (2026-11-15)

Scripts of the verification of the tree `pc_iso_to_arm_data.py ... --arm-pack dgf_exact_all.armpack --texel-tolerance 0 --supplement-entries all` (built with the ARM Data hidden by a mount
namespace, `ns_run.sh` + `build_pack_tree.sh`) against the owner's ARM Data and a `--arm-data` reference (`build_ref_tree.sh`). They are lane glue with the paths of the machine they ran on
(`/code/pc_assets/fv_work`, the Windows PC `C:\Users\<user>\densha\fv*`, the RPi5 `~/aarval`): read them as recipes. No data is in this directory.

| script | what |
|---|---|
| `ns_run.sh`, `build_pack_tree.sh`, `build_ref_tree.sh` | the two builds (pack: ARM Data hidden by an empty tmpfs, scipy / Pillow blocked; reference: `--arm-data`, the finished layout chain) |
| `push_win.sh`, `mk_ablation.sh` | push a tree to the Windows PC (mp4 left out); ablation trees (pack tree + the ARM scenery model archives / all rebuilt archives) |
| `win_fv.sh`, `win_hold.sh` | one scenario / one natural-drive replay (`DGF_LEVER_REPLAY` of a hold's plan, rendered, frames at `DGF_SHOT_SWAPS`) on the Windows PC with an own task `fv_run` / directory `fv` |
| `holds.sh`, `p1_arm.sh`, `p2_pair.sh`, `c23_pair.sh`, `osaka_auto.sh`, `abl_run.sh`, `audio_scn.sh`, `menu_scn.sh` | the replay passes (pass 1 = console only, the marks come from `tools/pc_assets/hold_marks.py`; pass 2 = frames on both trees; compare with `tools/pc_assets/hold_compare.py`), the menu / screen scenarios, the audio-on run |
| `fv_orig.sh`, `orig_leg.sh`, `orig_legs_chain.sh`, `orig_route_multi_fv.patch` | the ORIGINAL binary on the RPi5 in `aar_val_orig.sh`'s mount namespace with a route driver (`orig_route_multi.sh` + the patch: result-screen captures, a 10 ms poll of `_BgmEndFlag` / `_LastPcmCode`), compare with `tools/pc_assets/orig_run_compare.py` |
| `rpi_tests.sh`, `rpi_pack_checks.sh` | the RPi5 loader tests (`aar_val_tests.sh` method, log per test) and `aar_tree_sweep` |
| `decode_all_sounds.py`, `cmp_reports.py` | decode every sound against its ALSN header; compare two `.pc_assets_report.json` provenance records |
