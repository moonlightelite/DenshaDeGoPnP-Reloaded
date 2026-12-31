# PC-version assets -> ARM `Data/` tree

`pc_iso_to_arm_data.py` reads the owner's two ISO images of the Japanese PC release
(*Densha de GO! FINAL*, 2004; volume labels `FINAL_1` / `FINAL_2`) and writes a `Data/`
directory in the layout and file formats of the ARM *Plug & Play* build, so that the
clean-room reimplementation (`DGF_DATA_DIR=<out>` or first argument) and the original ARM
`dgf` binary can run on it.

The tool contains no game data: it only reads the discs the owner supplies, and the
converted tree is the owner's personal copy. Do not commit or redistribute the ISO images,
the extracted tree or the converted tree (the repository `.gitignore` excludes `*.iso`,
`/pc_assets/`, `/converted_Data/`). Tests run against the owner's discs/data when present
and skip otherwise; they contain hashes only.

## Quick start: the whole `Data/` tree from the two ISOs (no ARM file needed)

```
python3 tools/pc_assets/pc_iso_to_arm_data.py \
    --cd1 DENGO_FINAL_JAP_PC_CD1.iso --cd2 DENGO_FINAL_JAP_PC_CD2.iso \
    --work WORK --out OUT --rebuild-aar --aar-layout pc --jobs 3
```

Everything the ARM build's `Data/` holds that the PC release can provide is produced from the two ISOs alone: the `cddata/` files, the `*.asn` sounds, the
`*.mp4` movies and (with `--rebuild-aar`) the 350 `*.aar` archives and the 4 `*.atx` files, rebuilt from the PS2-format PC data (generated atlas layout, models, textures).
`WORK` receives the extracted application tree (2.7 GB) and the inventory; `OUT` the `Data/` tree (2.0 GB). The run is deterministic and resumable (re-running skips every file
whose inputs and code did not change; `OUT/.pc_assets_state.json` is checkpointed every 25 jobs). The report (`OUT/.pc_assets_report.json`, printed at the end) lists every expected
ARM file with its class and status. Of the 4,985 expected files 4,931 are produced; the 54 without a PC route are absent from `OUT` (or copied from `--fallback-arm-data` when
you pass it): 6 `port.extra` files (porting artefacts, not game files), 44 ARM-only sound files (`Se0023`-`Se0110` x 16, `Se2[ABDE]083`-`087` x 20, `SeTrain*136/139/142` x 8),
`staffroll.asn` / `staffroll_1127.mp4`, `TITLE_CALL.wav`, `new_bell.wav`. See "Exactness at a glance" for what "produced" means per class.
Time on a shared 4-core machine at nice 2-4: extraction 6 min, the atlas layout 6 min, the 354 `aar` / `atx` files 15 min (4 jobs), everything else (cddata, sounds, movies) 30 min (3 jobs).
Requirements: section "Requirements". Use the tree with `dgf OUT` / `DGF_DATA_DIR=OUT` (reimplementation) or through a mount namespace (original, see "Using the PC-rebuilt tree").

## Complete tree with the owner's ARM Data: supplement mode (`--arm-data`)

```
python3 tools/pc_assets/pc_iso_to_arm_data.py --cd1 CD1.iso --cd2 CD2.iso --work WORK --out OUT \
    --arm-data ARM_DATA [--supplement files,meta,entries,texels] [--prefer CLASS=pc|arm ...] [--jobs 3]
    [--supplement-entries reachable|all] [--texel-tolerance MAX[/RMS[/AMAX/ARMS]]] [--include-port-extra table|all|none]
```

ONE command, one run, no hand-made directories: everything the PC release derives comes from the PC data (the PC textures and sounds are the source wherever they derive the content), and exactly the
rest comes from your own ARM `Data` directory, at the finest granularity that makes sense, with a provenance report. The ARM Data is only read; everything derived from it (the atlas layout, the placement
maps, the completed car maps, the uv exceptions, the ui child tables, the block comparison, the md5 inventory) is computed inside the run into `WORK/arm` (a resumable task graph with input fingerprints,
`--jobs` in parallel, deterministic) or into `OUT`; nothing ARM-derived is written anywhere else and none of it belongs in git. `--arm-data` implies `--rebuild-aar` (except for the level `files` alone).
Without `--arm-data` nothing changes: the PC-only tree and its state / report are byte-identical to what the same code produced before (checked: a rerun of the PC-only mode over the previous round's tree
reports every one of the 4,931 jobs up to date and an identical report). `--fallback-arm-data X` is NOT rewritten on top of this: it stays the separate legacy path (every file without a PC route is copied, the four `port.extra` `.bak` files and `pdb_uv_cells_merged.bin` included; it still combines with `--aar-placement` / `--aar-metadata`); `--arm-data X --supplement files --include-port-extra all` gives the
same files, and `--arm-data X --supplement files` the same minus those leftovers (and it copies `pdb_uv_cells.bin` only over the ARM layout).

