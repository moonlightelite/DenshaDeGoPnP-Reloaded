// dat_loader.h — .dat tagged resource container loader (clean-room reimplementation).
// Spec: BLOCK_G_PROGRESSION.md G5, spec/structs/dgf_file_format_structs.h (DGF_DAT_Header/Entry).
// The .dat format is a recursive "dAT\0"-magic tagged directory:
//   header: magic(4)="dAT\0", entry_count(4)
//   entries: entry_count × {offset(4), size(4)}
//   data: at each entry's offset, may be another "dAT\0" container (recursive) or raw data.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "allz.h"
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <stdexcept>

namespace dgf {

// ── DAT magic ("DAT\0" little-endian) ──
// Corrected 2026-08-06: this was defined as lowercase "dAT\0" (0x00544164),
// but real game files (verified against areapac00.dat's nested type-9
// container, and the outer container of the same file) use uppercase
// "DAT\0" (0x00544144). The lowercase constant went undetected because
// parseDat() itself never validates the magic (it only reads entryCount at
// +4) — only the two call sites below, and parseAreaPack()'s manual nested-
// magic check, actually compared against this constant, and both silently
// treated every real nested/compressed entry as "no match" as a result. This
// was the actual root cause of AreaRouteBinding always failing isValid() —
// not a missing feature, a wrong constant. See docs/UNRESOLVED_ITEMS.md §8.
static constexpr uint32_t kDatMagic = 0x00544144;  // "DAT\0" = 0x00544144

// ── DAT header (8 bytes) ──
struct DatHeader {
    uint32_t magic;        // "dAT\0" = 0x00544164
    uint32_t entryCount;   // number of entries
};

// 0x1b1d91 DatGetTag(int*) — returns the (pointer, size) tag pair that
// follows the 8-byte "dAT\0"+count header of a DAT container (entry[0]).
inline const uint32_t* datGetTag(const DatHeader* h) {
    return reinterpret_cast<const uint32_t*>(h) + 2;
}

// 0x20246d PdbGetBoundBoxType(DAT_HEAD*) — PDB bound type = the DAT magic
// word (dispatch types 0/1/2 in PdbCheckBoundBox).
inline uint32_t pdbGetBoundBoxType(const DatHeader* h) {
    return h->magic;
}

// 0x202465 PdbGetBoundBallSize(DAT_HEAD*) — bound-ball size = the DAT entry
// count word (model distance/bound-ball size before frustum checks).
inline uint32_t pdbGetBoundBallSize(const DatHeader* h) {
    return h->entryCount;
}

// 0x202471 PdbGetBoundBoxAddress(DAT_HEAD*) — PDB bound-vector payload start:
// the first word of the tag pair (*DatGetTag(h)) — used by TaikouControl
// bound-box checks.
inline uint32_t pdbGetBoundBoxAddress(const DatHeader* h) {
    return *datGetTag(h);
}

// ── DAT entry (8 bytes) ──
struct DatEntry {
    uint32_t offset;  // offset to data within the container (or runtime pointer after fixup)
    uint32_t size;    // size of the entry's data
};

// ── Parsed DAT container ──
struct DatContainer {
    uint32_t entryCount = 0;
    std::vector<DatEntry> entries;
    const uint8_t* data;      // pointer to the container's data (not owned)
    size_t dataSize;

    // Check if an entry is itself a nested DAT container
    bool isNestedDat(uint32_t entryIndex) const {
        if (entryIndex >= entries.size()) return false;
        const auto& e = entries[entryIndex];
        if (e.offset + 4 > dataSize) return false;
        uint32_t magic;
        std::memcpy(&magic, data + e.offset, 4);
        return magic == kDatMagic;
    }

    // Check if an entry is ALLZ-compressed
    bool isAllzCompressed(uint32_t entryIndex) const {
        if (entryIndex >= entries.size()) return false;
        const auto& e = entries[entryIndex];
        if (e.offset + 4 > dataSize) return false;
        uint32_t magic;
        std::memcpy(&magic, data + e.offset, 4);
        return magic == kAllzMagic;
    }

    // Get raw data for an entry (no decompression)
    std::vector<uint8_t> getRawData(uint32_t entryIndex) const {
        if (entryIndex >= entries.size()) return {};
        const auto& e = entries[entryIndex];
        size_t sz = e.size;
        if (e.offset + sz > dataSize) sz = dataSize - e.offset;
        return std::vector<uint8_t>(data + e.offset, data + e.offset + sz);
    }

    // Get decompressed data for an entry (ALLZ if compressed, raw otherwise)
    std::vector<uint8_t> getEntryData(uint32_t entryIndex) const {
        if (entryIndex >= entries.size()) return {};
        const auto& e = entries[entryIndex];
        if (isAllzCompressed(entryIndex)) {
            return allzDecompress(data, dataSize, e.offset);
        }
        return getRawData(entryIndex);
    }
};

// ── Parse a DAT container from raw data ──
inline DatContainer parseDat(const uint8_t* data, size_t dataSize) {
    DatContainer container;
    container.data = data;
    container.dataSize = dataSize;

    if (dataSize < 8) {
        throw std::runtime_error("DAT: too small for header");
    }

    std::memcpy(&container.entryCount, data + 4, 4);
    if (container.entryCount > 10000) {
        throw std::runtime_error("DAT: entry count too large (likely corrupt)");
    }

    // Parse entries (each 8 bytes: offset + size)
    size_t entryOffset = 8;
    for (uint32_t i = 0; i < container.entryCount; ++i) {
        if (entryOffset + 8 > dataSize) break;
        DatEntry e;
        std::memcpy(&e.offset, data + entryOffset, 4);
        std::memcpy(&e.size, data + entryOffset + 4, 4);
        container.entries.push_back(e);
        entryOffset += 8;
    }

    return container;
}

// ── Parse a DAT container from a vector (convenience overload) ──
inline DatContainer parseDat(const std::vector<uint8_t>& data) {
    return parseDat(data.data(), data.size());
}

// ── Load a .dat file (may be ALLZ-compressed) ──
// Returns the top-level DAT container.
inline DatContainer loadDatFile(const uint8_t* data, size_t dataSize) {
    // Check if ALLZ-compressed
    if (dataSize >= 4) {
        uint32_t magic;
        std::memcpy(&magic, data, 4);
        if (magic == kAllzMagic) {
            auto decompressed = allzDecompress(data, dataSize);
            return parseDat(decompressed.data(), decompressed.size());
        }
    }
    // Otherwise parse directly
    return parseDat(data, dataSize);
}


// ── Get a nested DAT container from an entry ──
inline DatContainer getNestedContainer(const DatContainer& container, uint32_t entryIndex) {
    if (!container.isNestedDat(entryIndex)) {
        throw std::runtime_error("DAT: entry is not a nested container");
    }
    auto entryData = container.getEntryData(entryIndex);
    return parseDat(entryData.data(), entryData.size());
}
}  // namespace dgf
