Audit scripts of local/research/rain_fog_particles_2026-11-11.md (paths are the lane scratch of that session, /code/lane_wt/lmp/ and /code/lane_wt/dsd/orig/o32; adapt before reuse).

meshcmp.py (decoded Effect.aar 0x44530000 against the original's geometry), rainnode.py / camdir.py (node matrices and camera axes recovered from the recorded uMVPMatrix), spawn_search.py (the integer pairs
that reproduce the recorded positions), stream_search.py (the same integers in the glibc seed-1 stream), fallrate.py (fall speed per swap), lamp_lag.py / glow_size.py (the lamp glow scale of the original and the port),
raster_rain.py (software model of the original's visible rain draws), cmp_seq.py (per-car part order and particle draw state), changed.py / mae3.py (screenshot error), etc1.py (ETC1 decoder), tok2.py (recorder token),
rainmesh_lab.cpp / fog_lab.cpp / effdump_all.cpp (host-side labs on assets/ and graphics/ headers, compiled with -Isrc: Effect.aar decode, billboard node, archive listing).
