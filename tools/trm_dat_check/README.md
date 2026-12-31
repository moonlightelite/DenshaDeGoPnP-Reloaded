# trm_dat_check: decode check for cddata/trm*/<name>.dat

Reads one original container file and checks that the implementation's own decoder unwraps it. It does not touch the
loader, and it writes nothing into the game data.

## What it checks

1. The file starts with the ALLZ header (`dgf::allzHeaderCheck`, `src/assets/allz.h`).
2. `dgf::allzDecompress` (`src/assets/allz.h`) returns exactly the declared uncompressed size.
3. The decompressed stream starts with the DAT magic `0x00544144` ("DAT\0").
4. The object table `{u32 offset, u32 size} x count` is gap-free and ends at EOF. The layout is documented in
   `src/assets/tlist_loader.h`, lines 2-9.
5. Objects 0..3 of the outer container are walked. An object whose first word is the DAT magic is a nested container.
   Every leaf is searched for the keys 510, 511, 512 and 513 among its first 64 words, and each leaf's first words are
   printed.

## Provenance of the decoder

`src/assets/allz.h` is the implementation's own ALLZ decoder. Its header says it is a clean-room reimplementation
against the spec (BLOCK_G_PROGRESSION.md G5 and spec/structs/dgf_file_format_structs.h), reverse-engineered from
ALLzDecoder::Decode (0x3c0320) and verified against game data including taikou/tlist08_0.dat. The harness uses
it unchanged.

## Build and run (on the RPi5 only)

The brief allows only local syntax checks on the dev host, so build and run on the RPi5 under the lane tag `gl_diff`:

    scp tools/trm_dat_check/trm_dat_check.cpp <user>@<lan-host-1>:impl_lane/gl_diff/harness/
    ssh <user>@<lan-host-1> 'cd ~/impl_lane/gl_diff/harness && \
      g++ -std=c++17 -O1 -Wall -I$HOME/impl_lane/gl_diff/src/src trm_dat_check.cpp -o trm_dat_check && \
      ./trm_dat_check ~/dgf_orig_run/Data/cddata/trm2/yam46_1.dat'

The include path is the lane's synced source tree (`~/impl_lane/gl_diff/src/src`, which holds `assets/allz.h`).
The exit code is 0 only when each of the four keys is found in a leaf of objects 0..3.

## Result on 2026-10-17 (candidate tree, trm2 and trm files)

- Both files: ALLZ header ok; decompressed 356,896 bytes (equal to the declared size); DAT magic ok; outer count 5;
  table gap-free and ends at EOF.
- Objects 0..3 are nested containers with 1, 15, 15 and 7 objects. 38 leaves are visited in the trm2 file.
- Keys 510, 511 and 512: no hit in any leaf (first 64 words).
- Key 513: 9 leaves carry the value 513 at word 44. This is not interpreted as a key. The leaf headers are not yet
  identified (first word 0, float-like words 1-2), so the hit is not a model key match.
- The six-record check by key is NOT confirmed. The exit code is 1.

## Not done

- The leaf format is not identified. Decoding it needs the original's leaf reader, which is not yet decompiled.
- The taikou call site's param_4 (trm2 selection) is not yet confirmed.
