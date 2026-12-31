#pragma once
// rail_bed_metrics.h — authored rail-bed extents, MEASURED from map.dat.
//
// These are not chosen numbers. The original draws no procedural track ribbon:
// `trRilRendRail` @0x00205de4 (called from `rend_map_0` @0x002094ee and
// `rend_map_1` @0x00209376) coalesces RailTable records by `railType & 0x3ff`,
// picks a distance LOD tier, resolves
// `RailModelTable[lod + ((railType&0x3ff)*4 + bit12)*4]` ->
// `_AssembleRailModelTable[idx]`, and emits ONE authored TDB model per run via
// `DALModelAdd`. Those models are map.dat logical entry [2] (`_ModelWork` ->
// `_RailModelDatTag`, bound by `MappingMap` @0x001edad4); their textures are
// entry [1] (`_TextureWork`, 28-33 TXMs of at most 128x64). The function
// contains ZERO UV arithmetic over its whole 291-line body.
//
// The values below are the AABB extents at TDB_HEAD+0x08 of those authored
// models, measured over every shipped map.dat by `tools/rail_model_probe.cpp`
// and locked against the shipped corpus by `tests/rail_bed_model_test.cpp`.
// The renderer's flat ribbon is an approximation of that authored bed, so it
// must at least carry the authored width — hence this shared header rather
// than a literal duplicated on each side, which would not lock anything.

namespace dgf {

// Maximum AND modal authored rail-bed half-width over all 468 rail-bed models
// shipped across yamanote / osaka / chuo / tokaido: nothing is wider. The bed
// is therefore 5.226 m across, not the 2.87 m that the previous
// `kTrackHalfWidth` (standard gauge / 2) guess produced. Gauge and bed width
// are different quantities; `kTrackHalfWidth` remains correct for the
// emitters that genuinely want the rail gauge.
static constexpr float kRailBedHalfWidth = 2.6130f;

// The paired authored bed thickness; the models span y in [-0.3517, 0], i.e.
// their TOP surface sits at the rail y — which is where the ribbon quad
// already sits, so only the width needed correcting.
static constexpr float kRailBedThickness = 0.3517f;

}  // namespace dgf