| level | what it fills from the ARM Data | what stays PC |
|---|---|---|
| `files` | whole files with no PC route: the 48 ARM-only sound / movie files (`Se0023`-`Se0110`, `Se2[ABDE]083`-`087`, `SeTrain*136/139/142`, `staffroll`, `TITLE_CALL`, `new_bell`), `OsakaTextureD.aar` (an unreferenced older layout), the class of any `--prefer CLASS=arm`, `pdb_uv_cells.bin` (the reimplementation's optional cell table; valid over the ARM layout, `--include-port-extra`). The other 5 `port.extra` backups are porting artefacts, not game files: not copied unless `--include-port-extra all` | everything the PC data converts |
| `meta` | the small tables the PC build can use: the ui child ids / rectangles / centres, the colour grade of the six re-graded skies (when `entries` is off), the plane entry ids (with a generated layout), the `uv_exc` table of the car models (the ARM's uv of the vertices no PC rule reproduces: car uv exact 68.9 % -> 93.4 % of the blocks) | |
| `entries` | entries of the rebuilt archives (by id, stored bytes verbatim, libaar's bit-exact ALAR writer, ARM names / flags / directory order) and children of the ui sheets: the ARM-only entries the original can reach (`--supplement-entries all`: every one), the stand-in / substituted entries (6 night skies, 3 night placards, 12 effect textures + 15 effect meshes ...), models that differ in geometry, multi-mesh models (whole set), signal head variants, models that sample a texture without an atlas block; the ui children without a PC source (Warning x8, TitleMenu x2, DiaThumb 0x51000e, OptionMenu 0x510103); entry 0 (the texture directory) of the 186 `cddata/trm[2]` packs | every entry the PC data derives (models whose geometry matches, exact images, the ui pictures within tolerance) |
| `texels` | every 4 x 4 ETC1 / EC1A block (colour and alpha stream separately) of a rebuilt atlas whose decode deviates from the ARM decode by more than the tolerance (default: no channel more than 32 levels, rms 12 over the block: the encoder floor measured on `Effect.aar`, where each image exists as raw BGRA next to the ARM's ETC1 file: max-diff p90 10, p95 20, p99 39), copied verbatim | the blocks within the tolerance (the PC textures) |

`entries` and `texels` need the ARM LAYOUT (ARM entries and blocks mean something over the ARM atlases only): the driver then measures where every PC picture sits in the ARM atlases (`aar/supp_layout.py`: the
committed placement finder, the completed car maps of module C2, the car uv exceptions) before it builds anything; `--aar-layout pc` cannot be combined with them. Without those two levels the PC-only layout is used.
The gap passes of the later waves (T / MA / CA: twin, association, model-driven blocks, cells, livery tier) are not part of the chain (hours of CPU with manual choices): the base maps leave about 8.5 % of the map-plane texels
unexplained and the block merge takes exactly those blocks from the ARM atlas, so the tree is complete and consistent either way; the PC share just is a few points lower than with the full dev chain.

`--prefer CLASS=pc|arm` (or a bare `pc` / `arm`; the older `--prefer-arm NAME ...` is `--prefer NAME=arm`) chooses per class (prefix match, `aar.texture`, `cddata.menu`, a relative path ...) which source wins where both exist; the default is `pc`;
`arm` keeps the whole ARM file of the class (byte-identical to the ARM tree). `--texel-tolerance 0` takes every block that is not already byte-identical from the ARM: the atlases are then byte-identical to the ARM files.
Which entries are `reachable` is decided from the PC release's area packs and the tables of this repository (`aar/models_reach.py`); JoinModel and the other model archives take every ARM-only entry.

**`--supplement-approx exact|arm|pc`** (default `exact`) decides which scenery / car / effect models stay PC-derived. `exact`: only a model that is byte-identical to the ARM entry or draw-equal (`aar/models_draw.py`: the decoded position law with the model sphere, the
material -> texture plane, uv, the triangle sequence of every block, block spheres and normals are equal; only the vertex numbering may differ) stays; every other model, which draws other pixels, is the ARM entry (stored bytes verbatim). The tree's frames are then pixel-identical
to the ARM tree's (section "Why a PC-derived model draws other pixels"). `exact` also takes the ARM ui sheets whole (`--prefer ui.atx=arm` unless given; `DiaThumb.atx`: its PC thumbnails, within the ui tolerance 40, render the diagram and line select screens at MAE 0.007 - 0.08). `arm`: the models whose uv / plane differ (`geometry`, `untextured`: about 11,000) come from the ARM, the others stay PC (frame MAE 0.10 - 0.68 mean, max 1.0). `pc`: all stay PC (0.26 - 1.47 mean, max 2.6). A pack made for a lower level
(`arm_pack.py make --approx-entries pc|arm|exact`, default `exact`) refuses a build of a higher one; the packs made before this option are `pc` / `arm` packs: use `--supplement-approx pc|arm` with them, or make the pack again.

The report (`OUT/.pc_assets_report.json`, key `provenance`; a summary table is printed at the end) gives, per class and per file, where the content came from: `pc` (derived from the PC data, equal to the ARM within the codec /
quantisation floor), `pc-approximate` (derived from the PC data, known to differ: models whose uv / plane assignment differs, a PC picture kept next to a better ARM one), `arm-supplement` (taken from the ARM Data: whole files, entries,
children, blocks), `placeholder` (a marked stand-in kept, only without `entries`), `missing`; and per archive the entry counts by label, the atlas blocks `pc / arm / empty` per plane, the ui children, with the reason of every
replacement. File status in the coverage table gains `supplemented` (hybrid file); a file that ends up equal to the ARM file is `identical`.
`python3 tools/pc_assets/aar/supp_compare.py --hybrid OUT --arm ARM_DATA` scores a finished tree against the ARM tree by class (byte-identical files / entries / blocks, texel equivalence).

**Result and cost** (final run, all levels, `--prefer pc`, default tolerance; owner's ISOs and ARM Data; details and per-class tables in `local/research/aar_supplement_2026-11-14.md`). Of the 4,985 files: 4,484 pc, 443 hybrid (257 `aar` / `atx` files and the 186 `cddata/trm[2]`
packs with the ARM texture directory), 53 from the ARM Data (the 48 sound / movie files, `OsakaTextureD.aar`, `pdb_uv_cells.bin`, three ui sheets), 5 missing (`port.extra` leftovers); byte-identical to the ARM tree: 635 -> 824 files. Atlases: 96.2 % (car) / 87.6 % (map) of the content blocks stay PC, the rest are ARM blocks; scenery models (of the run with `--supplement-approx pc`, the default of that time; the default `exact` takes 48,684 ARM entries and keeps 42,261):
62,414 pc, 10,615 pc-approximate, 11,111 ARM entries, 6,805 unreachable ARM-only entries not injected. The reimplementation (Windows lane, same executable, ARM-data frames deterministic so the noise floor is 0) renders the title identically to the ARM tree (MAE 76.2 -> 0.0) and the gameplay frames at MAE 0.9 - 2.5 (PC-only tree: 1.9 - 13.1);
**the texel tolerance is the dial** between PC share and fidelity to the ARM render (share of PC content blocks car / map atlases, frame MAE): `--texel-tolerance 32/12` (default) 96 / 88 %, 0.9 - 2.5; `16/6` 90 / 77 %, 0.4 - 1.0; `8/3` 74 / 44 %, 0.04 - 0.13; `0` 62 / 21 % (only PC blocks whose bytes equal the ARM's), 0.000: the 245 atlas files are
byte-identical to the ARM files; the early-frame MAE 0.000 of that measurement was a tree whose model archives were the ARM files (section "Why a PC-derived model draws other pixels"): with PC-derived models the frames differ (MAE 0.23 - 1.34), with `--supplement-approx exact` (the default since 2026-11-15) 115 of 115 frames of seven replays are pixel-identical. The original ARM binary boots through title, menus, Start Check and departure to the Osaki standstill on the complete tree (350 of 350 `aar` files the tree's own, no crash); the RPi5 loader sweep reads all 350 archives (95,087 entries) without a failure.
Cost on a shared 4-core machine (`--jobs 3`, nice 10), measured end to end from the two ISOs with a fresh work directory: 114 minutes wall clock (287 CPU minutes): the ARM-derived chain 94 minutes (the six line searches; a rerun: all 384 tasks up to date), the conversion and merge of all 4,930 jobs 20 minutes; a cold rerun produces byte-identical files; changing only the tolerance or the entries mode: 1 - 5 minutes (the PC products are cached in `WORK/pc_product`).
Disk: `WORK` 3.3 GB (PC tree 2.7 GB, `arm/` 68 MB, `pc_product/` 548 MB), `OUT` 2.1 GB. `meta` without `entries` additionally needs Pillow (sky grades); the chain needs numpy and scipy (the dev-time placement matcher of `aar/textures_oracle.py`).

## ARM asset package: the supplement without the ARM Data directory (`--arm-pack`)

`--arm-data` reads the owner's whole ARM `Data` directory (1.7 GB) and measures the atlas layout from it (the 94 minute chain, which needs scipy). An **ARM asset package** ("pack") holds exactly what the supplement
consumed from that directory, computed once, so that every later build needs neither the directory nor the measurement:

```
python3 tools/pc_assets/arm_pack.py make --arm-data ARM_DATA --cd1 CD1.iso --cd2 CD2.iso --work WORK --out PACK.armpack   # once (needs the ARM Data)
python3 tools/pc_assets/arm_pack.py verify PACK.armpack                      # manifest, sizes, sha256, zip integrity
python3 tools/pc_assets/arm_pack.py info PACK.armpack                        # what it holds: sizes per component / class, what it was made for

python3 tools/pc_assets/pc_iso_to_arm_data.py --cd1 CD1.iso --cd2 CD2.iso --work WORK --out OUT --arm-pack PACK.armpack  # the same tree, no ARM Data
```

**The frame-identical tree** (every 3D frame pixel-identical to the ARM tree's, section "Why a PC-derived model draws other pixels"): make the pack once with the ARM Data, build from the two ISOs and the pack alone:

```
python3 tools/pc_assets/arm_pack.py make --arm-data ARM_DATA --cd1 CD1.iso --cd2 CD2.iso --work WORK1 --out dgf_exact_all_exactmodels.armpack --pack-tolerance 0 --entries all --jobs 3     # once; --approx-entries exact is the default
python3 tools/pc_assets/pc_iso_to_arm_data.py --cd1 CD1.iso --cd2 CD2.iso --work WORK2 --out OUT --arm-pack dgf_exact_all_exactmodels.armpack --texel-tolerance 0 --supplement-entries all --jobs 3
```

(`--supplement-approx exact` is the default of the second command; 123.8 MB pack, 23 minutes for the build on a loaded 4-core machine; the tree equals the `--arm-data` tree of the same options in all 4,980 files.)

`--arm-pack` is an alternative to `--arm-data` (the two are mutually exclusive) with the same levels and flags (`--supplement`, `--prefer`, `--supplement-entries`, `--texel-tolerance`, `--include-port-extra`, `--jobs`, the provenance report). The tree it builds is
**byte-identical to the `--arm-data` tree** at the same parameters (every file, md5; the state / report files differ only in the job fingerprints and the layout / pack lines): the policy code is shared, the two ARM sources (`aar/supp_source.py`: the directory, `aar/supp_pack.py`: the pack)
answer the same questions (the ARM directory as the template of every archive, model verdicts, equality facts, the texel merge), the pack from recorded facts, the directory from the real ARM bytes.

**What a pack is.** A directory of plain files (copy, list and verify it with ordinary tools; ZIP members with fixed order and timestamps, so `make` is deterministic): `manifest.json` (format name and version, the converter versions and the fingerprint of the PC inputs it was made for, the texel tolerance, the entries mode, the media setting, the
component list with size and sha256, a content accounting; no timestamps), `index.tsv.xz` (name, size, md5 of the 4,985 ARM files), and the components

| component | holds | needed for |
|---|---|---|
| `layout.zip` | the ARM-derived chain results: the 255 placement maps (186 car atlas maps incl. the `uv_exc` table, the map atlas placements and indexes), the ui child table, the plane ids, the sky grades, the fingerprints of the PC inputs of all 386 tasks | `meta`, `entries`, `texels` |
| `archives.zip` | per archive the ARM directory as the TEMPLATE (ids, names, flags, order, container fields), the facts the policy derives from ARM bytes (model verdicts, multi-mesh sets, equality of object definitions / raw images, the atlas plane records) and the ARM entries the supplement takes (stored bytes verbatim); per `cddata/trm[2]` pack entry 0 | `meta`, `entries`, `texels` |
| `texels.zip` | the ARM atlas blocks the PC composite does not reproduce within the pack tolerance (a bitmap and the 8 byte ETC1 blocks per stream) | `texels` |
| `entries_all.zip` | the ARM-only entries the original cannot reach (only `--entries all`) | `--supplement-entries all` |
| `files.zip` | whole ARM files that are not media: `OsakaTextureD.aar`, `pdb_uv_cells.bin`, the four ui sheets, the classes of `--whole` | `files`, the ui sheets |
| `media.zip` | the 48 ARM-only sound / movie files (optional) | `files` |

**Tolerance.** The texel component depends on the tolerance: `--pack-tolerance MAX[/RMS[/AMAX/ARMS]]` (default the converter's 32/12/32/12) stores the ARM blocks that the PC composite misses by more than that (plus blank blocks whose bytes differ) and the per-plane counts of the rest.
A build with `--texel-tolerance` equal to or looser than the pack's (every component at least as large) is exact (bytes identical to the `--arm-data` build; at the pack's own tolerance the provenance statistics too, at a looser one the block counts except the deviation maxima); a tighter one is refused with the message
(`--pack-tolerance 0` stores everything the exact mode needs: the 245 atlas files byte-identical to the ARM files, and serves every tolerance). **Entries:** `--entries reachable` (default) keeps the ARM-only entries the original can reach, `--entries all` also the 6,805 unreachable ones (`--supplement-entries all`). **Model entries:** `--approx-entries exact` (make, the default) keeps the ARM entry of every scenery / car / BG / effect model that is not byte-identical or draw-equal to the PC-derived one (47,217 entries; a build with `--supplement-approx exact`, also the default); `arm` keeps only the models whose uv / plane differ (22,185 entries), `pc` none of them (the PC-approximate models stay PC). The `exact` pack with `--pack-tolerance 0 --entries all` is **123.8 MB** (`archives` 62.5, `texels` 36.8, `media` 10.3, `files` 7.3, `entries_all` 3.5, `layout` 3.4, `index` 0.1), 17.1 MB more than the `arm` pack of the same parameters (106.7 MB).
**Media:** `--media exclude` leaves the 48 sound / movie files out (about 10 MB): a build from such a pack reports those files as `missing` (with the reason) and is otherwise unchanged. `--whole CLASS ...` additionally keeps whole ARM files for `--prefer CLASS=arm`.

**Levels.** The pack serves the `--supplement` sets that contain `meta` and `entries` (optionally with `texels` and / or `files`; the default is all four): those keep the PC build the pack was made against. The other combinations rebuild the PC archives differently (`entries` or `texels` without `meta`: no car uv exceptions; `meta` without `entries`: the graded skies; `files,meta`:
the generated layout; `files` alone: no archives are rebuilt, every ARM file is copied whole), so the ARM facts recorded for the default build do not describe them: the pack refuses them up front with that message (`--arm-data` serves every combination).

**It cannot** be used with a different PC input: every archive record is bound to the md5 of the PC product the pack was made against, and the PC inputs of the 386 layout tasks are fingerprint-checked before anything is built; another PC tree, converter change that alters the rebuilt archives (`--aar-quality`, `--compress`, a model / texture module change) or option is refused
with the file name and "make the pack again". It does not hold the ARM payloads the PC build reproduces (scenery models, car models, most atlas blocks: that is why it is small), not the 94 minute measurement inputs (the ARM atlases), not `--include-port-extra all` files (the leftovers), and `--prefer CLASS=arm` needs `--whole` for the class.
It does not need the ARM Data, scipy or Pillow (the sky grades are stored). Sizes and times (owner's ISOs and ARM Data, shared 4-core machine at nice 10, `--jobs 3`): the default pack (tolerance 32/12, reachable entries, media) is **57.5 MB** (`archives` 28.5, `texels` 8.0, `layout` 3.4, `files` 7.3, `media` 10.3, `index` 0.1; 47.2 MB without media); `--pack-tolerance 0 --entries all` is **89.8 MB** (`texels` 36.8, `entries_all` 3.5; 79.5 MB without media); the class / component table is `arm_pack.py info`.
`make` from a finished layout work directory takes 6 minutes (recording run 3.5, assemble 1, replay 1.5); from scratch (fresh work directory, the two ISOs, the layout chain measured: 91 min 33 s wall clock with `--jobs 3`) the pack is byte-identical in every component (sha256) and in the manifest to the one made from the earlier layout. A complete build from the two ISOs with `--arm-pack` and the ARM Data hidden took 16 min 25 s (the `--arm-data` build: 113 min 51 s): the same 4,980 files, byte for byte.

**Legal.** A pack contains the original rights holders' assets (ARM entry payloads, atlas blocks, sound / movie files): it is the owner's personal copy for personal use, never committed, never redistributed. Keep it out of the repository and out of the open-source package (`.gitignore`: `*.armpack`, `armpack/`; the package builder drops pack files;
`arm_pack.py make` refuses to write inside a git work tree or a folder named `*opensource*`).

## Why a PC-derived model draws other pixels (frame identity, round 7, 2026-11-15)

**Symptom.** A tree built with `--texel-tolerance 0` (all 245 atlas files byte-identical to the ARM files) renders the title, the menus and the HUD pixel-identically and runs the identical simulation, but its 3D
scene differs from the ARM tree's: mean MAE 0.23 - 1.34 (max 2.59, 8-bit levels) over seven replays (Yamanote 01 day, Yamanote 06 night, Chuo 13, Tokaido 44, Osaka 32 dusk, Osaka 33 autodrive, Chuo 23 night).
Swapping ALL ARM archives into such a tree gives MAE 0.000, so the difference sits in the rebuilt archives, not in the atlases, the cddata or the code.

**Where the error sits** (ablation on the Windows PC, one exe, the replays' frames at the same swaps; the pack-built tree of the earlier default with the ARM version of one class swapped in; MAE against the ARM tree's frames, mean / max over the frames (n);
24 frames over six replays chosen from the station stops, the running stretches and the worst frames of each: day, night, dusk, with the rain / fog particle mesh of Osaka in view; `tools/lane/fx/attr_table.py`; the "none" row is the earlier tree's frames of the same swaps, which this round's exe reproduces bit for bit (checked on Osaka 32)):

| ablation: the ARM version of ... | Yamanote 01 day | Yamanote 06 night | Chuo 13 | Tokaido 44 | Osaka 32 dusk | Chuo 23 night | all frames |
|---|---:|---:|---:|---:|---:|---:|---:|
| none (pack tree of the earlier default) | 1.474 / 2.585 (5) | 0.453 / 0.628 (4) | 1.074 / 1.790 (4) | 0.691 / 1.024 (4) | 0.376 / 0.722 (3) | 0.264 / 0.308 (4) | 0.768 / 2.585 (24) |
| scenery `geometry` entries (10,583: another tile / crop or plane of the atlas block) | 0.268 / 0.590 (5) | 0.097 / 0.183 (4) | 0.679 / 0.782 (4) | 0.617 / 1.001 (4) | 0.156 / 0.201 (3) | 0.157 / 0.196 (4) | 0.334 / 1.001 (24) |
| scenery `full` entries (20,100) | 1.222 / 2.467 (5) | 0.365 / 0.560 (4) | 0.430 / 1.034 (4) | 0.122 / 0.198 (4) | 0.263 / 0.637 (3) | 0.118 / 0.154 (4) | 0.460 / 2.467 (24) |
| &nbsp;&nbsp;of them: sphere / s16 position only (6,990) | 1.474 / 2.585 (5) | - | - | - | - | - | 1.474 / 2.585 (5) |
| &nbsp;&nbsp;of them: + uv rounding (4,154) | 1.461 / 2.546 (5) | - | - | - | - | - | 1.461 / 2.546 (5) |
| &nbsp;&nbsp;of them: triangle / vertex order or count (3,809) | 1.453 / 2.574 (5) | - | - | - | - | - | 1.453 / 2.574 (5) |
| &nbsp;&nbsp;of them: structure: material records, texture table, blocks (5,147) | 1.256 / 2.516 (5) | - | - | - | - | - | 1.256 / 2.516 (5) |
| 93 car archives (5,263 entries) | 1.472 / 2.584 (5) | 0.451 / 0.628 (4) | 1.074 / 1.790 (4) | - | - | - | 1.036 / 2.584 (13) |
| BG / BG0 / BG1 (3 entries) | 1.461 / 2.584 (5) | 0.446 / 0.621 (4) | - | - | - | - | 1.010 / 2.584 (9) |
| Effect.aar (5 entries) | 1.474 / 2.585 (5) | - | - | - | 0.342 / 0.691 (3) | - | 1.050 / 2.585 (8) |
| Rain.aar (1 entry) | - | - | - | - | 0.376 / 0.722 (3) | - | 0.376 / 0.722 (3) |
| JoinModel.aar (87 entries) | 1.474 / 2.585 (5) | - | - | - | - | - | 1.474 / 2.585 (5) |
| YamanoteBModel.aar (the whole archive) | 0.015 / 0.029 (5) | - | - | - | - | - | 0.015 / 0.029 (5) |
| YamanoteAModel.aar | 1.474 / 2.585 (5) | - | - | - | - | - | 1.474 / 2.585 (5) |
| both Yamanote scenery archives | 0.015 / 0.029 (5) | - | - | - | - | - | 0.015 / 0.029 (5) |
| ChuoModel.aar | - | - | 0.035 / 0.046 (4) | - | - | - | 0.035 / 0.046 (4) |
| TokaidoModel.aar | - | - | - | 0.048 / 0.061 (4) | - | - | 0.048 / 0.061 (4) |
| OsakaModel.aar | - | - | - | - | 0.043 / 0.056 (3) | - | 0.043 / 0.056 (3) |
| everything (= the tree of the exact mode) | 0.000 / 0.000 (5) | 0.000 / 0.000 (4) | 0.000 / 0.000 (4) | 0.000 / 0.000 (4) | 0.000 / 0.000 (3) | 0.000 / 0.000 (4) | 0.000 / 0.000 (24) |

* The scenery archives of the replay's own line carry 97 - 99 % of the error (Yamanote 01: 1.474 -> 0.015, Chuo 13 1.074 -> 0.035, Tokaido 44 0.691 -> 0.048, Osaka 32 0.376 -> 0.043; swapping `YamanoteAModel.aar` changes none of the five Yamanote 01 frames). The rest is the sky domes (BG / BG0 / BG1: -0.013 at Yamanote 01, -0.007 at Yamanote 06),
  the Effect mesh of the rain / fog particles (-0.034 at Osaka 32: the draws exist, `DGF_NO_RAIN=1` changes those frames by 0.03 - 0.05; the particle mesh is `Effect.aar`'s `rain3D050`, `Rain.aar`'s own entry changes nothing), the cars (<= 0.002), `JoinModel.aar` (0 at the frames measured).
* Within the scenery: the `geometry` models (another tile / crop of the atlas block, 822 re-textured in another plane) and the `full` models (the same triangles serialised differently) are both visible and about additive at a frame (Yamanote 01: 1.474 -> 0.268 with the first swapped, -> 1.222 with the second, 0 with both).
  Inside the `full` class (Yamanote 01, 1.474 -> ...): structure differences (material records, texture table, block grouping) 0.218, triangle / vertex order 0.021, uv rounding 0.013, sphere / s16 position only **0.0002** (6,990 entries; MAE <= 0.0004, at most 441 pixels differ per frame, one of them by more than 24 levels): a position differing by up to one quantisation step is almost invisible,
  the visible errors are the texture binding and the draw structure. Exactness (0.000) still needs the ARM entry of the position-only models, too: they are 0.0002 off, not 0.

**What differs, decoded** (`tools/pc_assets/fx_attrib.py`, every differing `.ams` entry of the 350 archives: 36,042 entries = 30,770 scenery (6 archives), 5,263 car parts (93 archives), 9 BG / Effect / Rain; 6.9 million ARM vertices;
each ARM vertex matched to the PC model's vertex of the same atlas plane within 2.2 quantisation steps; counts are entries unless stated):

| cause | scenery | cars | BG / Effect / Rain | drawn? |
|---|---:|---:|---:|---|
| header sphere (centre, radius floats at +0x0c, the position law `raw * f32(ext / 32767) + centre`) differs | 29,371 | 5,194 | 9 | yes: moves every decoded vertex |
| (sphere differs: float-noise level < 1e-6 of the radius / < 1e-3 / larger) | 15,745 / 1,728 / 11,898 | 1,680 / 656 / 2,858 | 4 / 0 / 5 | |
| decoded vertex position bit-identical (matched vertices) | 7.2 % | 1.3 % | 0.3 % | the rest differ by <= 1 quantisation step (61 % <= half a step) |
| index list (triangle and vertex order) differs | 15,503 | 2,875 | 6 | yes: draw order, depth ties |
| vertex count differs (dedup / split of source vertices) | 4,656 | 945 | 0 | no by itself |
| structure differs (flags, material records, texture table, block count / grouping) | 10,623 | 1,018 | 0 | yes: texture binding, draw calls |
| a vertex uv differs: +-1 rounding / larger (tile, crop, plane) | 317,133 / 471,982 vertices in 18,267 entries | 50 / 1,405 vertices in 409 entries | 397 / 0 vertices | yes |
| vertices in an atlas plane the PC model does not use (re-textured polygons) | 94,022 (822 entries) | 0 | 0 | yes |
| block sphere differs (index list equal) | 14,997 | 2,358 | 3 | yes in the original (per block culling) |
| normal differs | 6,928 | 1,765 | 3 | no in the reimplementation (flat base colour), yes in the original's loader |

Exclusive first cause (structure, order / count, uv, sphere and position only): scenery 10,623 / 5,959 / 7,178 / 7,010; cars 1,018 / 1,972 / 1 / 2,272; BG / Effect / Rain 0 / 6 / 2 / 1.
The old verdicts: scenery `full` 20,155 + `geometry` 10,615 (`pc-approximate`: 9,644 with the same planes but another tile / crop of the atlas block, 822 with polygons in another plane), cars 4,870 + 393, BG / Effect / Rain `full` 9.

**Why none of it is recoverable from the PC data.** The PC release is the PS2 serialisation of the same authoring models: the PS2 packets group the polygons by texture binding (the ARM order is the authoring order), the PS2 floats carry about
3e-6 relative noise against the ARM positions, and the ARM tool bounds each model with a sphere that is tight (the radius equals the distance of the farthest vertex from the stored centre to 1e-4 in 100 % of 300 Yamanote A models) but whose centre is none
of the standard fits of the ARM vertices themselves (same models: Ritter in the ARM order 39 % within 1e-4 of the radius, bounding-box centre 12 %, centroid 3 %, minimal ball 0 %; the PS2 record's bound ball / box is another quantity: its radius / 1.005 equals the ARM radius to 1e-3 in 7 of 400 models). Quantised on another sphere, every raw s16
differs (the PC world position re-quantised on the ARM sphere equals the ARM raw value for 67 % of the vertices only: the PC raw values are rounded once already). The +-1 uv rounding differences (ARM - PC = -1 in 82 %, +1 in 18 %) are tie cases
of a float evaluation order the PC data does not fix. A model that differs in any of these fields draws other pixels (measured above: the structure / tile / plane / order differences visibly, the position-only differences by a few pixels per frame at a few levels). Decode-level equality (`aar/models_draw.py`: the position law with the model sphere, material -> texture plane, uv, triangle sequence per block, block sphere, normals; not the vertex numbering) holds for
2 of the 36,042 differing entries only (one in `ChuoModel.aar`, one in `YamanoteBModel.aar`: the same triangles, another vertex numbering).

**The fix: `--supplement-approx exact` (the default).** A PC-derived model stays only when it is byte-identical to the ARM entry or draw-equal in the sense above; every other model is the ARM entry (stored bytes verbatim). The ui sheets come from the ARM file whole (`DiaThumb.atx`). The PC data still
provides everything else: of the 90,945 entries of the six scenery archives 42,261 are the PC-derived ones (42,259 byte-identical, 2 draw-equal), of the 10,575 car entries 5,303, the object definitions, the atlas blocks the PC composite reproduces, the audio, menus, maps, ... `--supplement-approx arm` keeps the `full` models PC (frame MAE 0.10 - 0.68 mean, max 1.0), `pc` also the
`geometry` models (0.26 - 1.47 mean, max 2.6). The pack made for `exact` (`arm_pack.py make --approx-entries exact`, the default) holds 47,217 ARM model entries (22,185 in the `arm` pack of the same parameters): 123.8 MB with media, 17.1 MB more than the 106.7 MB of the `arm` pack; a pack made for a lower level refuses a build of a higher one with the reason.

**Frames of the fixed tree** (Windows PC, the reimplementation of master 4f0637c8f, one exe for every run, 1280 x 720, fixed step, natural-drive replays of the original's lever logs; reference = the ARM Data's own run; tree = the two ISOs +
`dgf_exact_all_exactmodels.armpack`, ARM Data hidden in a mount namespace, `--texel-tolerance 0 --supplement-entries all`; two runs of the ARM Data with different exe builds and different machine load give bit-identical frames, so the noise floor is 0):

| replay (frames) | before: mean / max MAE (pack tree, earlier default) | after: mean / max MAE | identical frames | simulation: identical `[nat]` records |
|---|---|---|---|---|
| Yamanote 01 day (19) | 1.341 / 2.585 | 0.000 / 0.000 | 19 | 22,029 of 22,029 |
| Yamanote 06 night (19) | 0.387 / 0.641 | 0.000 / 0.000 | 19 | 19,038 of 19,038 |
| Chuo 13 (19) | 0.511 / 1.790 | 0.000 / 0.000 | 19 | 18,833 of 18,833 |
| Tokaido 44 (19) | 0.512 / 1.024 | 0.000 / 0.000 | 19 | 28,307 of 28,307 |
| Osaka 32 dusk (15) | 0.229 / 0.722 | 0.000 / 0.000 | 15 | 11,339 of 11,339 |
| Osaka 33 autodrive (12) | 0.437 / 1.495 | 0.000 / 0.000 | 12 | 14,535 of 14,535 |
| Chuo 23 night (12) | 0.241 / 0.421 | 0.000 / 0.000 | 12 | 35,910 of 35,910 |

115 of 115 frames pixel-identical (no console line with an error), and the 2D screens (title, the four line selects, five diagram lists with their thumbnails, Start Check, five options pages, four top menus, three museum pages and its movie page, warning, both result screens in series: 35 frames, FX's exe, ARM Data run against the tree): 35 of 35 identical (with the PC thumbnails of `DiaThumb.atx` the diagram and line select screens were 0.007 - 0.08 off, as the earlier menu comparison recorded). The loader tests on the RPi5 (`tools/lane/aar_val_tests.sh` method, 20 Data-reading tests): all rc 0 on the tree (on the earlier trees `dgf_ams_block_kinds_test`, `dgf_join_car_decode_test` and `dgf_train_model_test`
failed on pinned numbers of the ARM entries); `aar_tree_sweep`: 350 archives, 101,892 entries, 0 failures. The ORIGINAL binary (RPi5, private mount namespace, 350 of 350 `.aar` files the tree's own): title, menus, Start Check, departure, the whole first leg of Yamanote 01 (2,054 m)
to the station stop, the result screens and the next departure; exit status 0 and the same shutdown as the ARM-Data run; the same failed opens (257 distinct paths in each run, identical except 5 sound-file names that follow the run's own random voice choices: `Se*.asn` / `SeTrain*.asn` that the ARM Data does not have either and the `/var/lib/save/cddata` fallback paths that fail the same way), the same voice sequence (29 PCM windows, the same codes in the same order, lengths within 0.3 s except the two result-screen voices); the in-game screenshots of two runs of the original differ by its own wall-clock noise even on identical data (leg start 1.0 / 0.4, result pages 12 - 32 MAE). Byte identity against the ARM tree: aar / atx files 352 of 354 (before: 249; the two: `ChuoModel.aar` and
`YamanoteBModel.aar` carry the two draw-equal entries; the gameplay frames, the loader tests and the original binary ran on the tree before the ui sheet became the ARM's: the two trees differ in `DiaThumb.atx` only), entries `aar.model` 90,943 of 90,945 (before 60,175), `aar.section` 10,575 of 10,575 (5,312), `aar.bg` 27 of 27 (24), `aar.effect` 95 of 95 (89); against the `--arm-data` tree of the same options the pack-built tree is identical in all 4,980 files (md5, mp4 included).
**Why the earlier "tolerance 0: MAE 0.000 on 18 Windows frames" held** (agent HY): its tree was HY's complete hybrid tree with the atlas files of a `--only aar.section_tex aar.texture --texel-tolerance 0` run overlaid by `mk_tree.py`, which took
EVERY `*.aar` / `*.atx` of that run's output directory; with `--only` the other classes are `fallback` = ARM copies (log table: fallback 6 `aar.model`, 93 `aar.section`, 4 `aar.bg`, 2 `aar.effect`), so the model, car, sky and effect archives of that tree were the ARM files
and only the atlases were tested. HY's 18 scenario frames (osaki_matched, start0..3, move0..3: a few hundred swaps into a run) rendered with the exe of this round: the earlier pack-built tree (PC-derived models) gives MAE 0.24 - 1.26 on 17 of the 18 (the frame at exit of osaki_matched is identical), so the claim cannot hold for a tree with PC-derived models; the pack-built tree of the exact mode: 18 of 18 identical (`tools/lane/fx/scn_hy.sh`).

## Exactness at a glance (final PC-only build, `--rebuild-aar --aar-layout pc`, no ARM file read; the owner's ARM tree used only to score it)

| class | files | against the ARM files |
|---|---:|---|
| `cddata.*` (maps, 2D, menus, fonts, diagrams, views) | 865 | 630 byte-identical + 4 equivalent of the 634 whose content matches (231 converted); `cddata.trm` / `trm2` (186) ARM form with a placeholder texture directory entry; `cddata.se` (40) rebuilt banks |
| `asn.*`, `audio.wav`, `video.mp4` | 3,755 | converted (lossy / re-encoded); 48 ARM-only files absent |
| `port.extra` | 11 | 5 byte-identical (`map.dat.decoded`, four `map.dat.tile14.ppm`), 6 not derivable |
| `aar.section` (93 car model archives) | 93 | converted: ids, names, directory order identical; positions within 1.3 quantisation steps; uv / triangle sets approximate; no byte-identical |
| `aar.section_tex` (186 car atlases) | 186 | converted: texel content from the PC textures, the layout is generated (positions equal the ARM's for ~19 % of the blocks), ETC1 bytes never identical |
| `aar.texture` (59 map atlases), `aar.model` (6 scenery archives) | 65 | converted: generated layout, every placed model self-consistent; no byte-identical |
| `aar.bg`, `aar.effect` | 6 | converted: BG skies exact where the PC sky is the ARM sky (8 of 14), the others substitutes; Effect: 8 of 23 meshes from PC data, the rest marked stand-ins |
| `ui.atx` | 4 | 3 converted from the PC menu packs, `Warning.atx` a marked placeholder |

What is exact: the container layer of every `aar` (header, directory, names, ids, hashes: 350 of 350 equal to the ARM files), ALLZ streams, the `cddata` copies, the five `port.extra` files.
What is approximate: every atlas texel (PC 4-bit textures against the ARM authoring images), the ETC1 bytes (see below), the atlas positions, model vertex order / spheres / uv at crops.
ETC1: `--aar-quality fast` (default) writes average-colour blocks; no quality is bit-exact. Measured on exact sources (Effect.aar holds each image as a raw BGRA `.aig` next to the `.atx` made from it,
13,888 blocks; `python3 tools/pc_assets/aar/verify.py etc1-src ARM_DATA`): bit-identical blocks fast 75.7 %, exact 76.1 %, medium 65.6 %; 100 % of the exactly representable blocks for `exact` /
`medium`. The ARM tool's base colour search is not identified; the engine's own compressor in the original binary is degenerate (it ignores the modifier table) and cannot be the source of the ARM files
(`local/research/aar_etc1_encoder_2026-11-14.md`).

## Usage

```
python3 tools/pc_assets/pc_iso_to_arm_data.py \
    --cd1 DENGO_FINAL_JAP_PC_CD1.iso --cd2 DENGO_FINAL_JAP_PC_CD2.iso \
    --out converted_Data \
    [--work DIR]                    # extracted PC tree + inventory (default OUT.work, ~2.8 GB)
    [--fallback-arm-data ARM_DATA]  # fill every file that cannot be produced from the PC data
    [--only CLASS ...]              # e.g. cddata  cddata.mapdata  asn  video.mp4
    [--verify-against ARM_DATA]     # byte compare with the owner's ARM tree
    [--compress allz|none]          # ALLZ-wrap files like the ARM tree, or keep them raw
    [--audio-format auto|wav|vorbis|pcm]  # sound payload in the ALSN files (default wav; see below)
    [--trm-mode arm|pc]             # train model packs: ARM form (default) or the PC file as is
    [--prefer-arm NAME ...]         # keep the ARM copy of these classes/paths (needs --fallback-arm-data)
    [--jobs N] [--list-classes] [--pc-tree DIR | --no-extract]
    [--rebuild-aar [--aar-layout pc|arm] [--aar-only CLASS ...] [--aar-placement DIR] [--aar-metadata DIR] [--aar-extra-tables DIR] [--aar-quality fast|medium|exact] [--ui-atx placeholder|arm]]
```

`--list-classes` shows the classes (`cddata.*`, `asn.*`, `video.mp4`, `aar.*`, `ui.atx`, `audio.wav`,
`port.extra`) with the number of ARM files each one covers. `--only` takes class names or prefixes.

Every stage is deterministic and resumable:

1. **extract** - ISO9660 -> InstallShield cabinet (`data1.hdr` + `data1..3.cab`, spread over both
   discs) -> the application tree in `work/cab_files` (files whose size and md5 are already in
   `.inventory.json` are skipped; every file is md5-verified against the cabinet).
2. **inventory** - `work/pc_inventory.tsv` (path, size, md5, type) of every PC file.
3. **convert** - one job per file of the expected ARM tree (`arm_tree_manifest.tsv.gz`: names, sizes
   and hashes of the ARM build's files, no content). A job is skipped when its input fingerprint
   and output are unchanged (`OUT/.pc_assets_state.json`); `--jobs` runs them in parallel.
4. **fallback** - files that cannot be produced from the PC data are copied from `--fallback-arm-data`.
5. **report** - coverage per class, printed and written to `OUT/.pc_assets_report.json`.

Coverage statuses: `identical` (byte-identical to the reference ARM file), `equivalent` (same
decoded content, different ALLZ byte stream), `converted` (produced from PC data; content differs
from the ARM file or only functionally equivalent: lossy audio, re-encoded movies, ...),
`fallback` (copied from the ARM directory), `missing`.

## What converts

| classes | how | exactness against the ARM files (owner's tree) |
|---|---|---|
| `cddata.*` (maps, 2D, menus, fonts, diagrams, views, ...) | the PC file wrapped in ALLZ the way the ARM build stores it | 630 byte-identical, 4 equivalent, of 634 files whose content matches |
| `cddata.trm`, `cddata.trm2` | ARM form of the PS2 train-model packs (texture indices zeroed, one-entry texture directory with a placeholder) | entries 1..4 byte-exact; entry 0 is a placeholder (not derivable) |
| `cddata.2d/common/menu` (5 files) | PC variants: Windows keyboard glyphs instead of PS2 pad glyphs | content differs |
| `cddata.se` | sound-bank tables rebuilt with SPU-ADPCM bodies | head identical for 37 of 40, body ~40-47 dB |
| `asn.*` (voices, effects, music, movie sound) | RIFF PCM from the PC -> `ALSN` container with a RIFF WAVE payload (default, stdlib only, loaded by the original through its WAV loader) or an Ogg Vorbis payload (`--audio-format vorbis`, ffmpeg) | lossy original: SNR ~20 dB against the ARM Vorbis decode |
| `video.mp4` | PC MPEG-1 movies -> H.264 with ffmpeg at the ARM resolution | same frame count and duration, not bit-identical |
| `aar.*`, `ui.atx` | the default: not produced, taken from `--fallback-arm-data`; with `--rebuild-aar` rebuilt from the PC data where the modules below can (section "Rebuilding the `*.aar` / `*.atx`") | `--fallback-arm-data` / `--rebuild-aar` |
| `port.extra` (11 files of the reference directory that are not game files) | 5 are derived from the PC data (`map.dat.decoded` = the PC `map.dat`; the four `map.dat.tile14.ppm` = texture 14 of the map pack as P6 RGB); the other 6 (`pdb_uv_cells*.bin` and its backups: the reimplementation's research table, `Tok31_3.aar.bak`) are porting artefacts without a PC source | 5 byte-identical; 6 not produced (`--fallback-arm-data`) |

**Sound files and the original binary.** The ALSN header flag bit 1 selects the payload path. With bit 1 clear
(a raw PCM payload) the original's loader ends in `ALSoundImpOAL::Setup(NULL)` and the game crashes at the title
(gdb backtrace in the note), so `--audio-format pcm` is only for the reimplementation. The default `wav` and the
optional `vorbis` both use the generic content-dispatched path (`ALSoundImp::CreateTry`).

Details, formats and evidence: `local/research/pc_assets_mapping_2026-11-11.md`.

## Requirements

Python 3.8+ (developed on 3.13). The non-aar converters use the standard library only. `--rebuild-aar` additionally needs numpy (also for the `port.extra` tile dumps); Pillow / scipy
are only used by the dev-time analysis tools (`aar/textures_oracle.py` matcher, `tools/lane/aar_val_compare.py`), not by the PC-only build; the supplement mode (`--arm-data`) runs that matcher inside the driver, so it needs scipy (`--arm-pack` restores the matcher's results from the pack: numpy only)
(and Pillow for the sky grades of `meta` without `entries`). A C compiler (`cc`/`gcc`/`clang`) is optional but recommended:
it speeds up the ALLZ encoder to 1.5-3 MB/s per core (identical bytes; without one the converter writes raw files unless `--compress allz` is forced, which runs ~100x slower) and compiles the ETC1
encoder of `aar/etc1.c` at first use into `$AAR_CACHE_DIR` (default `~/.cache/pc_assets`; without a compiler a plain 4-bit average encoder in Python is used, far slower and of lower quality).
`ffmpeg` is needed for the movie classes (and the optional Vorbis audio). Disk: 2.7 GB for the extracted tree (`WORK`) plus 2.0 GB for the output (ALLZ + WAV sounds; 1.7 GB with Vorbis sounds, 3.1 GB raw).
Time: about an hour for everything on a loaded 4-core machine (see "Quick start"); the ETC1 quality `exact` makes the atlas encoding 5-8x slower than `fast`.

## Tests

`python3 -m unittest discover -s tools/pc_assets/tests -p "test_*.py"` (about 4 minutes): 281 tests (88 s with the data and the compiled helper cached); every test that needs the owner's data skips without it (79 skips on a machine without data:
a clean `git archive` checkout, no ISO, no tree). The data-dependent tests read `PC_ASSETS_CD1` / `PC_ASSETS_CD2` (the ISOs; default: next to the repository root), `PC_ASSETS_TREE` (an extracted
application tree), `PC_ASSETS_ARM_DATA` (the owner's ARM `Data`) and `PC_ASSETS_AAR_PLACEMENT` (placement maps measured on the ARM atlases, for the ARM-layout tests); `AAR_CACHE_DIR` selects the
compiled-helper cache and `AAR_NO_ACCEL=1` forces the pure-Python codec; `SUPP_TEST_TMP` (a directory with room for a few hundred MB) holds the scratch of the supplement tests (`tests/test_supplement.py`, `tests/test_arm_pack.py`: the synthetic pack round trips need no data). A dry run of the driver needs no data: `python3 tools/pc_assets/pc_iso_to_arm_data.py --list-classes`.

## Modules

`iso9660.py`, `ishield.py` (readers), `pcsrc.py` (ISO -> cabinet -> tree), `armtree.py` +
`arm_tree_manifest.tsv.gz` (expected ARM tree, `make_arm_manifest.py` regenerates it from an ARM Data
directory), `allz.py` (codec), `cddata_conv.py`, `model_conv.py`, `audio_conv.py`, `movie_conv.py`
(converters, interface in `jobs.py`), `arm_supplement.py` + `aar/supp_*.py` (supplement mode, see above; `aar/supp_source.py` / `aar/supp_pack.py` / `arm_pack.py`: the ARM sources and the ARM asset package, see "ARM asset package"), `mapping_report.py` (tables for the mapping note), `tests/`
`aar/models_draw.py` (decode-level render equivalence of two ALMS entries: the policy of `--supplement-approx exact`), `fx_attrib.py` (decode-level causes of the differences between a rebuilt tree's models and the ARM Data's, numpy + scipy; `features` / `summary`), `tools/lane/fx/` (the replay / ablation / frame scripts of the frame-identity work)
(`python3 tests/test_<name>.py`; env `PC_ASSETS_CD1/CD2`, `PC_ASSETS_TREE`, `PC_ASSETS_ARM_DATA`).

## `aar/` (work in progress: functional rebuild of the `.aar` / `.atx` files)

`aar/libaar.py` (ALAR v2 container reader/writer, bit-exact over all 350 ARM archives), `aar/libalms.py` (ALMS v10 model blocks and
ALOD object definitions, re-emitted bit-exactly from decoded fields for all 50,817 models), `aar/libetc.py` + `aar/etc1.c`
(ETC1 / EC1A codec and the engine's ETCPACK "medium perceptual" encoder, C accelerator compiled at first use into `AAR_CACHE_DIR`
or `~/.cache/pc_assets`, pure Python fallback), `aar/libpack.py` (atlas packer rule inferred from the ARM atlases),
`aar/verify.py` (`container | alms | etc1 | pack` checks against an ARM `Data` directory), tests `tests/test_aar_*.py`.
The ARM files are used only as a development-time oracle; nothing derived from them is stored in the repository.

### `aar/` (rebuild of the ARM `*.aar` model archives from the PC data, work in progress)

`aar/models_ps2.py` (PS2 PDB display-list records: vertices, ADC strips, normals, uv, texture bindings), `aar/models_alms.py` (ALMS v10
parser/builder, byte-exact on 17,472 ARM entries), `aar/models_geom.py` (the conversion laws: x 1/1.005, one Ritter bounding sphere per
entry + s16 quantisation, strip triangulation, normalised normals, per-polygon uv repeat fold), `aar/models_cars.py` (the 93 car archives),
`aar/models_areas.py` + `aar/models_lines.py` (scenery packs: ids from the ELF oki token tables, model converter), `aar/models.py`
(driver: `python3 aar/models.py cars --pc-root TREE --placement-dir DIR --out OUT [--verify-against ARM_DATA]`). The atlas placement
maps come from module B, the archive container from module A (`aar/libaar.py`).
Scenery and the other model archives (W1; run from `tools/pc_assets`): `python3 -m aar.models scenery --pc-root TREE --placement-dir DIR --out OUT --jobs 3
[--with-rails] [--extra-tables DIR] [--verify-against ARM_DATA]` (the five `<Line>Model.aar`; `models_verify.py` compares a rebuilt
entry with the ARM's at the byte / full / geometry level), `python3 -m aar.models bg|effect|rain|join ...` (`models_misc.py`: BG / BG0 / BG1,
Effect, Rain, JoinModel), `aar/models_extra.py` (rail RL models and the other ARM-only entries), `python3 -m aar.models uvusage-scenery` (per-image
uv usage for the atlas packer). Notes: `local/research/aar_models_scenery_2026-11-12.md`, `aar_models_extra_...`, `aar_models_misc_...`. Rules, numbers and what is not derivable:
`local/research/aar_models_2026-11-12.md`. Tests: `tests/test_aar_models_{alms,geom,cars}.py` (env `PC_ASSETS_AAR_PLACEMENT` for the
archive-level test).
What the original can reach (M; `aar/models_reach.py`, note `local/research/aar_models_missing_2026-11-13.md`): `python3 -m aar.models_reach --pc-root TREE [--arm-data ARM_DATA]
[--tree BUILT_DIR] [--placement-dir DIR]` prints, per scenery archive, the oki placements, the reachable keys by reason (oki / wall / rail / signal variant) and, with a built tree, the reachable ids it lacks; the
scenery builder adds the signal head variants the stage lists ask for (`build_model_archive(variants=True)`, base head copies) and the heads built from another pack's record (`aar_conv`). Tests:
`tests/test_aar_models_reach.py` (env `PC_ASSETS_TREE`, optional `PC_ASSETS_ARM_DATA`, `PC_ASSETS_AAR_PLACEMENT`).
Car uv census and the cars' gap pass (CA, note `local/research/aar_cars_ca_2026-11-14.md`; dev time, reads the ARM Data): `python3 -m aar.models_carcensus --pc-root TREE --arm-data ARM_DATA
--placement-dir DIR [--only Chu02_2 ...] [--json OUT] [--set PLANAR_PARTIAL=None]` pairs every ARM car vertex with its PS2 vertex and gives every non-exact polygon one reason (unplaced, const, wrong block,
re-uv, fold, snap, other, rounding), printed as parts affected / only this / vertex rows / visible rows; `--write-exc DIR` writes copies of the car maps with the optional ARM-DERIVED `uv_exc` table (the ARM's uv of the
vertices no rule of the PC data reproduces: keep outside git, report apart; `models_cars.USE_UV_EXC`). `python3 aar/textures_variant.py {cars,gaps} ...` then `derive-night` (the day gap records on the night atlases, the
night picture of every source section) and `merge` (car maps: the new records first, C2's `tx_blocks` shifted by `remap_record_indices`). `python3 aar/textures_livery.py fit --pc-tree TREE --arm-data ARM_DATA --placement DIR --out DIR2` measures the ARM-derived livery tier (per-scanline colour tables `line_lut` and `blank` cells of the pieces the ARM repainted or blanked; read by `textures_build.block_pixels`, absent = no-op). Tests: `tests/test_aar_models_ca.py`.
## aar textures (module B of the `.aar` / `.atx` rebuild)

`aar/textures*.py` rebuild the **textures** of the ARM `*.aar` archives from the PC release's PS2 textures (the ARM Data is a
development-time oracle only; see `local/research/pc_assets_aar_textures_2026-11-12.md` for the measurements):

| module | what |
|---|---|
| `textures.py` | PS2 decode: TXM (T4 / T8 / CT16 / CT24 / CT32 + CLUT, the T8 CLUT interleave), TIM2, `DAT\0` packs -> RGBA with PS2 alpha (0x80 = opaque), `to_rgba8` |
| `textures_etc1.py` | numpy reference ETC1 / EC1A decoder and a simple encoder (module A's `libetc` is the production codec) |
| `textures_oracle.py` | ARM atlas reader (ALAR -> ALTX -> ALIG ETC1 / EC1A / BGRA) and the index-based template matcher |
| `textures_place.py` | placement finder: where each decoded PC image sits in the ARM planes (tile lattices, 1 px clamp gutters, x2 stretches, crops, flat blocks), night planes derived from the day layout |
| `textures_build.py` | plane composer (blocks -> RGBA plane), verification against the ARM planes, archive builder (`libetc` + `libaar`), the ALTX writer |
| `textures_special.py` | the image entries of `BGTexture.aar` and `Effect.aar` from PC textures (exact / substitute / approximate / placeholder per entry) |
| `textures_placeholder.py` | marked neutral placeholders for the ARM-only images and the four `ui.atx` |
| `textures_ids.py` | entry names / ids of the car atlases (rule); map atlas / `OsakaTextureD.aar` ids are ARM metadata read from the placement maps (no PC-derived rule found) |
| `textures_all.py` | `build_all` (cars, maps, Osaka old layout, BGTexture, ui placeholders, Effect images) and the verification report: class `byte-identical / texel-equivalent / differing` + reasons |
| `textures_variant.py` | module T (ARM-baked map texels): `twin` (the day plane holds the NIGHT picture of a texture and vice versa; searched with `textures_oracle.MaskedPlaneMatcher`, a block index without the black / covered blocks), `derive` (extra records of one variant onto the other variant's planes), `gaps` / `gaps-map` (`textures_place.explain_gaps`: crops that fill the gaps between placed cells), `merge --maps-only` (placement dir + extras -> a new placement dir; records may carry `pixels_image` / `pixels_source`, read by `textures_build.compose_plane`), `fill` (generated blocks in empty plane space, not applied) |
| `textures_assoc.py` | module T: model-driven association (ARM and PS2 triangles matched by position: the PS2 texture of a polygon against the ARM atlas texels at the same surface points): `records` (blocks grown around matched points: day or night image), `alias` (the ARM merges near-identical PS2 images into one atlas image: records sharing the cover cell, `status: 'alias'`), `stats` (what the unexplained texels are); `local/research/pc_assets_aar_baked_2026-11-13.md` |
| `textures_census.py` | module MA: census of the unexplained map-atlas texels BY REASON (day / night image of a matched polygon, other colours, re-textured, ARM-only model reachable / unreachable, no model at all): `run` (one line variant; `--cache`, `--labels`, `--with-sources`), `table`, `why` (model side: why placed models stand on textures without an atlas block, CLUT-variant test); `local/research/pc_assets_aar_ma_2026-11-14.md` |
| `textures_mdb.py` | module MA: model-driven blocks (`records`): the ARM triangles matched to the PS2 triangles give the footprint of every region in the plane; inside it the periodic PS2 image at the whole-texel phase predicts the plane, the agreeing unexplained texels become rectangle `crop` records (gutter 0, `src_rect` = offset from the polygons' lattice origin; `mdb_<Line><V>.json`, read by `textures_variant.py merge`); `cells` = whole cells of images that no model names (the ARM atlas holds a block for every image of its tool's list: a picture of any line, also mirrored / rotated: record field `orient`, `textures_build.orient_image`; status `cell`, never a uv target; `cells_<Line><V>.json`); `check` = compose the records alone against the ARM planes |
| `textures_cli.py` | `place-cars`, `place-lines`, `place-singles`, `verify`, `fix-phases`, `build`, `build-all [--verify-against ARM_DATA] [--ui-table JSON]`, `merge-reports`, `gen-ui-table --out JSON` (the ui `.atx` child tables are ARM layout metadata: JSON outside git, `PLACEMENT/ui_children.json`), `report` (`--only ARCHIVE`, `--arm-data` to verify) |
| `layout_pc.py` | module P: the atlas layout GENERATED from the PC data (car lattices from the PS2 uv extents + PRIM rule, scenery lattices, `libpack` packing, night = day positions, synthetic plane ids, stand-ins for missing planes / `OsakaTextureD`); CLI `layout_pc.py --pc-tree PC --out DIR` |
| `layout_verify.py` | module P, dev time: `cars` / `maps` / `rule` checks of the generated layout / the packer rule against the ARM-derived placement maps |
| `textures_ui.py` | module P: DiaThumb / OptionMenu / TitleMenu atlases from the PC menu packs (child ids from the ELF replace tables), Warning marked placeholder |
| `arm_metadata.py` | module P: writes the optional small ARM-derived tables (`plane_ids.json`, `ui_children.json`, `sky_grades.json`, `extra_sources/`) that make the PC-only build carry the ARM ids / rectangles |

Needs numpy (and scipy for the matcher). The placement maps (`/path/to/placement/<ARMArchive>.json`) are metadata derived from
the owner's ARM files: keep them out of git. The ARM-only images (the six night / different-art skies and three night placards of
`BGTexture.aar`, twelve effect textures, the four `ui.atx`) have no PC source: the converter writes substitutes / marked placeholders,
`--fallback-arm-data` stays the faithful option. W2 findings (ETC1 bytes of the ARM planes cannot be reproduced from the 4 bit PC textures, map plane ids, plane grouping,
packer limits, ARM-only images): `local/research/pc_assets_aar_textures_w2_2026-11-12.md`. Tests: `python3 tests/test_aar_tex_{decode,place,special,placeholder,w2}.py`
(real-data tests need `PC_ASSETS_TREE`, `PC_ASSETS_ARM_DATA`; they skip otherwise).

## Rebuilding the `*.aar` / `*.atx` from the PC data (`--rebuild-aar`)

```
python3 tools/pc_assets/pc_iso_to_arm_data.py --pc-tree CAB_FILES --work WORK --out converted_Data_pc \
    --fallback-arm-data ARM_DATA --rebuild-aar --aar-placement PLACEMENT_DIR --verify-against ARM_DATA [--jobs 3]
    [--aar-only aar.section aar.section_tex ...] [--aar-extra-tables DIR] [--aar-quality fast|medium|exact] [--ui-atx placeholder|arm]
```

Quick recipe for the final tree from an existing converted tree: `cp -al converted_Data converted_Data_pc`, then the command above with `--out converted_Data_pc` (the state file of the old tree keeps every non-aar job "up to date"; only the aar files are built; add `--fallback-arm-data` for the files without a PC route).
`--aar-extra-tables` = the per-archive source tables of the scenery archives' ARM-only alias entries (W1, ARM-derived; default `<placement dir>/../extra_sources`).

`aar_conv.py` adds one job per ARM `*.aar` / `*.atx` the modules in `aar/` can produce; every other file (and every file whose job
fails or has no placement map) still comes from `--fallback-arm-data`, or is reported missing without it. `--aar-only` limits the rebuild
to classes (prefix match: `aar` = all of them); `--aar-quality fast` (default: average colours; against the ARM decode of the real PC sources it is closer than `medium` and 3-7x
quicker) or `medium` (the ETCPACK algorithm of the original's runtime compressor). Workers run at `nice 10`, at most `--jobs` (default <= 4) at a time; the
output is deterministic (identical bytes on every run) and resumable (`OUT/.pc_assets_state.json`: a job re-runs only when its inputs, its
placement map or the sources of its module group changed). The ETC1 helper is compiled at first use into `AAR_CACHE_DIR`.
Needs numpy (and a C compiler for speed); the ARM Data is read only to verify (`--verify-against`) and to fill the fallback files.

The coverage report prints, per aar class, counts and MB of: **identical** (byte-identical to the ARM file), **equivalent** (rebuilt
from the PC data and verified against the ARM file as the same pictures / the same geometry within the module's limits: needs
`--verify-against`), **converted** (rebuilt from the PC data, not verified or beyond those limits), **placeholder** (a marked stand-in
image: the four `ui.atx`), **fallback** (the ARM copy), **missing**; `OUT/.pc_assets_report.json` holds the same per file with a note
(what the file was built from, how many entries are exact / substitute / approximated) and the files that were not produced, with the reason.

### Running without the ARM data (`--aar-layout pc`)

```
python3 tools/pc_assets/pc_iso_to_arm_data.py --pc-tree CAB_FILES --work WORK --out converted_Data_pc --rebuild-aar --aar-layout pc [--jobs 3]
```

No file of the ARM tree is read: no `--fallback-arm-data`, no `--aar-placement`, no `--verify-against` (the last two stay OPTIONAL: `--verify-against ARM_DATA` only
reports how close the rebuilt files are; `--aar-layout arm --aar-placement DIR` selects the layout measured on the ARM atlases instead). The files that have no PC route
(`port.extra`, the audio / video classes without a PC counterpart, see the table above) are simply not produced without a fallback.
What happens in the PC-only mode:

* the atlas LAYOUT (which decoded PC image sits at which place of which plane, the tile lattice of every block) is generated from the PS2 geometry and the packer rule by
  `aar/layout_pc.py` (about 5 minutes, cached in `WORK/aar_layout_pc`, regenerated when its code changes) and feeds the car models (UV), car atlases, map atlases and scenery archives unchanged;
* plane entry ids of the map atlases are synthetic (`0x40000000 | line prefix | counter`), unique and consistent inside the build;
* the four `ui.atx` are built from the PC menu packs (child ids from the original's `Replace*MenuTexture` tables in `src/graphics/menu_alias_atlas.h`): DiaThumb 32 + 1, OptionMenu 40 + 1 pictures from
  `menu_mem_us.dat` / `menu_mem_fj.dat` / `lect_mem.dat`, TitleMenu from `title_BG003.TXM` + `title_mem.dat`; Warning is a marked placeholder; the original loads them (the one-child placeholders crashed it);
* the six skies whose ARM art differs from the PC's use the same-name PC sky; `OsakaTextureD.aar` (an unreferenced older layout) is a marked stand-in made of the final Osaka day planes;
  the ARM-only alias entries of the scenery archives (unreferenced by the ELF's id tables) and the baked body sides of 55 car atlases are not produced.

Exactness of the generated layout against the ARM atlases (`aar/layout_verify.py`, dev time; numbers in `local/research/aar_independence_2026-11-13.md`): car blocks with the ARM size 93.2 %, placed exactly 19.1 %,
class 93 / 93, plane height 68 / 93; scenery block sizes 85 - 96 %, positions below 1 % except Join 17 % (the ARM's equal-size ordering and its crops / baked blocks are authoring data). The packer rule itself is the
bottom-left MaxRects of `aar/libpack.py`; it reproduces archives whose rectangle list is complete (Yam43_1 44 / 44).

Validation of the PC-only tree (354 of 354 files, 574 MB): loader sweep 350 archives / 94,532 entries, 0 failures; frames on the reimplementation (Windows lane) closer to the ARM-data frames than the
ARM-measured layout was (Yamanote start MAE 6.20 -> 2.56, Osaka start 11.89 -> 6.31, LineSelect 0.65 -> 0.14); the original ARM `dgf` boots through the title, menus and Start Check to the Osaki standstill on it
(`local/research/aar_independence_2026-11-13.md`, section 8).

**Optional small ARM-derived metadata** (`--aar-metadata DIR`, produced once from the owner's ARM Data by `python3 tools/pc_assets/aar/arm_metadata.py gen --arm-data ARM_DATA --out DIR [--extra-sources DIR] [--pc-tree PC]`; numbers only, outside git):
`plane_ids.json` (the 30 distinct map plane ids: authoring-tool counters, no PC / ELF rule exists), `ui_children.json` (the ARM child rectangles / centres of the four ui files), `sky_grades.json` (colour grade of the six skies with different ARM art), `extra_sources/`
(the alias entry tables). With them the ids / rectangles / alias entries equal the ARM files; without them everything above is generated. What no route gives: baked car body sides, the Plug & Play title / warning art, night-sky horizons, three night placards, twelve effect textures.

`--aar-layout arm --aar-placement DIR` takes the layout measured on the ARM atlases; the most complete set is agent C2's `placement_c2_full` (B's maps with the 186 car maps completed from the ARM models: flat / missed / twin and crop blocks, `tx_blocks`; ARM-derived, outside git).
The older text of this section (a build that reads `--aar-placement` maps measured on the ARM atlases) still applies to `--aar-layout arm`: the placement maps
(`PLACEMENT_DIR/<ARMArchive>.json`, written by `aar/textures_cli.py place-*` from the ARM atlases) feed every car model (UVs), car atlas, map atlas and scenery model; keep them out of git like the trees.

### Using the PC-rebuilt tree

`converted_Data_pc` is a normal `Data` directory: pass it as the first argument of `dgf` or set `DGF_DATA_DIR` (the reimplementation),
e.g. `dgf /path/to/converted_Data_pc -autostart=0:1`. The `.pc_assets_report.json` in it says, per file, whether it is rebuilt,
placeholder or the ARM fallback.

The ORIGINAL ARM `dgf` reads its `*.aar` archives NOT from `./Data` but through `/var/lib/save/../Data` (the lane's `/var/lib/Data`
symlink); only `*.atx`, `cddata/` and `*.asn` come from `./Data`. To run it on a tree, bind-mount the tree over that directory in a
private mount namespace (`unshare -Urm`, then `mount --bind TREE $(readlink -f /var/lib/save/../Data)`; nothing outside the process tree
changes): `tools/lane/aar_val_orig.sh` does that and checks that every `*.aar` the game sees is the tree's own file.

### Integration tests on the real consumers (`tools/lane/aar_val_*`)

`aar/val_trees.py` builds test trees (hard links onto the known-good tree, one aar class swapped for the rebuilt files);
`tools/aar_tree_sweep.cpp` decodes every archive of a tree with the reimplementation's own loaders (container, ALMS blocks, ALTX atlases,
ALOD); `aar_val_impl.sh` / `aar_val_win.sh` run the reimplementation on a tree (RPi5 lane / Windows PC) and capture the gate frames, the
start frames and autodriven moving frames of the four lines; `aar_val_orig.sh` / `aar_val_orig_queue.sh` run the original;
`aar_val_compare.py` lists md5 / MAE / differing pixels per frame against the reference tree and writes crops of the biggest clusters.
Results: `local/research/aar_integration_2026-11-12.md`.

Result of the integration tests with the final tree (`converted_Data_pc`: 354 aar / atx files rebuilt from the PC data, 138 equivalent, 212 converted, 4 placeholder, 0 fallback): it boots and runs on the reimplementation (RPi5 and Windows) and on the original ARM binary (Osaki start, Yamanote); the biggest visible differences are the missing ARM-baked scenery textures (black track bed / windows), the car uv at crops, the substituted skies and the placeholder title art. Per class numbers and the ranked gaps: `local/research/aar_integration_2026-11-12.md`.

### Final validation of the PC-only tree (2026-11-14, `local/research/aar_final_rebuild_2026-11-14.md`)

The whole tree rebuilt from the two ISOs with `--rebuild-aar --aar-layout pc` (354 of 354 `aar` / `atx` files, 0 errors; 4,931 of 4,985 expected files; 2.0 GB, about an hour on a loaded 4-core machine) and
with `--aar-metadata` (ARM ids), validated on both consumers (hybrid trees: ARM Data + the rebuilt aar / atx; the complete built tree on the original and, for five frames, on the reimplementation): reimplementation (Windows lane, MAE against the ARM-data tree) Yamanote start 2.56, Chuo 2.88, Osaka 6.39 (3.52 with the metadata sky grade), Tokaido 5.62,
LineSelect 0.14, moving frames 1.9 - 13.1 (Osaka main frame 13.10 -> 3.72 with the metadata); loader sweep over every archive on the RPi5: 350 archives, 94,779 entries, 0 failures; the ORIGINAL ARM binary boots through title,
menus, Start Check and departure to the Osaki standstill (rc 0, 350 of 350 aar files read from the tree) on ARM Data + the rebuilt aar / atx (both variants) and on the complete built PC-only tree (PC cddata / asn / aar / atx, no ARM file: 268 cddata files opened from it; same frames as the hybrid tree on the reimplementation). ETC1: the engine's own compressor in the original binary is degenerate (it ignores the modifier
table), the ARM tool's encoder is not identified; `aar/verify.py etc1-src` measures any quality against the exact-source pairs of `Effect.aar` (13,888 blocks; fast 75.7 %, exact 76.1 %, medium 65.6 % bit-identical).
Not derivable (listed in the report): 48 ARM-only sound / movie files, 6 `port.extra` porting artefacts, the Plug & Play title / warning art, the twelve effect textures, the night skies' horizons, baked car body sides.
