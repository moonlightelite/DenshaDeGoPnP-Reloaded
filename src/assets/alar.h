// alar.h — ALAR archive loader (v1/v2/v3) (clean-room reimplementation).
// Spec: BLOCK_G_PROGRESSION.md G5, spec/structs/dgf_file_format_structs.h.
// ALAR archives contain multiple entries (files) wrapped in an Aqualead container.
// v1: filename-keyed, v2: numeric-ID, v3: numeric-ID + nameHash.
// Entries may be ALLZ-compressed (magic 0x5A4C4C41) or raw.
// This is NEW code written against the spec, not decompiled C.
#pragma once
#include "allz.h"
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <stdexcept>

namespace dgf {

// ── ALAR magic ──
static constexpr uint32_t kAlarMagic = 0x52414C41;  // "ALAR" little-endian (bytes: 41 4C 41 52)

// ── ALAR v1 entry (filename-keyed, 36 bytes) ──
struct Alar1Entry {
    char name[32];       // filename (null-terminated)
    uint32_t offset;     // offset to data within archive
    uint32_t size;       // uncompressed size (or compressed size if ALLZ)
};

// ── ALAR v2 entry (numeric-ID, 16 bytes) ──
struct Alar2Entry {
    uint32_t id;         // numeric ID
    uint32_t offset;     // offset to data within archive
    uint32_t compressedSize; // compressed size
    uint32_t uncompressedSize; // uncompressed size
};

// ── ALAR v3 descriptor prefix (18 bytes, before entries) ──
// DGF_ALAR3_DescriptorPrefix is 18 bytes. The v3 header adds nameHash to v2.

// ── Archive entry (unified) ──
struct ArchiveEntry {
    std::string name;     // filename (v1) or empty (v2/v3)
    uint32_t id;          // numeric ID (v2/v3) or 0 (v1)
    uint32_t offset;      // offset within archive data
    uint32_t compressedSize;   // size in archive (may be ALLZ-compressed)
    uint32_t uncompressedSize; // uncompressed size (from ALLZ header or = compressedSize if raw)
    bool isCompressed;    // true if entry data starts with ALLZ magic
    uint32_t rangeCount = 0; // ALAR v2/v3 descriptor low 24 bits
    uint8_t entryFlags = 0;  // ALAR v2/v3 descriptor high byte
    bool hasNameHash = false;
    uint16_t nameHash = 0;   // inline name hash when descriptor range word is signed
};

inline void fillAlarPayloadMetadata(const uint8_t* data, size_t dataSize,
                                    ArchiveEntry& entry) {
    entry.uncompressedSize = entry.compressedSize;
    if (entry.offset > dataSize || entry.compressedSize > dataSize - entry.offset) {
        throw std::runtime_error("ALAR: entry payload exceeds archive");
    }
    if (entry.compressedSize < 12 ||
        std::memcmp(data + entry.offset, &kAllzMagic, sizeof(kAllzMagic)) != 0) {
        entry.isCompressed = false;
        return;
    }
    entry.isCompressed = true;
    const int32_t uncompressed = allzHeaderCheck(data, dataSize, entry.offset);
    if (uncompressed >= 0) {
        entry.uncompressedSize = static_cast<uint32_t>(uncompressed);
    }
}

inline void parseAlarInlineName(const uint8_t* data, size_t dataSize,
                                size_t nameOffset, ArchiveEntry& entry) {
    if (nameOffset > dataSize || nameOffset < 0x22) return;
    const size_t nameStart = nameOffset - 0x22;
    if (nameStart >= dataSize) return;
    const char* begin = reinterpret_cast<const char*>(data + nameStart);
    const void* end = std::memchr(begin, '\0', dataSize - nameStart);
    if (end != nullptr) {
        entry.name.assign(begin, static_cast<const char*>(end));
    }
    if (nameOffset >= 2) {
        std::memcpy(&entry.nameHash, data + nameOffset - 2, sizeof(entry.nameHash));
        entry.hasNameHash = true;
    }
}

// ── ALAR v1 loader ──
inline std::vector<ArchiveEntry> loadAlarV1(const uint8_t* data, size_t dataSize) {
    if (dataSize < 12) throw std::runtime_error("ALAR v1: too small");
    uint32_t magic;
    std::memcpy(&magic, data, 4);
    if (magic != kAlarMagic) throw std::runtime_error("ALAR v1: bad magic");

    uint8_t version = data[4];
    uint8_t flags = data[5];
    uint16_t entryCount;
    std::memcpy(&entryCount, data + 6, 2);

    std::vector<ArchiveEntry> entries;
    entries.reserve(entryCount);

    // v1 entries start at offset 12 (after the 12-byte header)
    size_t entryOffset = 12;
    for (uint16_t i = 0; i < entryCount; ++i) {
        if (entryOffset + 36 > dataSize) break;
        ArchiveEntry e{};
        e.id = 0;
        // Name: 32 bytes, null-terminated
        const char* namePtr = reinterpret_cast<const char*>(data + entryOffset);
        e.name = std::string(namePtr, strnlen(namePtr, 32));
        // Offset and size
        std::memcpy(&e.offset, data + entryOffset + 32, 4);
        std::memcpy(&e.compressedSize, data + entryOffset + 32 + 4, 4);  // v1 has offset+size, not compressed/uncompressed
        e.uncompressedSize = e.compressedSize;  // v1 doesn't distinguish
        // Check if entry is ALLZ-compressed.
        fillAlarPayloadMetadata(data, dataSize, e);
        entries.push_back(e);
        entryOffset += 36;  // DGF_ALAR1_NameEntry is 36 bytes
    }

    return entries;
}

// ── ALAR v2 loader ──
inline std::vector<ArchiveEntry> loadAlarV2(const uint8_t* data, size_t dataSize) {
    if (dataSize < 16) throw std::runtime_error("ALAR v2: too small");
    uint32_t magic;
    std::memcpy(&magic, data, 4);
    if (magic != kAlarMagic) throw std::runtime_error("ALAR v2: bad magic");

    uint8_t version = data[4];
    uint8_t flags = data[5];
    uint16_t entryCount;
    std::memcpy(&entryCount, data + 6, 2);
    uint32_t lowId, highId;
    std::memcpy(&lowId, data + 8, 4);
    std::memcpy(&highId, data + 12, 4);

    std::vector<ArchiveEntry> entries;
    entries.reserve(entryCount);

    // v2 entries start at offset 16 (after the 16-byte header)
    size_t entryOffset = 16;
    for (uint16_t i = 0; i < entryCount; ++i) {
        if (entryOffset + 16 > dataSize) break;
        ArchiveEntry e{};
        std::memcpy(&e.id, data + entryOffset, 4);
        std::memcpy(&e.offset, data + entryOffset + 4, 4);
        std::memcpy(&e.compressedSize, data + entryOffset + 8, 4);
        uint32_t rangeAndFlags;
        std::memcpy(&rangeAndFlags, data + entryOffset + 12, 4);
        e.rangeCount = rangeAndFlags & 0x00ffffffu;
        e.entryFlags = static_cast<uint8_t>(rangeAndFlags >> 24);
        // Native GetName/GetNameHash use the signed range word as the
        // inline-name gate. The name begins 0x22 bytes before payload_offset;
        // the two bytes immediately before payload_offset are its hash.
        if ((rangeAndFlags & 0x80000000u) != 0) {
            parseAlarInlineName(data, dataSize, e.offset, e);
        }
        fillAlarPayloadMetadata(data, dataSize, e);
        entries.push_back(e);
        entryOffset += 16;  // DGF_ALAR2_Entry is 16 bytes
    }

    return entries;
}

// ── ALAR v3 loader ──
inline std::vector<ArchiveEntry> loadAlarV3(const uint8_t* data, size_t dataSize) {
    if (dataSize < 18) throw std::runtime_error("ALAR v3: too small");
    uint32_t magic;
    std::memcpy(&magic, data, 4);
    if (magic != kAlarMagic) throw std::runtime_error("ALAR v3: bad magic");

    uint8_t version = data[4];
    uint8_t flags = data[5];
    uint16_t entryCount;
    std::memcpy(&entryCount, data + 6, 2);
    // v3 has lowResourceID (4), highResourceID (4), headerSize (2) before entries
    uint32_t lowId, highId;
    std::memcpy(&lowId, data + 8, 4);
    std::memcpy(&highId, data + 12, 4);
    uint16_t headerSize;
    std::memcpy(&headerSize, data + 16, 2);

    std::vector<ArchiveEntry> entries;
    entries.reserve(entryCount);

    // v3 has a 16-bit offset table at +0x12. The native handler resolves each
    // 18-byte descriptor through that table; it is not a contiguous 16-byte
    // v2-style array.
    const size_t offsetTable = 18;
    if (entryCount > (dataSize - offsetTable) / sizeof(uint16_t)) {
        throw std::runtime_error("ALAR v3: descriptor offset table exceeds archive");
    }
    if (headerSize != 0 && headerSize < offsetTable + entryCount * sizeof(uint16_t)) {
        throw std::runtime_error("ALAR v3: header size truncates descriptor offsets");
    }
    for (uint16_t i = 0; i < entryCount; ++i) {
        uint16_t descriptorOffset;
        std::memcpy(&descriptorOffset, data + offsetTable + i * sizeof(uint16_t),
                    sizeof(descriptorOffset));
        const size_t entryOffset = descriptorOffset;
        if (entryOffset > dataSize || 18 > dataSize - entryOffset) {
            throw std::runtime_error("ALAR v3: descriptor exceeds archive");
        }
        ArchiveEntry e{};
        std::memcpy(&e.id, data + entryOffset, 4);
        std::memcpy(&e.offset, data + entryOffset + 4, 4);
        std::memcpy(&e.compressedSize, data + entryOffset + 8, 4);
        uint32_t rangeAndFlags;
        std::memcpy(&rangeAndFlags, data + entryOffset + 12, 4);
        e.rangeCount = rangeAndFlags & 0x00ffffffu;
        e.entryFlags = static_cast<uint8_t>(rangeAndFlags >> 24);
        if ((rangeAndFlags & 0x80000000u) != 0) {
            const size_t nameStart = entryOffset + 18;
            if (nameStart < dataSize) {
                const char* begin = reinterpret_cast<const char*>(data + nameStart);
                const void* end = std::memchr(begin, '\0', dataSize - nameStart);
                if (end != nullptr) {
                    e.name.assign(begin, static_cast<const char*>(end));
                }
            }
            std::memcpy(&e.nameHash, data + entryOffset + 16, sizeof(e.nameHash));
            e.hasNameHash = true;
        }
        fillAlarPayloadMetadata(data, dataSize, e);
        entries.push_back(e);
    }

    return entries;
}

// ── Unified ALAR loader (auto-detect version) ──
inline std::vector<ArchiveEntry> loadAlar(const uint8_t* data, size_t dataSize) {
    if (dataSize < 6) throw std::runtime_error("ALAR: too small");
    uint32_t magic;
    std::memcpy(&magic, data, 4);
    if (magic != kAlarMagic) throw std::runtime_error("ALAR: bad magic");
    uint8_t version = data[4];
    switch (version) {
        case 1: return loadAlarV1(data, dataSize);
        case 2: return loadAlarV2(data, dataSize);
        case 3: return loadAlarV3(data, dataSize);
        default: throw std::runtime_error("ALAR: unsupported version " + std::to_string(version));
    }
}

// ── Extract an entry from an ALAR archive ──
// Returns the entry's data (decompressed if ALLZ, raw otherwise).
inline std::vector<uint8_t> extractAlarEntry(const uint8_t* archiveData, size_t archiveSize,
                                              const ArchiveEntry& entry) {
    if (entry.offset >= archiveSize) {
        throw std::runtime_error("ALAR: entry offset out of bounds");
    }
    if (entry.isCompressed) {
        return allzDecompress(archiveData, archiveSize, entry.offset);
    } else {
        size_t size = entry.compressedSize;
        if (entry.offset + size > archiveSize) {
            size = archiveSize - entry.offset;  // clamp
        }
        return std::vector<uint8_t>(archiveData + entry.offset, archiveData + entry.offset + size);
    }
}

}  // namespace dgf
