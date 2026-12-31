// train_model.h — loader boundary for the original trm/trm2 resources.
//
// The original queueTrainModelTime path selects one of the 93 route-named
// files under cddata/trm or cddata/trm2, then maps its recursive DAT branches
// through the PDB loader. These files are not ALMS archives and must not be
// sent through the JoinModel car decoder.
#pragma once

#include "alar.h"
#include "ams_pos_law.h"
#include "allz.h"
#include "dat_loader.h"
#include "texture_mesh.h"
#include "train_tables.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <array>
#include <fstream>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace dgf {

enum class TrainModelVariant {
    Primary,
    Alternate,
};

// The original trainDat_yamanote_A00..A10 records carry formation IDs
// {130,130,120,120,131,97,130,130,120,120,97}.  queueTrainModelTime
// normalizes IDs >= 0x5f by subtracting 0x5e, then follows the selected
// trainform car IDs into trainmdl and its FileNameData archive ID.  The
// resulting primary archive is therefore diagram-specific, not one generic
// Yamanote asset.  These names are the recovered FileNameData results.
inline const char* originalTrainArchiveName(int lineId, int diagramIndex) {
    if (lineId == 0 && diagramIndex >= 0 && diagramIndex < 11) {
        static constexpr const char* kYamanote[11] = {
            "Yam15_1.aar", "Yam15_1.aar", "Yam10_4.aar",
            "Yam10_4.aar", "Yam15_2.aar", "Yam02_1.aar",
            "Yam15_1.aar", "Yam15_1.aar", "Yam10_4.aar",
            "Yam10_4.aar", "Yam02_1.aar",
        };
        return kYamanote[diagramIndex];
    }
    if (lineId == 1) return "Chu02_2.aar";
    if (lineId == 2) return "Osa01_1.aar";
    if (lineId == 3) return "Tok05_1.aar";
    return nullptr;
}

struct OriginalTrainFormation {
    int formationId = 0;
    const int* carModelIds = nullptr;
    size_t carCount = 0;
};

struct OriginalTrainModelReference {
    const char* archiveName = nullptr;
    int auxiliaryIndex = -1;

    bool valid() const {
        return archiveName != nullptr && auxiliaryIndex >= 0;
    }
};

// The original's train tables are the ELF's `trainform` (getTrainFormByID 0x1b5b84), `trainmdl` (getTrainMdlByID 0x1b5bd0)
// and `TRAIN_AAR` arrays, generated verbatim into train_tables.h by tools/extract_train_tables.py (each row carries its VA).
// getTrainMdlByID first maps aliases >= 0x207 back by subtracting 0x206 (and reports flag 1 for them); the record it finds
// has +0x08 = the auxiliary model branch (the car slot of the archive, `<Archive>S%02d_<part>_0.ams`) and +0x0c = the base
// FileNameData id. A single authored formation can use more than one archive (the form-120 tail car 133 is slot 5 of
// Yam10_4.aar, car 135 is slot 1 of Chu10_5.aar).
inline int normalizeOriginalTrainModelId(int rawModelId) {
    return rawModelId >= 0x207 ? rawModelId - 0x206 : rawModelId;
}

// getTrainMdlByID 0x1b5bd0: the trainmdl record whose +0x00 id equals the alias-normalised id (nullptr: the original's
// loop falls off the table).
inline const TrainMdlRow* originalTrainMdlRow(int rawModelId) {
    const int id = normalizeOriginalTrainModelId(rawModelId);
    for (const TrainMdlRow& row : kTrainMdl) {
        if (row.id == id) return &row;
    }
    return nullptr;
}

// getTrainFormByID 0x1b5b84: ids below 0x5f are keys; id >= 0x5f maps to key id - 0x5e and reports sign -1 (the
// train runs the formation in reverse, queueTrainModelTime 0x1b3a64). nullptr: no such row (the original's loop falls
// off the table; id 0 has no record).
inline const TrainFormRow* originalTrainFormRow(int formationId) {
    const int key = formationId < 0x5f ? formationId : formationId - 0x5e;
    for (const TrainFormRow& row : kTrainForm) {
        if (row.key == key) return &row;
    }
    return nullptr;
}
inline int originalTrainFormSign(int formationId) { return formationId < 0x5f ? 1 : -1; }

// ── The destination-sign (`zz`) copy a car draws: the link records of __settrainobjlink 0x1b2478 ──
//
// A car's AMS slot carries the sign meshes as consecutive parts `ZZ00..` (some archives spell them `Z00..` or `ZZa..`; the part is identified
// by its ordinal, not by its name): bank 0 first (trainmdl +0x10 copies), then bank 1 (+0x14), then bank 2 (+0x18). The ELF's link table of the
// car type (trainmdlattr[trainmdl +0x1c], train_tables.h kTrainLink00..25) has ONE record per bank, type tags 14 / 15 / 16 (flags 0x28000 /
// 0x48000 / 0x88000), and initTrainMdlTable 0x1b5a20 sorts the records by tag after stamping each with its authored index (rec[3]).
// __settrainobjlink(ts, car, carIdx) (Ghidra and Binary Ninja pseudo-C agree with the asm 0x1b2478..0x1b2596) links per record:
//   flags & 0x20000 (bank 0):  r7 = rec[3]; if (cTD+0x10 != 0) ordinal = ts+0x14 + r7                    (ts+0x14 = waynoA, setTrainWayno 0x1b49c0)
//   flags & 0x40000 (bank 1):  if (cTD+0x14 != 0) ordinal = cTD+0x10 + r7 + ts+0x18                        (r7 is NOT reloaded: the bank-0 record's rec[3];
//                                                                                                           ts+0x18 = waynoB)
//   flags & 0x80000 (bank 2):  if (cTD+0x18 != 0) ordinal = cTD+0x10 + r7 + cTD+0x14 + ts[0x2d + carIdx]  (the per-car pattern words, trainform row
//                                                                                                           words 0x22.., queueTrainModelTime 0x1b3a64
//                                                                                                           `piVar12[iVar+0x2d] = piVar14[0x1f]`: 0 in every ELF row)
// and objLinkPdb(obj, pdb, ordinal) + MeshID = objectIdBase + (ordinal + carSlot * 0x20) * 2. cTD (the car type, car+0x40) is the car's trainmdl row.
// A bank whose count is 0 links nothing (that record's object stays unlinked, nothing is drawn for it); ordinals beyond the archive's parts
// link nothing that exists. Sign parts are visible on every car (flags 0x28000: no 0x6 / 0x10 / 0x100000 bit, __settrainattr 0x1b259c).
struct TrainSignLink {
    int bank = 0;      // 0, 1, 2
    int ordinal = 0;   // the part's ordinal in its car slot
};

// The links the original makes for a car of trainmdl row `row` in a train whose trainsys holds (waynoA, waynoB); `pattern` = ts[0x2d + carIdx].
// Returns the number of links (0..3) stored in `out` in link-record (tag) order. The records are walked in the sorted order of initTrainMdlTable
// (ascending tag, authored order on ties: the rank loop picks the lowest tag first and `___sort` 0x1b5a10 orders by that rank).
inline int trainSignLinks(const TrainMdlRow& row, int waynoA, int waynoB, int pattern, TrainSignLink out[3]) {
    if (row.attr < 0 || row.attr >= 26) return 0;
    const TrainLinkRec* recs = kTrainLinkTables[row.attr];
    const int n = kTrainLinkCounts[row.attr];
    int order[32];
    if (n > 32) return 0;
    for (int i = 0; i < n; ++i) {
        int j = i;
        while (j > 0 && recs[order[j - 1]].tag > recs[i].tag) { order[j] = order[j - 1]; --j; }
        order[j] = i;
    }
    int count = 0;
    int r7 = 0;
    bool r7Known = false;   // r7 is the caller's stale register until a bank-0 record has been walked (no table walks bank 1 / 2 first: tested)
    for (int k = 0; k < n; ++k) {
        const int authored = order[k];
        const uint32_t flags = recs[authored].flags;
        if ((flags & 0xe0000u) == 0) continue;                                            // 0x1b24f2: a plain link (path C)
        if ((flags & 0x20000u) != 0) {                                                    // 0x1b24f8: bank 0
            r7 = authored;                                                                // 0x1b24a0 `ldr r7,[r1,#0xc]`
            r7Known = true;
            if (row.bank0 != 0) out[count++] = {0, waynoA + r7};                          // 0x1b24ac cbz; 0x1b24ae..0x1b24b2 ts+0x14 + r7
        } else if (static_cast<int32_t>(flags << 13) >= 0) {                              // 0x1b250c `lsls r2,r6,#13; bpl` : bank 2
            if (row.bank2 != 0 && r7Known) out[count++] = {2, row.bank0 + r7 + row.bank1 + pattern};   // 0x1b2580..0x1b258e
        } else {                                                                          // bank 1
            if (row.bank1 != 0 && r7Known) out[count++] = {1, row.bank0 + r7 + waynoB};   // 0x1b2510..0x1b251e
        }
    }
    return count;
}

// A train's sign selector pair: trainsys +0x14 (waynoA, bank 0) and +0x18 (waynoB, bank 1), set by setTrainWayno 0x1b49c0.
struct TrainSignWayno {
    int a = 0;
    int b = 0;
};

// The sign parts one car draws, as ordinals (what the AMS decode of the car slot selects by).
struct TrainSignSelect {
    int count = 0;
    int ordinal[3] = {0, 0, 0};
};
inline TrainSignSelect trainSignSelectFor(const TrainMdlRow& row, int waynoA, int waynoB, int pattern = 0) {
    TrainSignLink l[3];
    const int n = trainSignLinks(row, waynoA, waynoB, pattern, l);
    TrainSignSelect s;
    for (int i = 0; i < n; ++i) s.ordinal[s.count++] = l[i].ordinal;
    return s;
}

// queueTrainModelTime indexes the original TRAIN_AAR table (0x5681b0, 93 entries "../Data/<name>.aar") with
// FileNameData - 270. The names come from the ELF, not from line/diagram labels: trainmdl rows deliberately share
// model archives across line families.
inline const char* originalTrainArchiveForFileId(int fileNameDataId) {
    const int index = fileNameDataId - 270;
    if (index < 0 || index >= static_cast<int>(std::size(kTrainAarNames))) return nullptr;
    const char* name = kTrainAarNames[index];
    static constexpr char kPrefix[] = "../Data/";
    return std::strncmp(name, kPrefix, sizeof(kPrefix) - 1) == 0 ? name + (sizeof(kPrefix) - 1) : name;
}

inline OriginalTrainModelReference originalTrainModel(int rawModelId) {
    const TrainMdlRow* row = originalTrainMdlRow(rawModelId);
    if (row == nullptr) return {};
    return {originalTrainArchiveForFileId(row->file), row->aux};
}
inline OriginalTrainModelReference originalYamanoteTrainModel(int rawModelId) {
    return originalTrainModel(rawModelId);
}

// getTrainLen_direct 0x1c06b8 adds the trainmdl record's +0x20 length twice per car (the doubled centre-to-centre
// pitch; 10.0 m, so 20.0 m, for every Yamanote record). 0 for an id outside the table.
inline float originalTrainCarPitchMeters(int rawModelId) {
    const TrainMdlRow* row = originalTrainMdlRow(rawModelId);
    return row != nullptr ? row->length + row->length : 0.0f;
}
inline float originalYamanoteTrainCarPitchMeters(int rawModelId) {
    return originalTrainCarPitchMeters(rawModelId);
}

// The Yamanote diagram records (trainDat_yamanote_A00..A10) carry the public formation ids {130,130,120,120,131,97,
// 130,130,120,120,97}; the car ids are the raw trainform row (aliases >= 0x207 kept: queueTrainModelTime normalizes
// them only after copying the formation into the train system).
inline OriginalTrainFormation originalYamanoteFormation(int diagramIndex) {
    static constexpr int kForms[11] = {130, 130, 120, 120, 131, 97,
                                       130, 130, 120, 120, 97};
    const int publicId = kForms[std::clamp(diagramIndex, 0, 10)];
    const TrainFormRow* row = originalTrainFormRow(publicId);
    if (row == nullptr) return {};
    return {publicId, row->cars, static_cast<size_t>(row->carCount)};
}

// Raw trainform rows selected by the line trainDat records, by public id (ids >= 0x5f normalised by 0x5e, as
// getTrainFormByID does); `formationId` of the result is the row key. A zero-form diagram intentionally has no
// trainmdl car list and must retain the caller's fallback.
inline OriginalTrainFormation originalTrainFormationById(int formationId) {
    const TrainFormRow* row = formationId > 0 ? originalTrainFormRow(formationId) : nullptr;
    if (row == nullptr) return {};
    return {row->key, row->cars, static_cast<size_t>(row->carCount)};
}

// Car IDs of ONE trainform row (getTrainFormByID 0x1b5b84), for the DGF_FORMATION_TABLE gate. Returns the car count
// (queueTrainModelTime 0x1b3a64 counts the nonzero words from row +0x08), 0 = not in the table.
inline int originalTrainFormRowCarIds(int formationId, int* out, int cap) {
    const TrainFormRow* row = formationId > 0 ? originalTrainFormRow(formationId) : nullptr;
    if (row == nullptr) return 0;
    if (out != nullptr) {
        for (int i = 0; i < row->carCount && i < cap; ++i) out[i] = row->cars[i];
    }
    return row->carCount;
}

// `diagramIndex` is the AUTHORED PER-LINE ORDINAL (the ## of A##/B##/C##/
// D##), i.e. dgf::diagramLineOrdinal(globalId) — NOT the menu row.  The
// three tables below are 19/13/18 entries long: they cover B00..B18
// including the four unshipped Chuo slots, C00..C12 and D00..D17.  The
// menu row skips the unshipped Chuo slots, so feeding it here read the
// wrong formation for every Chuo diagram from B01 onward.
inline OriginalTrainFormation originalTrainFormation(int lineId,
                                                     int diagramIndex) {
    if (lineId == 0) return originalYamanoteFormation(diagramIndex);
    static constexpr int kChuoForms[19] = {
        18, 0, 18, 0, 18, 0, 18, 0, 18, 67,
        152, 62, 14, 12, 67, 152, 164, 15, 12};
    static constexpr int kOsakaForms[13] = {
        104, 96, 100, 96, 100, 104, 100, 96, 100, 47, 146, 47, 146};
    static constexpr int kTokaidoForms[18] = {
        21, 21, 49, 28, 45, 23, 49, 28, 45,
        66, 72, 60, 111, 75, 63, 61, 64, 176};
    const int index = std::max(0, diagramIndex);
    if (lineId == 1 && index < 19)
        return originalTrainFormationById(kChuoForms[index]);
    if (lineId == 2 && index < 13)
        return originalTrainFormationById(kOsakaForms[index]);
    if (lineId == 3 && index < 18)
        return originalTrainFormationById(kTokaidoForms[index]);
    return {};
}

struct TrainModelArchive {
    std::vector<uint8_t> decoded;
    std::vector<uint8_t> modelDirectory;
    std::vector<uint8_t> modelStream;
    std::vector<std::vector<uint8_t>> auxiliaryDirectories;

    bool valid() const {
        // Most route files have four auxiliary branches, but a few authored
        // archives contain only three. The game walks the available root
        // branches after the packed model directory; model-type selection is
        // validated separately against the selected PDB directory.
        return !modelStream.empty() && !auxiliaryDirectories.empty();
    }
};

// The bytes after the bound vectors contain a DB2-shaped PS2 packet in the
// shipped train records. This decoder records the serialized packet
// boundaries and the byte-exact GIFtag control/register-list fields. It does
// not interpret the following GS/VU register payload or claim that the
// clean-room renderer has reproduced WinAddDB2 submission. The binary's DB2
// accessor helpers are dead/legacy in the current ELF (and read host-order
// fields), so this remains a validated raw-packet seam, not material proof.
struct TrainModelDb2Element {
    size_t headerOffset = 0;
    size_t nextOffset = 0;
    size_t packetHeaderOffset = 0;
    size_t gifTagOffset = 0;
    size_t vertexDataOffset = 0;
    size_t registerDataOffset = 0;
    size_t registerDataSize = 0;
    uint32_t qwordCount = 0;
    uint32_t loopCount = 0;
    uint16_t primitive = 0;
    uint8_t registerCount = 0;
    uint8_t gifFlag = 0;
    bool endOfPacket = false;
    bool preEnabled = false;
    std::array<uint8_t, 16> registers{};
    std::array<uint64_t, 16> registerValues{};
    size_t registerValueCount = 0;
    uint8_t primitiveClass = 0;
    uint32_t vertexCount = 0;
    uint32_t primitiveCount = 0;
    size_t vertexTableOffset = 0;
    size_t normalTableOffset = 0;
    size_t stuvTableOffset = 0;
    size_t vertexColorTableOffset = 0;
    bool hasStuvTable = false;
    bool hasVertexColorTable = false;
};

// TdbTransTexAll consumes the texture table at the original pass pointer,
// before TdbRendModel skips the variable PDB envelope. Its table is a
// byte-sized count followed by six-byte records:
// {TXM DAT index, image/texture id 0, image/texture id 1}.
// These IDs are passed unchanged to TxmAddTransPacket; they are not GS
// register values and must not be conflated with the later GIF register list.
struct TrainModelTextureBinding {
    uint16_t textureIndex = 0;
    uint16_t textureId0 = 0;
    uint16_t textureId1 = 0;
};

// The train PDB pass payload is the original fixed-width float quad stream.
// Each row is {x,y,z, quadFlag}; a row whose final word is 0x8000 starts a
// four-row quad.  This is deliberately separate from the AMS car decoder and
// from the area-PDB converter: train records begin their quad stream at the
// envelope boundary, while area records have an additional 0x40-byte control
// prefix.
struct TrainModelPassGeometry {
    std::vector<float> xyz;       // 3 floats per vertex, source coordinates
    std::vector<uint32_t> quads;  // four vertex indices per quad
    uint8_t textureFlags = 0;     // TDB_HEAD byte 0
    uint8_t textureBindingCount = 0;  // TDB_HEAD byte 1
    std::vector<TrainModelTextureBinding> textureBindings;
    // Exact bytes after the PDB/TDB envelope.  The clean-room geometry decode
    // is intentionally derived from these bytes, but the original submits
    // this packet to its DB2/VU path, so retain it for a later packet-faithful
    // renderer instead of discarding the source representation.
    std::vector<uint8_t> rawPacket;
    std::vector<TrainModelDb2Element> db2Elements;

    bool empty() const { return quads.empty(); }
    int quadCount() const { return static_cast<int>(quads.size() / 4); }
};

// PdbMapping's bound scan consumes eleven ALVector records before the
// renderable part of each train pass.  The records are visible in the shipped
// payload as the 8-corner AABB plus three additional bound vectors; they are
// culling metadata, not car faces.  Keep this boundary explicit so the
// clean-room fallback does not turn the AABB into visible quads.
inline constexpr size_t kTrainModelBoundVectorBytes = 11u * 16u;

inline uint32_t readTrainModelU32(const uint8_t* data, size_t size,
                                  size_t offset) {
    if (!data || offset > size || size - offset < sizeof(uint32_t)) return 0;
    uint32_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

inline uint32_t readTrainModelBe32(const uint8_t* data, size_t size,
                                   size_t offset) {
    if (!data || offset > size || size - offset < sizeof(uint32_t)) return 0;
    return (static_cast<uint32_t>(data[offset]) << 24) |
           (static_cast<uint32_t>(data[offset + 1]) << 16) |
           (static_cast<uint32_t>(data[offset + 2]) << 8) |
           static_cast<uint32_t>(data[offset + 3]);
}

inline uint64_t readTrainModelU64(const uint8_t* data, size_t size,
                                  size_t offset) {
    if (!data || offset > size || size - offset < sizeof(uint64_t)) return 0;
    uint64_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

inline bool trainModelOffsetInElement(size_t offset, size_t bytes,
                                      size_t elementEnd) {
    return offset <= elementEnd && bytes <= elementEnd - offset;
}

// DB2GetElementHeader(base) returns base + 0x20. Each serialized element then
// supplies a big-endian qword-count at header+0, and DB2GetNextElement's
// boundary formula is 0x10 + count*0x10 bytes. In the original accessor
// family the low nibble is read from header+4; use that same field here while
// retaining the resource's serialized byte order. The GIFtag control word and
// register IDs are decoded; the register payload following the tag remains
// raw because its GS/VU semantics are not yet verified.
inline bool decodeTrainModelDb2Elements(
    const uint8_t* data, size_t dataSize,
    std::vector<TrainModelDb2Element>& elements, size_t maxElements = 256) {
    elements.clear();
    if (!data || dataSize < kTrainModelBoundVectorBytes + 0x40) return false;
    size_t header = kTrainModelBoundVectorBytes + 0x20;
    for (size_t index = 0; index < maxElements; ++index) {
        if (header > dataSize || dataSize - header < 0x20) break;
        // The element-list count is serialized as the PS2/DMA big-endian
        // word. This differs from the unused ARM accessor's host-order read.
        const uint32_t qwordCount = readTrainModelBe32(data, dataSize, header);
        if (qwordCount == 0 || qwordCount > (dataSize - header) / 0x10) break;
        const size_t next = header + 0x10u +
                            static_cast<size_t>(qwordCount) * 0x10u;
        if (next > dataSize || next < header + 0x20) break;

        const uint32_t innerHeaderWord =
            readTrainModelU32(data, dataSize, header + 0x4);
        const uint32_t nibble = innerHeaderWord & 0xfu;
        const size_t packetHeader =
            nibble == 0 ? header + 0x10
                        : header + static_cast<size_t>(nibble) * 0x10u + 0x20;
        const size_t gifTag = packetHeader + 0x10;
        const size_t vertexData = packetHeader + 0x20;
        if (packetHeader > next || gifTag > next || vertexData > next ||
            next - gifTag < 0x10) {
            break;
        }

        const uint32_t gifWord1 = readTrainModelU32(data, dataSize, gifTag);
        const uint32_t gifWord2 = readTrainModelU32(data, dataSize, gifTag + 4);
        const uint32_t gifWord3 = readTrainModelU32(data, dataSize, gifTag + 8);
        const uint32_t gifWord4 = readTrainModelU32(data, dataSize, gifTag + 12);
        // A PS2 GIFtag is one little-endian 64-bit control word followed by
        // one 64-bit register-list word. The original WinAddDB2 path passes
        // this packet straight to the VU/GS queue; retain the exact GIF
        // fields instead of treating the high 32 bits as a second header.
        const uint64_t gifControl = static_cast<uint64_t>(gifWord1) |
                                    (static_cast<uint64_t>(gifWord2) << 32);
        const uint64_t gifRegs = static_cast<uint64_t>(gifWord3) |
                                 (static_cast<uint64_t>(gifWord4) << 32);
        TrainModelDb2Element element;
        element.headerOffset = header;
        element.nextOffset = next;
        element.packetHeaderOffset = packetHeader;
        element.gifTagOffset = gifTag;
        element.vertexDataOffset = vertexData;
        element.registerDataOffset = vertexData;
        element.qwordCount = qwordCount;
        element.loopCount = static_cast<uint32_t>(gifControl & 0x7fffu);
        element.endOfPacket = ((gifControl >> 15) & 1u) != 0;
        element.preEnabled = ((gifControl >> 46) & 1u) != 0;
        element.primitive = static_cast<uint16_t>((gifControl >> 47) & 0x7ffu);
        element.gifFlag = static_cast<uint8_t>((gifControl >> 58) & 0x3u);
        element.registerCount = static_cast<uint8_t>((gifControl >> 60) & 0xfu);
        if (element.registerCount == 0) element.registerCount = 16;
        for (size_t reg = 0; reg < element.registers.size(); ++reg) {
            element.registers[reg] = static_cast<uint8_t>(
                (gifRegs >> (reg * 4)) & 0xfu);
        }
        // REGLIST mode emits one 64-bit value per register per loop. Decode
        // only the bounded register setup itself; PACKED/IMAGE payloads are
        // not assumed to be ordinary vertex records. A duplicate register
        // keeps the last value in the small diagnostic array, matching the
        // way a later GS write supersedes an earlier one.
        if (element.gifFlag == 1 && element.registerCount > 0) {
            const size_t valueCount =
                static_cast<size_t>(element.loopCount) * element.registerCount;
            if (valueCount <= (next - vertexData) / sizeof(uint64_t)) {
                element.registerDataSize = valueCount * sizeof(uint64_t);
                for (size_t value = 0; value < valueCount; ++value) {
                    const size_t reg = value % element.registerCount;
                    const uint8_t regId = element.registers[reg];
                    if (regId < element.registerValues.size()) {
                        element.registerValues[regId] = readTrainModelU64(
                            data, dataSize,
                            vertexData + value * sizeof(uint64_t));
                    }
                }
                element.registerValueCount = valueCount;
            }
        }

        // The legacy ttDB* accessors are still a useful exact description of
        // the packet's attribute-table addresses even though their callers
        // are not on the current ELF hot path.  Port only their bounded
        // address arithmetic here; do not interpret the table element bytes
        // until their packed formats are independently verified.
        const size_t rawTable = packetHeader;
        const bool wideVertexRecords = (innerHeaderWord & 0x100u) != 0;
        const size_t tableBase =
            wideVertexRecords ? rawTable : rawTable + 0x10u;
        const uint32_t tableWord =
            readTrainModelU32(data, dataSize, tableBase);
        element.vertexCount = tableWord & 0x7fffu;
        element.primitiveClass = static_cast<uint8_t>(
            (innerHeaderWord & 0xfffu) >> 9);
        const uint32_t primitiveWord = tableWord & 0x7fffu;
        if (element.primitiveClass == 3) {
            element.primitiveCount = primitiveWord / 3;
        } else if (element.primitiveClass > 3 &&
                   element.primitiveClass < 6 && primitiveWord >= 2) {
            element.primitiveCount = primitiveWord - 2;
        }
        element.vertexTableOffset = tableBase + 0x10u;
        element.normalTableOffset =
            tableBase + static_cast<size_t>(element.vertexCount) * 0x10u +
            0x10u;
        element.stuvTableOffset =
            rawTable + static_cast<size_t>(element.vertexCount) *
                           (wideVertexRecords ? 0x20u : 0x10u) +
            static_cast<size_t>(primitiveWord) * 0x10u +
            (wideVertexRecords ? 0x10u : 0x20u);
        element.hasStuvTable = trainModelOffsetInElement(
            element.stuvTableOffset, 1, next);
        if (wideVertexRecords) {
            element.vertexColorTableOffset =
                rawTable + static_cast<size_t>(element.vertexCount) * 0x20u +
                0x20u;
            element.hasVertexColorTable = trainModelOffsetInElement(
                element.vertexColorTableOffset, 1, next);
        }
        elements.push_back(element);

        if (next < 8 || readTrainModelU32(data, dataSize, next - 8) == 0)
            break;
        header = next;
    }
    return !elements.empty();
}

// Decode the original TDB texture table without assigning clean-room texture
// objects to it.  The DAT/TXM directory that supplies the actual texture
// bytes is selected by PdbRendETex, outside this pass record, so this helper
// records only the exact binding tokens and leaves resolution to a later
// asset-aware renderer.
inline bool decodeTrainModelTextureBindings(
    const uint8_t* data, size_t dataSize,
    uint8_t& textureFlags, uint8_t& textureBindingCount,
    std::vector<TrainModelTextureBinding>& bindings) {
    textureFlags = 0;
    textureBindingCount = 0;
    bindings.clear();
    if (!data || dataSize < 2) return false;
    const uint8_t count = data[1];
    constexpr size_t kMaxBindings = 64;
    if (count > kMaxBindings ||
        static_cast<size_t>(count) > (dataSize - 2) / 6) {
        return false;
    }
    textureFlags = data[0];
    textureBindingCount = count;
    bindings.reserve(count);
    for (size_t index = 0; index < count; ++index) {
        const size_t offset = 2 + index * 6;
        TrainModelTextureBinding binding;
        std::memcpy(&binding.textureIndex, data + offset, sizeof(uint16_t));
        std::memcpy(&binding.textureId0, data + offset + 2,
                    sizeof(uint16_t));
        std::memcpy(&binding.textureId1, data + offset + 4,
                    sizeof(uint16_t));
        bindings.push_back(binding);
    }
    return true;
}

inline TrainModelPassGeometry decodeTrainModelPass(const uint8_t* data,
                                                   size_t dataSize,
                                                   int maxQuads = 0) {
    TrainModelPassGeometry result;
    if (!data || dataSize < 64) return result;
    constexpr uint32_t kQuadFlag = 0x00008000u;
    constexpr float kCoordinateLimit = 500.0f;
    for (size_t row = 0; row + 64 <= dataSize; row += 16) {
        uint32_t flag = 0;
        std::memcpy(&flag, data + row + 12, sizeof(flag));
        if (flag != kQuadFlag) continue;
        bool valid = true;
        float values[4][3]{};
        for (int corner = 0; corner < 4; ++corner) {
            const size_t at = row + static_cast<size_t>(corner) * 16;
            for (int axis = 0; axis < 3; ++axis) {
                std::memcpy(&values[corner][axis], data + at + axis * 4, 4);
                const float v = values[corner][axis];
                if (!std::isfinite(v) || std::fabs(v) > kCoordinateLimit) {
                    valid = false;
                }
            }
        }
        if (!valid) continue;
        if (maxQuads > 0 && result.quadCount() >= maxQuads) break;
        const uint32_t base = static_cast<uint32_t>(result.xyz.size() / 3);
        for (const auto& corner : values) {
            result.xyz.insert(result.xyz.end(), corner, corner + 3);
            result.quads.push_back(base +
                                   static_cast<uint32_t>(&corner - values));
        }
        row += 48;  // the loop increment advances to the row after the quad
    }
    return result;
}

struct TrainModelCarGeometry {
    TrainModelPassGeometry passes[4];

    // The original render path submits passes 1..3. Pass 1 is the exterior
    // body in the shipped route files and is the best clean-room fallback when
    // the texture/VU state is not yet reproduced.
    const TrainModelPassGeometry* exteriorPass() const {
        for (int pass : {1, 2, 3}) {
            if (!passes[pass].empty()) return &passes[pass];
        }
        return nullptr;
    }
};

struct TrainModelPassSlot {
    uint32_t offset = 0;
    uint32_t size = 0;
};

inline bool readTrainModelPassSlots(const std::vector<uint8_t>& record,
                                    TrainModelPassSlot slots[4]);
inline bool decodeTrainModelEnvelope(const uint8_t* data, size_t dataSize,
                                     const uint8_t*& payload,
                                     size_t& payloadSize);

inline bool decodeTrainModelRecord(const std::vector<uint8_t>& record,
                                   TrainModelCarGeometry& car,
                                   int maxQuadsPerPass) {
    try {
        TrainModelPassSlot slots[4]{};
        if (!readTrainModelPassSlots(record, slots)) return false;
        for (int pass = 1; pass <= 3; ++pass) {
            const auto& slot = slots[pass];
            if (slot.size == 0) continue;
            const uint8_t* payload = nullptr;
            size_t payloadSize = 0;
            if (!decodeTrainModelEnvelope(record.data() + slot.offset,
                                          slot.size, payload, payloadSize)) {
                continue;
            }
            const size_t geometryOffset =
                payloadSize >= kTrainModelBoundVectorBytes
                    ? kTrainModelBoundVectorBytes
                    : 0;
            car.passes[pass] = decodeTrainModelPass(
                payload + geometryOffset, payloadSize - geometryOffset,
                maxQuadsPerPass);
            // TdbTransTexAll receives the original pass pointer, before the
            // envelope skip performed by TdbRendModel.  Decode this table from
            // the authored slot bytes, not from the post-envelope DB2/VU
            // payload (whose first words are bound vectors).
            decodeTrainModelTextureBindings(
                record.data() + slot.offset, slot.size,
                car.passes[pass].textureFlags,
                car.passes[pass].textureBindingCount,
                car.passes[pass].textureBindings);
            decodeTrainModelDb2Elements(payload, payloadSize,
                                         car.passes[pass].db2Elements);
            // decodeTrainModelPass returns cooked coordinates; restore the
            // preserved packet because the assignment above intentionally
            // keeps that decoder a pure value-returning helper.
            car.passes[pass].rawPacket.assign(payload, payload + payloadSize);
        }
    } catch (...) {
        return false;
    }
    return car.exteriorPass() != nullptr;
}

// Auxiliary root branches are the authored model-type directories.  The
// trainmdl +0x08 model index selects one of them; child zero is the PDB car
// record used by the render mapper.  Keep this exact seam separate from the
// all-record census below, which remains useful for asset tests.
inline bool decodeTrainModelCar(const TrainModelArchive& archive,
                                size_t modelIndex, TrainModelCarGeometry& car,
                                int maxQuadsPerPass = 0) {
    if (archive.auxiliaryDirectories.empty()) return false;

    // __maptrain resolves the trainmdl +0x08 model type through the selected
    // PDB DAT tag as puVar4[(modelIndex + 1) * 2].  The root archive entries
    // are not themselves model-type slots: the first auxiliary directory is
    // the selected PDB directory and its even records carry the authored
    // train model variants.  This matters for types 4/5, which are valid
    // model indices even when the root has only four auxiliary directories.
    const auto decodeEntry = [&](const std::vector<uint8_t>& branch,
                                 size_t entryIndex) {
        if (branch.empty()) return false;
        const DatContainer directory = parseDat(branch.data(), branch.size());
        if (entryIndex >= directory.entryCount) return false;
        return decodeTrainModelRecord(directory.getRawData(
                                          static_cast<uint32_t>(entryIndex)),
                                      car, maxQuadsPerPass);
    };
    const auto& selectedDirectory = archive.auxiliaryDirectories.front();
    const size_t authoredEntry = (modelIndex + 1) * 2;
    if (decodeEntry(selectedDirectory, authoredEntry)) return true;

    // Keep a bounded compatibility path for diagnostic archives whose DAT
    // wrapper predates the train PDB layout recovered above.
    if (modelIndex < archive.auxiliaryDirectories.size() &&
        decodeEntry(archive.auxiliaryDirectories[modelIndex], 0)) {
        return true;
    }
    return false;
}

inline bool readTrainModelPassSlots(const std::vector<uint8_t>& record,
                                    TrainModelPassSlot slots[4]) {
    if (record.size() < 0x28) return false;
    for (int pass = 0; pass < 4; ++pass) {
        const size_t at = 0x08 + static_cast<size_t>(pass) * 8;
        std::memcpy(&slots[pass].offset, record.data() + at, 4);
        std::memcpy(&slots[pass].size, record.data() + at + 4, 4);
        if (slots[pass].offset > record.size() ||
            slots[pass].size > record.size() - slots[pass].offset) {
            return false;
        }
    }
    return true;
}

inline bool decodeTrainModelEnvelope(const uint8_t* data, size_t dataSize,
                                     const uint8_t*& payload,
                                     size_t& payloadSize) {
    if (!data || dataSize < 2) return false;
    size_t headerSize =
        (static_cast<size_t>(data[1]) * 6u + 0x11u) & 0xff0u;
    if ((data[0] & 1u) != 0) headerSize += 0x80u;
    if (headerSize > dataSize) return false;
    payload = data + headerSize;
    payloadSize = dataSize - headerSize;
    return true;
}

inline std::vector<TrainModelCarGeometry> decodeTrainModelCars(
    const TrainModelArchive& archive, size_t maxCars = 0,
    int maxQuadsPerPass = 0) {
    std::vector<TrainModelCarGeometry> result;
    for (const auto& branch : archive.auxiliaryDirectories) {
        if (branch.empty()) continue;
        const DatContainer directory = parseDat(branch.data(), branch.size());
        for (uint32_t index = 0; index < directory.entryCount; ++index) {
            if (maxCars > 0 && result.size() >= maxCars) return result;
            const std::vector<uint8_t> record = directory.getRawData(index);
            TrainModelCarGeometry car;
            if (decodeTrainModelRecord(record, car, maxQuadsPerPass))
                result.push_back(std::move(car));
        }
    }
    return result;
}

// Convert one decoded original PDB pass into the renderer's native axis order
// and append it to a triangle soup.  The authored PDB quads carry four
// independent vertices, so preserving that topology also preserves the
// original face boundaries when several passes and car branches are combined.
inline bool appendOriginalTrainPass(
    const TrainModelPassGeometry& source, float alongOffset,
    std::vector<float>& xyz, std::vector<uint16_t>& triangles) {
    if (source.xyz.empty() || source.quads.empty()) {
        return false;
    }
    const size_t base = xyz.size() / 3;
    if (base > 0xffffu || source.xyz.size() / 3 > 0xffffu - base) {
        return false;
    }
    xyz.reserve(xyz.size() + source.xyz.size());
    for (size_t i = 0; i + 2 < source.xyz.size(); i += 3) {
        // Source axes are X=lateral, Y=up, Z=along-track.  GL scene mesh
        // axes are X=along, Y=lateral, Z=up.
        xyz.push_back(source.xyz[i + 2] + alongOffset);
        xyz.push_back(source.xyz[i + 0]);
        xyz.push_back(source.xyz[i + 1]);
    }
    for (size_t q = 0; q + 3 < source.quads.size(); q += 4) {
        const uint32_t a = static_cast<uint32_t>(base) + source.quads[q + 0];
        const uint32_t b = static_cast<uint32_t>(base) + source.quads[q + 1];
        const uint32_t c = static_cast<uint32_t>(base) + source.quads[q + 2];
        const uint32_t d = static_cast<uint32_t>(base) + source.quads[q + 3];
        if (a > 0xffffu || b > 0xffffu || c > 0xffffu || d > 0xffffu) {
            return false;
        }
        triangles.push_back(static_cast<uint16_t>(a));
        triangles.push_back(static_cast<uint16_t>(b));
        triangles.push_back(static_cast<uint16_t>(c));
        triangles.push_back(static_cast<uint16_t>(a));
        triangles.push_back(static_cast<uint16_t>(c));
        triangles.push_back(static_cast<uint16_t>(d));
    }
    return true;
}

// The original PDB render path submits its exterior pass range 1..3.  Pass 1
// is normally the body, while later passes carry additional authored shells
// (windows/ends/lights in the supplied records).  Keep every nonempty pass;
// selecting only the first one loses shipped geometry even when the model
// branch and formation are otherwise exact.
inline bool appendOriginalTrainExterior(
    const TrainModelCarGeometry& car, float alongOffset,
    std::vector<float>& xyz, std::vector<uint16_t>& triangles) {
    bool appended = false;
    for (int pass = 1; pass <= 3; ++pass) {
        if (appendOriginalTrainPass(car.passes[pass], alongOffset, xyz,
                                    triangles)) {
            appended = true;
        }
    }
    return appended;
}

inline std::string trainModelDatPath(const std::string& dataPath,
                                     const std::string& archiveName,
                                     TrainModelVariant variant) {
    std::string name = archiveName;
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name.erase(0, slash + 1);
    const size_t dot = name.rfind('.');
    if (dot != std::string::npos) name.erase(dot);
    for (char& c : name) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const char* branch = variant == TrainModelVariant::Alternate ? "trm2" : "trm";
    return dataPath + "/cddata/" + branch + "/" + name + ".dat";
}

inline bool loadTrainModelArchive(const std::string& path,
                                  TrainModelArchive& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    if (raw.empty()) return false;
    try {
        out.decoded = allzHeaderCheck(raw.data(), raw.size()) >= 0
                          ? allzDecompress(raw.data(), raw.size())
                          : raw;
        const DatContainer root = parseDat(out.decoded.data(), out.decoded.size());
        if (root.entryCount < 2 || root.entries.size() != root.entryCount)
            return false;

        out.modelDirectory = root.getEntryData(0);
        const DatContainer models = parseDat(out.modelDirectory.data(),
                                             out.modelDirectory.size());
        if (models.entryCount != 1 || models.entries.size() != 1) return false;
        out.modelStream = models.getEntryData(0);
        out.auxiliaryDirectories.clear();
        for (uint32_t i = 1; i < root.entryCount; ++i) {
            auto branch = root.getEntryData(i);
            const DatContainer aux = parseDat(branch.data(), branch.size());
            // A few shipped archives terminate with an explicit empty DAT
            // tag. It is an authored root branch, not corruption; retain it
            // so the root index remains faithful and let the model selector
            // reject it only when a model actually points there.
            if (aux.entries.size() != aux.entryCount) return false;
            out.auxiliaryDirectories.push_back(std::move(branch));
        }
        return out.valid();
    } catch (...) {
        out = TrainModelArchive{};
        return false;
    }
}

// ── Train car geometry from the shipped ALAR train archives (AMS path) ──
//
// This is the path the ARM/GLES build actually renders trains through, and it
// is NOT the PS2 PDB/TDB path modelled above.  Evidence (Ghidra, /dgf,
// ARM:LE:32:v8):
//   * `PdbRendModelWin` (0x00202f4c) has exactly one caller,
//     `MapAnim_AfaeModel` (0x001ef160, call at 0x001ef260), and it passes
//     `_OkiModelDatHead` — the PDB/TDB family renders placed SCENERY objects.
//   * Every PdbRend*/TdbRendModel leaf ends in `WinAddDB2` (0x00195e20),
//     which writes one 0x60-byte ModelInfoBuffer slot containing only
//     `presetDBInfo` (0x00198380: base colour + `_VU_Code_Entry[tag]`) and a
//     `sceVu0CopyMatrix` matrix copy.  The geometry pointer argument is
//     dropped (statically and, per the in-file 2026-08-06 live-gdb note,
//     dynamically).  No GS/GIF packet is submitted in this ELF.
//   * Train cars reach the screen via `procTrainModel` (0x001b4a8c) →
//     `__settrainobjlink` (0x001b2478) → `objLinkPdb` (0x00200fc4) →
//     `__procobjectall` → `__rendobj` (0x00201478) → `DALObjectAdd`
//     (0x0019b0b8) → `DALObjectExecCommand` (0x0019a454), which calls
//     `ALAssemble::AssembleTry` and then walks `ALModelImp::GetMeshMaterial`
//     / `ALMaterial::GetTexture` / `ALMaterialImp::SetUVOffset`.  That is the
//     Aqualead ALModel/AMS pipeline, i.e. the same resource family the
//     JoinModel car decoder already handles.
//
// Matching shipped data: each `<Archive>.aar` (e.g. `Yam15_1.aar`) is an ALAR
// holding per-car-slot AMS sub-objects named `<base>S<slot:02>_<part>_0.ams`
// (parts B, BN, Bre, Bsh, Bsp, FB0/FB1, FF0/FF1, LB/LF, MB/MF, ZZnn) plus one
// `.aod` object definition per part.  The car slot equals the auxiliary index
// the trainmdl FileNameData mapping already resolves.
//
// Only the body group {B, BN, Bre, Bsh, Bsp} is merged here.  The reason is
// NOT that the other parts live in a separate local space — that earlier
// inference is FALSIFIED (2026-08-11c).  Measured evidence:
//
//   * The train `.aod` is a fixed 84-byte ALOD v2 record carrying exactly two
//     properties, `ParentNodeID` and `MeshID`.  It contains no floats and no
//     matrix.  Over every shipped `.aar` in `Data/`, 50,758 of 50,759 `.aod`
//     records carry `ParentNodeID == 0` (the one exception has no `ND  `
//     chunk at all).  There is no parent/child hierarchy and no per-part
//     transform in the shipped train data.
//   * `__settrainobjlink` (0x001b2478) walks `carTypeDef[+0xb0]` as 0x10-byte
//     records `{typeTag@0, flags@4, _@8, assetIndex@0xc}` and passes only
//     `assetIndex` to `objLinkPdb`.  No transform is read anywhere in it.
//   * Every car-slot AMS block uses the SAME vertex formats.  Per
//     `ALAmsMeshBlockV9Imp::CreateWork` (0x00332fc0), the position scale is
//     `1 << (blockHeader[6] >> 4)` and the format is `blockHeader[7] & 0xf`
//     (consumed by `ALMeshBlockImp::GetPos`, 0x0032fb8c, and
//     `ConvVector`, 0x0033072c, as `value / (1 << shift)`).  Across all
//     5,362 decodable car-slot blocks in the shipped corpus: position
//     shift 0 / format 2 (int16) with zero exceptions, normal shift 6 /
//     format 1, UV shift 12 / format 2 (5,359; the other 3 carry no UV
//     attribute).  The UV shift of 12 independently reproduces the
//     already-locked `u16 / 4096` UV scale, which is the cross-check that
//     the V9 nibble split (`>>4`) is the right one — V6 (0x00332bdc) uses
//     `>>3` and would not reproduce it.
//
// Because every part of every slot shares one position format with no
// per-part scale and no parent transform, the parts are already in a single
// common space.  What the earlier session read as "FB0 is authored in its own
// space, bbox ±8 on two axes" is simply what that mesh is: a 12-vertex cone
// flaring from z=0 to z=-3.97 — headlight-beam geometry, not a misplaced
// body part.  Likewise LB/LF and MB/MF are flat quads with one axis fully
// zero (billboard/flare planes), and ZZ00..ZZ12 are 13 copies of one sign quad
// (a one-of-N destination-sign selection).  CORRECTION (2026-11-10): "byte-identical" holds for the vertex positions only; the copies differ
// in their UVs (each one selects another destination cell of the atlas: Yam15_1S02 zz00 v 1369..1706 vs zz10 u 1430..1558 v 10..347; the
// Tok11_1S00 copies differ in 361 / 395 / 469 bytes). The selector is the train's waynoA / waynoB, see trainSignLinks.
//
// ── 2026-08-11d: the `carTypeDef[+0xb0]` draw-gate table, recovered ──
//
// The paragraph above used to end "these groups are therefore still NOT
// merged … runtime state this clean room has not recovered".  That gate is now
// recovered, from real static ELF bytes plus a live gdb dump of the running
// original.  Two corrections to the 2026-08-11c text above must be read with
// it:
//
//   (a) "the parts are already in a single common space; there is nothing to
//       transform them by" is FALSE for the eight light slots.  A per-part
//       translation table DOES exist — in `carTypeDef`, not in the `.aod`.
//       `__settrainattr` (0x001b259c) calls
//       `objTransAbs(obj, *(float*)(cTD+0x30+slot*0x10), *(float*)(cTD+0x38+
//       slot*0x10), *(float*)(cTD+0x3c+slot*0x10))`.  Eight 0x10-byte records
//       run 0x30..0xaf and end exactly where the link-table pointer at +0xb0
//       begins.  The narrow 08-11c claims (no transform in the `.aod`, none
//       read by `__settrainobjlink`) all still hold; the broad one does not.
//   (b) `flags & 0xe0000` is NOT the visibility gate.  It is a variant-bank
//       selector inside `__settrainobjlink`.  The visibility gate is the LOW
//       bits of the same word, consumed by `__settrainattr`.
//
// Layout of `carTypeDef` (stride 0xb4, an ELF `.data` array; live instances
// 0x00579268, 0x0057931c, 0x005793d0, 0x00579484, 0x00579538, 0x005795ec
// carry ids 0xb4..0xb9 in `+0x00` and car-slot 0..5 in `+0x08`):
//
//   +0x00 id   +0x04 name ptr   +0x08 car slot   +0x0c model id
//   +0x10/+0x14/+0x18  variant-bank counts (bank 0/1/2)
//   +0x30..+0xaf       8 x 0x10 light-slot translations {x@0, ?@4, y@8, z@0xc}
//   +0xb0              pointer to the link-record array (filled at runtime)
//
// The link array is 0x10-byte records `{typeTag@0, flags@4, ordinal@8,
// assetIndex@0xc}` terminated by `typeTag == -1`.  In the ELF only typeTag and
// flags are authored; `initTrainMdlTable` (0x001b5a20) fills `+0x8` with the
// record's rank in typeTag order, sets `+0xc` to the record's ORIGINAL
// authored position, then `shellSort`s the array by typeTag.  So **assetIndex
// == the record's index in the authored ELF table**, which is exactly the AMS
// part ordinal inside the car slot (`.aod` MeshID = base + (ordinal +
// slot*0x20)*2, locked 2026-08-11c: 0=b, 1=bn, 2=bre, 3=bsh, 4=bsp, 5=fb0,
// 6=fb1, 7=ff0, 8=ff1, 9=lb, 10=lf, 11=mb, 12=mf, 13..25=zz00..zz12).
//
// Authored table for the light-bearing end-car type at **0x0058917c** (14
// records; this is the table `carTypeDef` 0x0057931c and 0x00579268 point to
// live), read straight out of the ELF, alongside the part name its authored
// index resolves to:
//
//   idx  typeTag  flags      part
//     0     1     0x00000001  b     bit0  -> `_trainobj+0x08` main object
//     1    10     0x00008000  bn    (flags & 0xe8000)==0x8000 -> attr 0x40000
//     2    11     0x00000008  bre   bit3  -> per-car object list
//     3     0     0x00002000  bsh
//     4     4     0x00010000  bsp   bit16 -> attr 0x20000 (blend) + 2-slot grp
//     5     8     0x00000804  fb0   rear-only + dimLight1
//     6     8     0x00001004  fb1   rear-only + dimLight2
//     7     8     0x00000022  ff0   front-only + brightLights[0]
//     8     8     0x00000042  ff1   front-only + brightLights[1]
//     9     9     0x00000004  lb    rear-only
//    10     9     0x00000002  lf    front-only
//    11     7     0x00000004  mb    rear-only
//    12     7     0x00000002  mf    front-only
//    13    14     0x00028000  zz00  0x20000 variant bank 0 (count = cTD+0x10)
//
// and the plain intermediate-car type at **0x0058820c** (6 records): the same
// b/bn/bre/bsh/bsp five plus the zz bank — no lights, no markers.
//
// Live confirmation (gdb on the original ARM binary, breakpoint at
// `__settrainattr` entry where r2 is the real `_trainobj*`, title-screen
// 11-car Yamanote consist): car 0 -> carTypeDef 0x0057931c (14 records),
// car 10 -> 0x00579268 (14 records), cars 1..9 -> 0x005793d0 / 0x00579484 /
// 0x00579538 / 0x005795ec (6 records each).  Every runtime record's
// `assetIndex` equalled its authored ELF index exactly as above.  The light
// translations on the end-car type read
// `fb0 (+0.656, 1.452, 9.84)  fb1 (-0.656, …)  ff0 (+0.890, …)  ff1 (-0.890, …)`
// — the bright pair outboard of the dim pair, which is how an E231's
// headlights sit relative to its tail lights.  `cTD+0x10 = 13` (bank 0 = the
// 13 `zz` copies); `cTD+0x14 = cTD+0x18 = 0`, so variant banks 1 and 2 link
// nothing for this train.
//
// The visibility rule, decoded from `__settrainattr` and confirmed by
// `__procobjectall` (0x0020174c), which skips any object with attribute bit
// `0x40000000` set — so `objAttrSet(obj, 0x40000000)` means HIDE:
//
//   flags & 0x6 == 0 : drawn on every car
//   flags & 0x2      : drawn on the FIRST car only (hidden last + middle)
//   flags & 0x4      : drawn on the LAST car only  (hidden first + middle)
//   flags & 0x10     : hidden on first and last, i.e. middle cars only
//   flags & 0x100000 : never drawn
//
// (the first-car test is evaluated before the last-car test, so a one-car
// consist takes the first-car branch).  What is merged here as a result:
//
//   * the body group {b, bn, bre, bsh, bsp} — flags & 0x6 == 0 — on every car;
//   * `lf` and `mf` on the first car, `lb` and `mb` on the last car.  These
//     four carry NO light-slot bit, so `__settrainattr` never calls
//     `objTransAbs` on them: they draw at their authored AMS position, and
//     merging them is a pure additive fix;
//   * `zz00`.  Its record is present in every car type's table. (The 2026-08-11c claim that the 13 `zz` meshes are byte-identical, so that the
//     bank-0 selector `_trainsys->flags` (= waynoA, trainsys +0x14) does not matter, is FALSE: the copies share their geometry but select other
//     UV cells, i.e. other destinations. The live dump read waynoA == 0 at rest. The selection is ported in trainSignLinks / the `sign` argument
//     of decodeTrainCarAmsMesh; this merge of `zz00` stays the default of callers that pass no sign selection.)
//
// Still NOT merged, deliberately: `fb0/fb1/ff0/ff1`.  Those four are the light
// slots.  They are repositioned per car type by the `carTypeDef+0x30` table
// above and then rescaled every frame by `_lightscale` (0x001b4868: 4.0->1.0
// for the bright pair, 2.0->1.0 for the dim pair, interpolated over a
// 15000..100000 distance range) — a distance-compensated additive glow
// billboard, not static opaque geometry.  Merging them into the body triangle
// buffer would bake a metre-scale cone through the cab at a fixed size.  That
// needs a separate glow-billboard pass and the per-car-type translation table,
// and is left open rather than approximated.
//
// Source axes are (x = lateral, y = up, z = along-track); the renderer's car
// space is (x = along-track, y = lateral, z = up), so the loader permutes.
// The assembler's position law (ALAmsMeshBlockV9Imp / SetPosTransParam, RE_assembler.md section 2; ams_oki.h applies the same law to the
// scenery): final = raw_s16 * (ALMS.bounds[3] / 32768) + ALMS.bounds[0..2], with bounds = the four floats at ALMS +0x0c (the part's bounding
// sphere: centre, radius). decodeAmsV10CarMesh returns raw / 4096, so the factor on its output is bounds[3] / 8.
// VERIFIED on the original's GL trace (lane run tk1, the 11 cars of the oncoming Yamanote train, Osaki standstill): the world image of
// every part's raw origin and the matrices PV^-1 * MVP give a per-part uniform scale of bounds[3] / 32768 to the precision of that trace (b of model 182:
// 10.2887 / 8 = 1.2861 -> a 20.0 m body, 2.95 m wide, 3.92 m high; zz00: 1.5114 / 8 = 0.1889) and the bias (0.427, 3.095, -0.004)
// of that b, which puts the car on the route point with no lift (the file-unit mesh was 22% too small, 3 m too low and 0.43 m off-centre).
// 2026-11-11: the exact factor is bounds[3] * 0x38000100 = bounds[3] / 32767 (ConvIndexBlock 0x3924c0, assets/ams_pos_law.h): the uMVPMatrix of the Yam15_1 / Osa01 part draws of three
// original captures has that scale to 2e-7 and 1.0000305 times bounds[3] / 32768. DGF_OKI_AMS=0 restores bounds[3] / 32768.
struct TrainPosLaw {
    float scale = 1.0f;       // multiplies decodeAmsV10CarMesh's raw / 4096 values
    float offset[3] = {0.0f, 0.0f, 0.0f};
};
inline TrainPosLaw trainPosLaw(const AlmsHeader& h) {
    TrainPosLaw law;
    if (h.boundsF[3] > 0.0f && h.boundsF[3] == h.boundsF[3]) {
        law.scale = amsPosScale(h.boundsF[3]) * 4096.0f;   // times decodeAmsV10CarMesh's raw / 4096 (both factors are powers of two: raw * amsPosScale exactly)
        for (int i = 0; i < 3; ++i) law.offset[i] = h.boundsF[i];
    }
    return law;
}

// The under-frame draw-class boundary on the cooked up axis (metres): the
// car body's floor line. The atlas's under-frame art band (the bogie frames,
// the wheels, the under-equipment) maps to ~0..0.9 m and the body skirt's
// lowest opaque band starts ~1.0 m; the original draws everything below the
// floor through its no-discard train pass (the masked body pass discards the
// art's mask-0 cells: a middle car draws 984 of the 1620 `b` indices through
// the masked pass, orig_gld5 trace frame 2100).
inline constexpr float kTrainUnderframeUpM = 1.0f;

// One position law of a part (ConvIndexBlock 0x3924c0, assets/ams_pos_law.h): local position = raw * scale + off, file axes (x lateral, y up, z along) = the ALMS header's bounds: this is the
// L matrix (diag(scale) | off) of the part's vertex list, scale = bounds[3] * 0x38000100 (amsPosScale).
struct TrainPartLaw {
    float scale = 0.0f;
    float off[3] = {0.0f, 0.0f, 0.0f};
    // The part's draw order inside its car (trainCarAmsPartDrawOrder: the link records' type tags: bsh 0, b 1, mb / mf 7, lb / lf 9, bn 10, zz 14, other 50). Parts whose law is the same but whose
    // order differs are separate entries, so one law entry is one part (one DrawElements of the original); the exact car draw issues the runs in ascending order (stable).
    uint8_t order = 50;
};
inline constexpr uint16_t kTrainNoLaw = 0xffffu;   // a vertex without raw integers (the lamp pool): the exact chain does not draw it

struct TrainCarAmsMesh {
    // The integers the original draws with (GL_SHORT positions, file axes) and the law of the part each vertex belongs to (index into `laws`): the direct car draw
    // (graphics/train_chain.h) needs them; xyz below stays the CPU-evaluated path of the legacy code.
    std::vector<int16_t> raw;        // 3 per vertex
    std::vector<uint16_t> lawIdx;    // 1 per vertex
    std::vector<TrainPartLaw> laws;
    std::vector<float> xyz;          // 3 floats/vertex, metres, renderer axes
    std::vector<float> uv;           // 2 floats/vertex, normalized (u16/4096)
    std::vector<float> shade;        // 1 float/vertex: the part's draw colour relative to the car colour (trainCarAmsPartShade)
    std::vector<uint16_t> triangles; // triangle list
    // One byte per triangle (parallel to `triangles`): 1 = the under-frame
    // class — every vertex sits below the car body's floor line (the cooked up
    // axis < kTrainUnderframeUpM). That region's atlas cells (the bogie
    // frames, the wheels, the under-equipment: Yam15_1TexD u 0.85-0.99,
    // v 0.33-0.50) are masked OUT in the atlas's EC1A alpha plane (mask 0), so
    // the original draws them through its no-discard train pass — the same
    // reason its trace shows a middle car's `b` draw at 984 of the file's 1620
    // indices (frame 2100). Drawing them through the masked body pass discards
    // every fragment and leaves the flat dark slab under the train.
    std::vector<uint8_t> underframe;
    int partCount = 0;
    float alongSpan = 0.0f;          // decoded along-track extent, metres
    int bodyIndexCount = 0;          // triangle indices of the body parts (a prefix of `triangles`)
    float lawOffset[3] = {0, 0, 0};  // the position law of the last decoded block (file x, y, z), metres
    float lawScale = 0.0f;
    // One entry per decoded part (`b`, `bn`, `bsh`, `zz00`, the markers ...): its triangle indices [first, first + count) of `triangles`, so a caller
    // can draw the parts one by one in the original's order (trainCarAmsPartDrawOrder).
    struct Span {
        std::string part;   // lower case
        int first = 0;
        int count = 0;
        // The part's ALMS header bounds (boundsF[0..2] = mesh +0x1c .. +0x24 in file axes (lateral, up, along), boundsF[3] = mesh +0x28): ALModelDrawGLES::Draw 0x392240 tests this sphere
        // (node translation + the offset, radius = the extent) against the camera's frustum once per mesh (graphics/model_cull.h). extent 0 = unknown.
        float cullOff[3] = {0.0f, 0.0f, 0.0f};
        float cullExtent = 0.0f;
    };
    std::vector<Span> spans;
};

inline std::string trainCarAmsPartLower(const std::string& part) {
    std::string lower;
    lower.reserve(part.size());
    for (char c : part) lower.push_back(static_cast<char>(std::tolower(
        static_cast<unsigned char>(c))));
    return lower;
}

inline bool trainCarAmsPartIsBody(const std::string& part) {
    const std::string lower = trainCarAmsPartLower(part);
    return lower == "b" || lower == "bn" || lower == "bre" ||
           lower == "bsh" || lower == "bsp";
}

// The destination-sign parts of a car slot: ZZ00.. (most archives), Z00.. (Tok10_1, Yam10_3, Yam10_4), ZZa.. (the bank-1 copies of Chu26_1 / Chu29_1).
// No other part name of the shipped archives starts with `z` (tests/train_sign_test.cpp walks every archive).
inline bool trainCarAmsPartIsSign(const std::string& lowerPart) {
    return !lowerPart.empty() && lowerPart[0] == 'z';
}

// The order the original draws a car's opaque parts in: the link records' type tags, ascending (bsh 0, b 1, mb / mf 7, lamps 8, lb / lf 9, bn 10,
// bre 11, zz 14..16; the settled route-select page's car draws in the local nm02 trace: 78 = bsh, 1749 = b, 6 = mf, 24 = lf, 120 = bn, 18 = zz00).
// `cls`: 0 body colour (bsh, b), 1 bn colour, 2 zz colour, 3 marker (the body colour of the markers' own category).
inline void trainCarAmsPartDrawOrder(const std::string& lowerPart, int& order, int& cls) {
    cls = 0;
    if (lowerPart == "bsh") order = 0;
    else if (lowerPart == "b") order = 1;
    else if (lowerPart == "mb" || lowerPart == "mf") { order = 7; cls = 3; }
    else if (lowerPart == "lb" || lowerPart == "lf") { order = 9; cls = 3; }
    else if (lowerPart == "bn") { order = 10; cls = 1; }
    else if (trainCarAmsPartIsSign(lowerPart)) { order = 14; cls = 2; }
    else order = 50;
}

// The authored `flags` word from `carTypeDef[+0xb0]` for a part, keyed by the
// part name its authored table index resolves to.  Values are the literal
// words read out of the ELF link tables at 0x0058917c (14-record end-car type)
// and 0x0058820c (6-record intermediate type) — see the evidence block above.
// Returns 0 for any part this clean room has not seen a record for, which is
// the "drawn on every car, no special attribute" case.
inline uint32_t trainCarAmsPartDrawFlags(const std::string& part) {
    const std::string p = trainCarAmsPartLower(part);
    if (p == "b") return 0x00000001u;
    if (p == "bn") return 0x00008000u;
    if (p == "bre") return 0x00000008u;
    if (p == "bsh") return 0x00002000u;
    if (p == "bsp") return 0x00010000u;
    if (p == "fb0") return 0x00000804u;
    if (p == "fb1") return 0x00001004u;
    if (p == "ff0") return 0x00000022u;
    if (p == "ff1") return 0x00000042u;
    if (p == "lb") return 0x00000004u;
    if (p == "lf") return 0x00000002u;
    if (p == "mb") return 0x00000004u;
    if (p == "mf") return 0x00000002u;
    if (p.size() == 4 && p.compare(0, 2, "zz") == 0) return 0x00028000u;
    return 0u;
}

// The part's draw colour relative to the car's body colour. MEASURED from the original's GL trace, not decompiled:
// orig_gld5 frame 2100 (and orig_osaki_bld frame 2796), texture-110 draws, uColor.rgb / LightColor(121,117,83)/128:
// every body-class part (bsh, b, lf, mf, lb, mb) of a middle car draws at 0.75 x LightColor, bn at 0.375 (0.5 x), the
// zz00 decal at 1.5 (2 x) with uZOffset -0.001. The formula that produces the per-part colour (the DB base colour the
// PdbRendETex path hands to WinSetDBBaseColor, 0x196e38) is not decompiled: OPEN. The common 0.75 is the renderer's.
inline float trainCarAmsPartShade(const std::string& part) {
    const std::string p = trainCarAmsPartLower(part);
    if (p == "bn") return 0.5f;
    if (trainCarAmsPartIsSign(p)) return 2.0f;
    return 1.0f;
}

// `__settrainattr` (0x001b259c) visibility, transcribed branch for branch.
// `objAttrSet(obj, 0x40000000)` hides — `__procobjectall` (0x0020174c) skips
// any object carrying that bit.  The first-car test runs before the last-car
// test, so a one-car consist takes the first-car branch, exactly as here.
inline bool trainCarAmsPartIsVisible(uint32_t flags, bool isFirstCar,
                                     bool isLastCar) {
    if (flags & 0x00100000u) return false;          // unconditional hide
    if (flags & 0x00000010u) {                      // middle cars only
        if (isFirstCar || isLastCar) return false;
    }
    if ((flags & 0x00000006u) == 0u) return true;   // no end restriction
    if (isFirstCar) return (flags & 0x00000004u) == 0u;
    if (isLastCar) return (flags & 0x00000002u) == 0u;
    return false;                                   // middle car: hidden
}

// Which part groups this loader merges into the opaque body mesh.  The light
// slots fb0/fb1/ff0/ff1 are excluded on purpose (distance-scaled additive glow
// billboards repositioned from `carTypeDef+0x30`); see the evidence block.
inline bool trainCarAmsPartIsLightSlot(const std::string& part) {
    const std::string p = trainCarAmsPartLower(part);
    return p == "fb0" || p == "fb1" || p == "ff0" || p == "ff1";
}

inline bool trainCarAmsPartIsMerged(const std::string& part, bool isFirstCar,
                                    bool isLastCar) {
    const std::string p = trainCarAmsPartLower(part);
    if (trainCarAmsPartIsLightSlot(p)) return false;
    // Only the one selected `zz` variant is drawn; this name rule (copy 0) is the default of callers that pass no selection
    // (decodeTrainCarAmsMesh's `sign` argument selects the copy by the train's waynoA / waynoB instead).
    if (p.size() == 4 && p.compare(0, 2, "zz") == 0 && p != "zz00") return false;
    // "bre" (attr 0x10000 -> PdbRendETexSTOffset) and "bsp" (attr 0x20000 -> PdbRendETexSpecular) are the original's
    // environment-map parts (rendPdbDirectWithAttr 0x2056e4, attr bits set by __settrainattr 0x1b259c). They sample the
    // scrolling reflection region of the atlas through their own blend state and are never part of the opaque textured
    // body pass: the original's train draws of a car are bsh, b, [lf+mf | lb+mb], bn, zz00 only (orig_gld5 trace frame
    // 2100, texture 110, draws 151-179: a middle car is 78/984/132/12 indices = bsh/b/bn/zz00). Merging them as opaque
    // textured triangles painted the marble reflection region over the roof and the end face.
    if (p == "bre" || p == "bsp") return false;
    const bool known = trainCarAmsPartIsBody(p) || p == "lb" || p == "lf" ||
                       p == "mb" || p == "mf" || p == "zz00";
    if (!known) return false;
    return trainCarAmsPartIsVisible(trainCarAmsPartDrawFlags(p), isFirstCar,
                                    isLastCar);
}

// Extracts `<slot>` and `<part>` from `<base>S00_bre_0.ams`. Returns false for
// any entry that does not carry the car-slot naming.
inline bool parseTrainCarAmsName(const std::string& name, int& slot,
                                 std::string& part) {
    if (name.size() < 10) return false;
    if (name.compare(name.size() - 6, 6, "_0.ams") != 0) return false;
    const size_t stem = name.size() - 6;
    // Find the last "S<dd>_" before the part name.
    for (size_t i = stem; i-- > 0;) {
        if ((name[i] == 'S' || name[i] == 's') && i + 3 < stem &&
            std::isdigit(static_cast<unsigned char>(name[i + 1])) &&
            std::isdigit(static_cast<unsigned char>(name[i + 2])) &&
            name[i + 3] == '_') {
            slot = (name[i + 1] - '0') * 10 + (name[i + 2] - '0');
            part = name.substr(i + 4, stem - (i + 4));
            return !part.empty();
        }
    }
    return false;
}

// Resolve a trainmdl auxiliary index to a car slot actually present in the
// archive.  Most shipped `.aar`s number their slots from `S00`, but
// `Tok32_1_1b.aar` (Tokaido diagram 13, form 75) starts at `S01` and runs to
// `S07`, so an `S00` lookup finds nothing and the whole formation silently
// falls back to the PDB path.
//
// Which reading is correct is NOT decided by the shipped data: exactly one
// trainmdl row (model 410 → FileNameData 346) references `Tok32_1_1b`, and it
// asks for auxiliary index 0.  Under an absolute reading that names the
// missing `S00`; under an ordinal reading it names `S01`.  Both leave 6 of the
// 7 slots unused, so this archive cannot discriminate them.  What IS measured:
// each part's `.aod` MeshID is `base + slot * 0x40` using the ABSOLUTE slot
// number (`Tok32_1_1bS01_B.aod` = 0x607840 = 0x607800 + 1*0x40), matching
// `__settrainobjlink`'s `(assetIndex + carTypeDef[+8] * 0x20) * 2`.
//
// So: prefer the absolute slot, and only when it is absent fall back to the
// n-th present slot.  That fixes the silent whole-formation fallback without
// asserting the undecided reading.
inline int resolveTrainCarAmsSlot(const std::vector<ArchiveEntry>& entries,
                                  int carSlot) {
    std::vector<int> present;
    for (const auto& entry : entries) {
        int slot = -1;
        std::string part;
        if (!parseTrainCarAmsName(entry.name, slot, part)) continue;
        if (std::find(present.begin(), present.end(), slot) == present.end())
            present.push_back(slot);
    }
    if (present.empty()) return carSlot;
    std::sort(present.begin(), present.end());
    if (std::find(present.begin(), present.end(), carSlot) != present.end())
        return carSlot;
    // Only the measured situation is remapped: the archive's slot numbering
    // STARTS above the requested index (Tok32_1_1b begins at S01).  Anything
    // else — an index past the end, or a hole in the middle of the numbering —
    // is left alone deliberately, so `decodeTrainCarAmsMesh` still finds no
    // parts and still returns false, and the caller still falls back to the
    // PDB path.  Remapping those cases would silently render a DIFFERENT car
    // instead of visibly falling back, which is strictly worse than the bug
    // this function exists to fix.
    if (carSlot >= 0 && carSlot < present.front() &&
        carSlot < static_cast<int>(present.size())) {
        return present[static_cast<size_t>(carSlot)];
    }
    return carSlot;
}

// Decode one car slot's drawn part groups out of an already-read
// `<Archive>.aar`.  `isFirstCar`/`isLastCar` are the consist-position inputs
// `__settrainattr` tests (`carIndex == 0` / `carIndex == carCount - 1`); the
// defaults reproduce a middle car, i.e. the body-only set this function
// returned before the draw-gate table was recovered.
//
// `sign` (default nullptr = the earlier rule: the part named `zz00` of every car): the sign parts the car draws, as ordinals (trainSignSelectFor:
// __settrainobjlink 0x1b2478's bank rule with the train's waynoA / waynoB). A part is a sign part when its name starts with `z` and its ordinal
// (its AAR entry id minus the slot's `b` entry id, halved: MeshID = base + (ordinal + slot * 0x20) * 2, `b` is ordinal 0 of every link table)
// is one of the selected ordinals; an empty selection draws no sign (a bank whose count is 0 links nothing).
inline bool decodeTrainCarAmsMesh(const uint8_t* data, size_t size, int carSlot,
                                  TrainCarAmsMesh& out, bool isFirstCar = false,
                                  bool isLastCar = false, bool bodyFirst = false, int partSet = 0,
                                  const TrainSignSelect* sign = nullptr) {
    out = TrainCarAmsMesh{};
    if (!data || size < 8) return false;
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(data, size);
    } catch (...) {
        return false;
    }
    carSlot = resolveTrainCarAmsSlot(entries, carSlot);
    // The slot's `b` entry id: ordinal 0 (link record 0 of every one of the 26 tables is `b`), the zero of the sign parts' ordinals. An archive
    // without entry ids (ALAR v1) or without a `b` part keeps the name rule (`zz00`).
    bool haveBId = false;
    uint32_t bEntryId = 0;
    if (sign != nullptr) {
        for (const auto& entry : entries) {
            int slot = -1;
            std::string part;
            if (entry.id == 0 || !parseTrainCarAmsName(entry.name, slot, part) || slot != carSlot) continue;
            if (trainCarAmsPartLower(part) == "b") { haveBId = true; bEntryId = entry.id; break; }
        }
    }
    float alongMin = 0.0f, alongMax = 0.0f;
    bool haveSpan = false;
    // Two passes over the part list: the body parts first, then the marker/lamp parts (lb/lf/mb/mf/zz00), so the
    // body triangles are a prefix of the car's triangle range (TrainCarAmsMesh::bodyIndexCount). The merged set and
    // each part's own triangles are unchanged; only the order of the parts inside one car's buffer differs.
    // bodyFirst == false (the default): ONE pass in archive order, byte-identical to the earlier decode.
    for (int pass = 0; pass < (bodyFirst ? 2 : 1); ++pass) {
    for (const auto& entry : entries) {
        int slot = -1;
        std::string part;
        if (!parseTrainCarAmsName(entry.name, slot, part)) continue;
        if (slot != carSlot) continue;
        // partSet 1: just the `bre` environment/highlight part (attr 0x10000, drawn additively with its own colour; never merged into the
        // opaque body range); 2 / 3: just the front (lf, mf: draw-flag bit 0x2) / back (lb, mb: bit 0x4) marker parts, which __settrainattr
        // 0x1b259c shows on the first / last car of the train's car list (the host picks them by list position, not by row order).
        {
            const std::string lowerPart = trainCarAmsPartLower(part);
            bool selected;
            if (partSet == 1) selected = lowerPart == "bre";
            else if (partSet == 2) selected = lowerPart == "lf" || lowerPart == "mf";
            else if (partSet == 3) selected = lowerPart == "lb" || lowerPart == "mb";
            // partSet 4: just the `b` body part (link record flag bit 0, the object __maptrain 0x1b2790 stores at car+8): the model whose bound
            // box procMenuTrainModel 0x1fef98 reads (PdbGetBoundBoxAddress) for the look-at height of the route-select page's train.
            else if (partSet == 4) selected = lowerPart == "b";
            else if (haveBId && trainCarAmsPartIsSign(lowerPart)) {
                // the sign part(s) __settrainobjlink 0x1b2478 linked for this car (bank rule, see trainSignLinks): by ordinal, not by name
                const int ordinal = static_cast<int32_t>(entry.id - bEntryId) / 2;
                selected = false;
                for (int k = 0; k < sign->count; ++k) selected = selected || sign->ordinal[k] == ordinal;
                selected = selected && trainCarAmsPartIsVisible(trainCarAmsPartDrawFlags("zz00"), isFirstCar, isLastCar);
            }
            else selected = trainCarAmsPartIsMerged(part, isFirstCar, isLastCar);
            if (!selected) continue;
        }
        const bool partIsBody = trainCarAmsPartIsBody(part);
        // The first pass (bodyFirst) holds what every car draws: b, bn, bsh and the sign (zz) destination decal(s) (a middle car is exactly
        // these four, 78/984/132/12 indices in the traces); the second pass the end cars' marker parts. alongSpan below stays the
        // body measurement (partIsBody).
        const bool partAlwaysDrawn = partIsBody || (haveBId ? trainCarAmsPartIsSign(trainCarAmsPartLower(part)) : trainCarAmsPartLower(part) == "zz00");
        if (bodyFirst && partAlwaysDrawn != (pass == 0)) continue;
        std::vector<uint8_t> payload;
        try {
            payload = extractAlarEntry(data, size, entry);
        } catch (...) {
            continue;
        }
        if (payload.size() < 4 ||
            std::memcmp(payload.data(), "ALMS", 4) != 0) {
            continue;
        }
        AmsResource res;
        try {
            res = parseAmsResource(payload.data(), payload.size());
        } catch (...) {
            continue;
        }
        const size_t spanStart = out.triangles.size();
        for (const auto& block : res.blocks) {
            AmsCarMesh mesh =
                decodeAmsV10CarMesh(block.raw.data(), block.raw.size());
            if (mesh.vertexCount <= 0 || mesh.indexCount < 3) continue;
            // 2026-11-11: the descriptor-driven decoder now reads the untextured stride-9 blocks (the two "Bre" quads of Yam42_1 S00 / S01: material flags 0xb0, no
            // texture layer, no uv) that the 13-byte decoder dropped. The car atlas draw has no untextured path, so they stay out of it, as before (not placed in any
            // captured frame; see local/research/ams_block_kinds_2026-11-11.md).
            if (!mesh.hasUv) continue;
            // The AMS vertex u16 pair IS the original's GL texture coordinate: the original draws the car with
            // aTexCoord = the file's (u16, v16) unchanged (GL_SHORT, not normalised) and uTextureMatrix = diag(1/4096),
            // uTextureTrans = uUVOffset = 0 (orig_gld5 trace frame 2100, texture 110 draws; the body vertices of
            // Yam15_1S00_b_0.ams equal the GL arrays element for element, tools/car_ams_verts.cpp), so u and v both
            // divide by 4096 over the whole 2048x392 atlas: no extra u scale, no v remap, no row flip. The earlier
            // u*2 and the affine v remap were fitted to a white-column scan and sampled the wrong atlas region.
            if (mesh.vertexCount <= 0 || mesh.indexCount < 3) continue;
            const uint32_t base = static_cast<uint32_t>(out.xyz.size() / 3);
            if (base + static_cast<uint32_t>(mesh.vertexCount) > 0xffffu) {
                continue;  // keep the u16 triangle indices addressable
            }
            const TrainPosLaw law = trainPosLaw(res.header);
            out.lawOffset[0] = law.offset[0];
            out.lawOffset[1] = law.offset[1];
            out.lawOffset[2] = law.offset[2];
            out.lawScale = law.scale;
            // The part's L (ConvIndexBlock): the scale the law above applies to raw / 4096 is amsPosScale * 4096, so L's scale is law.scale / 4096 (a power-of-two division, exact).
            uint16_t lawId = kTrainNoLaw;
            if (mesh.rawPos.size() == static_cast<size_t>(mesh.vertexCount) * 3) {
                int partOrder = 50, partClass = 0;
                trainCarAmsPartDrawOrder(trainCarAmsPartLower(part), partOrder, partClass);
                if (out.laws.empty() || out.laws.back().scale != law.scale / 4096.0f || out.laws.back().off[0] != law.offset[0] ||
                    out.laws.back().off[1] != law.offset[1] || out.laws.back().off[2] != law.offset[2] || out.laws.back().order != static_cast<uint8_t>(partOrder)) {
                    TrainPartLaw pl;
                    pl.scale = law.scale / 4096.0f;
                    for (int k = 0; k < 3; ++k) pl.off[k] = law.offset[k];
                    pl.order = static_cast<uint8_t>(partOrder);
                    out.laws.push_back(pl);
                }
                lawId = static_cast<uint16_t>(out.laws.size() - 1);
            }
            for (int v = 0; v < mesh.vertexCount; ++v) {
                if (lawId != kTrainNoLaw) {
                    for (int k = 0; k < 3; ++k) out.raw.push_back(mesh.rawPos[3 * static_cast<size_t>(v) + k]);
                } else {
                    for (int k = 0; k < 3; ++k) out.raw.push_back(0);
                }
                out.lawIdx.push_back(lawId);
                const float sx = law.offset[0] + mesh.xyz[3 * v + 0] * law.scale;
                const float sy = law.offset[1] + mesh.xyz[3 * v + 1] * law.scale;
                const float sz = law.offset[2] + mesh.xyz[3 * v + 2] * law.scale;
                out.xyz.push_back(sz);   // along-track
                out.xyz.push_back(sx);   // lateral
                out.xyz.push_back(sy);   // up
                out.uv.push_back(mesh.uv[2 * v + 0]);
                out.uv.push_back(mesh.uv[2 * v + 1]);
                out.shade.push_back(trainCarAmsPartShade(part));
                // `alongSpan` feeds the car-pitch fallback, so it stays a
                // BODY measurement: the marker/sign parts newly merged here
                // must not move a pitch that is already locked by test.
                if (partIsBody) {
                    if (!haveSpan) {
                        alongMin = alongMax = sz;
                        haveSpan = true;
                    } else {
                        alongMin = std::min(alongMin, sz);
                        alongMax = std::max(alongMax, sz);
                    }
                }
            }
            // The AMS index stream of a car part is a plain TRIANGLE LIST (quads as k,k+1,k+2,k,k+2,k+3), drawn by the
            // original with mode GL_TRIANGLES and count = the stream length rounded down to a multiple of 3 (orig_gld5
            // trace frame 2100: b = 1749 of 1750 file indices, bsh 78 = 78, bn 120 = 120; the 1750th is a stray 0).
            // Scanning it as a strip (every consecutive triple, parity flip) built spurious triangles across the quad
            // seams and mirrored winding, which showed as dark diagonal halves on the end faces.
            for (int t = 0; t + 2 < mesh.indexCount; t += 3) {
                int a = mesh.strip[t], b = mesh.strip[t + 1],
                    c = mesh.strip[t + 2];
                if (a == b || b == c || c == a) continue;
                out.triangles.push_back(static_cast<uint16_t>(base + a));
                out.triangles.push_back(static_cast<uint16_t>(base + b));
                out.triangles.push_back(static_cast<uint16_t>(base + c));
                // The under-frame class (see TrainCarAmsMesh::underframe):
                // every vertex below the body floor line. The floor height
                // reads off the cooked up axis (the law-transformed sy): the
                // Yam15_1 atlas's under-frame art band maps to ~0..0.9 m and
                // the body skirt's lowest opaque band starts ~1.0 m; the
                // split reproduces the original's masked/unmasked draw split
                // (a middle car: 984 masked of 1620 `b` indices, frame 2100).
                const float ay = out.xyz[3 * (base + a) + 2];
                const float by = out.xyz[3 * (base + b) + 2];
                const float cy = out.xyz[3 * (base + c) + 2];
                // (2026-11-08, the real-GPU wheel fix) The `bsh` part IS the
                // under-frame band art (the bogie frames, the wheels): the
                // whole part classifies as under-frame regardless of the
                // cooked up axis. The web run's GL probe showed the band's
                // triangles still drawing through the MASKED body pass (its
                // part mask 0 cells discard every fragment — the wheels
                // missing above the rails on the real-GPU browsers) while the
                // floor-line rule had classified them as body.
                const bool partIsUnderframeBand = trainCarAmsPartLower(part) == "bsh";
                // 2 = the bsh part itself (the bogie/wheel cards + the ground shadow
                // card: the ORIG draws it first and keeps it out of the glass pass),
                // 1 = another triangle below the floor line, 0 = body. Since 2026-11-10
                // every class draws through the ORIG's masked pass (the class only
                // orders the draws: bsh first, outside the glass re-draw).
                out.underframe.push_back(
                    partIsUnderframeBand
                        ? 2u
                        : ((ay < kTrainUnderframeUpM && by < kTrainUnderframeUpM &&
                            cy < kTrainUnderframeUpM)
                               ? 1u
                               : 0u));
            }
            ++out.partCount;
        }
        if (out.triangles.size() > spanStart) {
            TrainCarAmsMesh::Span sp;
            sp.part = trainCarAmsPartLower(part);
            sp.first = static_cast<int>(spanStart);
            sp.count = static_cast<int>(out.triangles.size() - spanStart);
            for (int k = 0; k < 3; ++k) sp.cullOff[k] = res.header.boundsF[k];
            sp.cullExtent = res.header.boundsF[3];
            out.spans.push_back(sp);
        }
    }
    if (bodyFirst && pass == 0) out.bodyIndexCount = static_cast<int>(out.triangles.size());
    }
    out.alongSpan = haveSpan ? (alongMax - alongMin) : 0.0f;
    return out.partCount > 0 && out.triangles.size() >= 3;
}

// `<Archive>.aar` → `<Archive>TexD.aar` / `<Archive>TexN.aar`. The atlas is a
// single ALLZ-wrapped ALAR holding one `<base>_D.atx` / `_N.atx` ALTX whose
// ALIG child is EC1A (ETC1 + 4bpp alpha); Yam15_1 measures 2048x392.
inline std::string trainCarAmsTextureArchiveName(const std::string& archiveName,
                                                 TrainModelVariant variant) {
    const size_t dot = archiveName.rfind(".aar");
    const std::string stem =
        dot == std::string::npos ? archiveName : archiveName.substr(0, dot);
    return stem + (variant == TrainModelVariant::Primary ? "TexD.aar"
                                                         : "TexN.aar");
}


// ─────────────────────────────────────────────────────────────────────────
// 2026-08-11f: the headlight / tail-light glow pass (`fb0/fb1/ff0/ff1`)
// ─────────────────────────────────────────────────────────────────────────
//
// 08-11d left these four part groups unmerged and called them "distance-scaled
// additive glow billboards".  Two halves of that description are now MEASURED
// and one is FALSIFIED.
//
// FALSIFIED — they are not billboards, and they are not synthesized quads.
//   * `__maptrain` (0x001b2790) stores the light-slot pointers straight out of
//     the per-record object array:
//         `brightLights[n] = *(void**)((int)renderObjPtr + linkIndex * 4)`
//         `dimLight1/2     = *(void**)((int)renderObjPtr + linkIndex * 4)`
//     i.e. the "light" IS the authored `fb0/fb1/ff0/ff1` AMS mesh object for
//     that link record — the 12-vertex cone / flat flare plane already decoded
//     in 08-11c.  There is no separate quad object anywhere in the path.
//   * Camera-facing is a real engine feature and these objects do not have it.
//     `objCalcCoord` (0x00200ff0) overwrites an object's 3x3 from the win0 view
//     basis only when attribute bit `0x02000000` is set.  `__settrainattr`
//     (0x001b259c) opens by calling `objAttrReset(obj, 0x7fffffff)` on EVERY
//     link object — which clears bit 0x02000000 (`objAttrReset` is
//     `*obj &= ~mask`, 0x00200d00) — and never sets it again.  So the glow
//     geometry draws in the CAR's orientation, not the camera's.
//
// MEASURED — what the four groups actually get.
//   * A per-slot translation, `objTransAbs(obj, cTD[+0x30 + slot*0x10],
//     cTD[+0x38 + ...], cTD[+0x3c + ...])`.  Slot index comes from the same
//     flags word, exactly as `__settrainattr` computes it (see
//     `trainLightSlotIndexForFlags` below).
//   * Attribute `0x08000000`, set on the light object and on nothing else.
//     In `__rendobj` (0x00201478) that bit selects the branch
//     `WinSetDBBaseColorRGBF(a*r, a*g, a*b)` — the object's RGB premultiplied
//     by its own alpha — instead of the plain `WinSetDBBaseColorRGBF(r,g,b)`
//     the body parts take.  Premultiplied colour is measured; the GS
//     alpha-blend register behind it was NOT located, so the exact blend
//     function stays ASSUMED (see ENGINE_DIVERGENCE.md).
//   * A per-frame uniform rescale from `_lightscale` (0x001b4868) — the reason
//     these can never be merged into the opaque body buffer.
//
// `_lightscale`, re-decompiled this session rather than trusted:
//
//     d = *(int*)(*(int*)car->renderObjPtr + 0xb8);      // projected Z
//     bright = d < 15000  ? 4.0f
//            : d < 100000 ? 4.0f - (float)(d - 15000) * DAT_001b4950
//                         : 1.0f;
//     for (slot = 0; slot < 6; ++slot)                    // brightLights[0..5]
//         if (car->brightLights[slot]) objScaleAbs(obj, s, s, s);
//     dim    = d < 15000  ? 2.0f
//            : d < 100000 ? 2.0f - (float)(d - 15000) * DAT_001b4954
//                         : 1.0f;
//     if (car->dimLight1) objScaleAbs(...);  if (car->dimLight2) objScaleAbs(...);
//
// The two slopes are literal floats read out of the binary, not inferred:
//   DAT_001b4950 = 0x381408C5 = 3.5294118e-05 = 3 / 85000
//   DAT_001b4954 = 0x37456107 = 1.1764706e-05 = 1 / 85000
// so both curves are exactly linear from their near value to 1.0 across
// d = 15000..100000, i.e. 4.0 -> 1.0 and 2.0 -> 1.0.  Distant lights are
// scaled UP, which is the perspective compensation that keeps a light visible
// at range.
//
// `d` is NOT metres.  `objCalcCoord` fills `objctl+0xb0..0xbc` with
// `sceVu0RotTransPers(&obj[0xb0], win0Proj44 * objWorld, {0,0,0}, 0)`
// (0x00199774), which is `(int)((z_clip / w) * 16)`, and then clamps it to
// 0..0xffffff — the PS2 24-bit Z range.  `ALMatrix44Imp::PerspectiveFov`
// (0x0028bc20) builds that projection as
//     m[3][2] = -1
//     m[2][2] = (zmin*f - zmax*n) / (n - f)
//     m[2][3] = (n*f*(zmin - zmax)) / (n - f)
// so with w = -z_view = depth,
//     z/w = -m[2][2] + m[2][3]/depth = (zmax - zmin)*n/(f - n) * (f/depth - 1)
//           + zmin
// which lands exactly on zmax at depth == n and on zmin at depth == f — the
// self-check that this reading of the matrix layout is the right one.
//
// What is NOT measured: the (zmin, zmax) pair and the (n, f) the running game
// hands its win0 camera.  `ALCameraImp::CalcProjection` (0x00328790) was not
// unwound, and no caller of `ALCameraImp::SetPerspectiveFov` (0x003285f0)
// carries literal arguments.  `trainLightProjectedZ` below therefore takes the
// clean room's OWN near/far and the PS2 convention zmin = 0, zmax =
// 0xffffff/16 — the range the 24-bit clamp in `objCalcCoord` implies.  That
// single convention is the one ASSUMED input to this whole pass; everything
// else here is a literal from the binary.

// `__settrainattr` (0x001b259c), lines 54..76 of the decompilation: the light
// slot index a record's flags word selects, or -1 for "not a light slot".
// Transcribed in the original's order — the later tests overwrite the earlier
// ones, which is why 0x800/0x1000 lose to 0x20..0x400 when both are set.
inline int trainLightSlotIndexForFlags(uint32_t flags) {
    int slot;
    if (flags & 0x00001000u) slot = 1;              // dimLight2
    else if (flags & 0x00000800u) slot = 0;         // dimLight1
    else slot = -1;
    if (flags & 0x00000020u) slot = 2;              // brightLights[0]
    if (flags & 0x00000040u) slot = 3;              // brightLights[1]
    if (flags & 0x00000080u) slot = 4;              // brightLights[2]
    if (flags & 0x00000100u) slot = 5;              // brightLights[3]
    if (flags & 0x00000200u) slot = 6;              // brightLights[4]
    if (flags & 0x00000400u) slot = 7;              // brightLights[5]
    return slot;
}

// Slots 0 and 1 are `dimLight1`/`dimLight2` (the 2.0 -> 1.0 curve); slots 2..7
// are `brightLights[0..5]` (the 4.0 -> 1.0 curve).  `_lightscale` walks
// `brightLights` as a 6-pointer array at `+0xc + 2*4` and the two dim pointers
// separately, which is the same split.
inline bool trainLightSlotIsBright(int slot) { return slot >= 2; }

// `_lightscale` (0x001b4868) verbatim.  `projectedZ` is `objctl+0xb8`.
inline float trainLightGlowScale(int32_t projectedZ, bool bright) {
    const float nearScale = bright ? 4.0f : 2.0f;
    // 3/85000 and 1/85000, the literal floats at 0x001b4950 / 0x001b4954.
    const float slope = bright ? (3.0f / 85000.0f) : (1.0f / 85000.0f);
    if (projectedZ < 15000) return nearScale;
    if (projectedZ < 100000) {
        return nearScale - static_cast<float>(projectedZ - 15000) * slope;
    }
    return 1.0f;
}

// `objCalcCoord` (0x00200ff0) + `sceVu0RotTransPers` (0x00199774) +
// `ALMatrix44Imp::PerspectiveFov` (0x0028bc20), with the PS2 24-bit Z
// convention (zmin = 0 at the far plane, zmax = 0xffffff/16 at the near plane)
// as the one assumed input.  Returns the same clamp the original applies.
inline int32_t trainLightProjectedZ(float depth, float zNear, float zFar) {
    if (!(depth > 0.0f) || !(zFar > zNear) || !(zNear > 0.0f)) return 0xffffff;
    const double zMax = 16777215.0 / 16.0;
    const double z = zMax * (zNear / (zFar - zNear)) *
                     (static_cast<double>(zFar) / depth - 1.0);
    const double scaled = z * 16.0;   // sceVu0RotTransPers's param_4 == 0 path
    if (!(scaled > 0.0)) return 0xffffff;
    if (scaled > 16777215.0) return 0xffffff;
    return static_cast<int32_t>(scaled);
}

// The per-car-type light-slot translation table, `carTypeDef+0x30..+0xaf`.
//
// 08-11d dumped six car types by hand and listed "the translation table for
// the trains beyond the six car types dumped here" as still open.  It is no
// longer open: the whole `carTypeDef` array was read straight out of the
// shipped ELF's `.data` — 514 records of stride 0xb4 running 0x005745f4 ..
// 0x0058aea8 (image-local addresses; the Ghidra project's copy of the same
// array sits 0x3000 lower, e.g. the 08-11d live-traced record 0x00579268 is
// 0x0057c268 here).  The array bound is self-proving in three independent
// ways: `+0xb0` (the runtime-filled link pointer) is zero in every record,
// `+0x04` holds one shared name pointer, and `+0x0c` runs the FULL shipped
// FileNameData range 270..362 monotonically — the exact 93-archive span of
// `originalTrainArchiveForFileId`.  `+0x08` is the car slot.
//
// 181 of the 514 car types carry light slots, 775 nonzero slots in all.  The
// 08-11d live gdb values reproduce exactly: FileNameData 305 (`Yam15_1.aar`)
// slot 0 reads fb0 (+0.656, 1.452, 9.84), fb1 (-0.656, ...), ff0 (+0.890,
// 1.452, 9.83), ff1 (-0.890, ...).
//
// Component order is the record's, i.e. what `objTransAbs` is handed:
// x = lateral, y = up, z = along-track — the same AMS axis order
// `decodeTrainCarAmsMesh` permutes to (along, lateral, up).
struct TrainLightSlotEntry {
    uint16_t fileNameDataId;
    uint8_t carSlot;
    uint8_t slot;
    float x, y, z;
};

inline const TrainLightSlotEntry* trainLightSlotTable(size_t& count) {
    static constexpr TrainLightSlotEntry kTable[] = {
    {270, 0, 0, 1.080000f, 1.300000f, 9.850000f},
    {270, 0, 1, -1.080000f, 1.300000f, 9.850000f},
    {270, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {270, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {270, 1, 0, 1.080000f, 1.300000f, 9.850000f},
    {270, 1, 1, -1.080000f, 1.300000f, 9.850000f},
    {270, 1, 2, 0.100000f, 3.380000f, 9.900000f},
    {270, 1, 3, -0.100000f, 3.380000f, 9.900000f},
    {271, 0, 0, 1.085000f, 1.305000f, 9.910000f},
    {271, 0, 1, -1.085000f, 1.305000f, 9.910000f},
    {271, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {271, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {271, 1, 0, 1.085000f, 1.305000f, 9.910000f},
    {271, 1, 1, -1.085000f, 1.305000f, 9.910000f},
    {271, 1, 2, 0.100000f, 3.380000f, 9.900000f},
    {271, 1, 3, -0.100000f, 3.380000f, 9.900000f},
    {272, 0, 0, 1.090000f, 1.280000f, 9.850000f},
    {272, 0, 1, -1.090000f, 1.280000f, 9.850000f},
    {272, 0, 2, 0.140000f, 3.450000f, 9.900000f},
    {272, 0, 3, -0.140000f, 3.450000f, 9.900000f},
    {272, 1, 0, 1.090000f, 1.280000f, 9.850000f},
    {272, 1, 1, -1.090000f, 1.280000f, 9.850000f},
    {272, 1, 2, 0.140000f, 3.450000f, 9.900000f},
    {272, 1, 3, -0.140000f, 3.450000f, 9.900000f},
    {273, 0, 0, 1.090000f, 1.280000f, 9.850000f},
    {273, 0, 1, -1.090000f, 1.280000f, 9.850000f},
    {273, 0, 2, 0.140000f, 3.450000f, 9.900000f},
    {273, 0, 3, -0.140000f, 3.450000f, 9.900000f},
    {273, 1, 0, 1.090000f, 1.280000f, 9.850000f},
    {273, 1, 1, -1.090000f, 1.280000f, 9.850000f},
    {273, 1, 2, 0.140000f, 3.450000f, 9.900000f},
    {273, 1, 3, -0.140000f, 3.450000f, 9.900000f},
    {274, 0, 0, 1.090000f, 1.280000f, 9.850000f},
    {274, 0, 1, -1.090000f, 1.280000f, 9.850000f},
    {274, 0, 2, 0.140000f, 3.450000f, 9.900000f},
    {274, 0, 3, -0.140000f, 3.450000f, 9.900000f},
    {274, 1, 0, 1.090000f, 1.280000f, 9.850000f},
    {274, 1, 1, -1.090000f, 1.280000f, 9.850000f},
    {274, 1, 2, 0.140000f, 3.450000f, 9.900000f},
    {274, 1, 3, -0.140000f, 3.450000f, 9.900000f},
    {275, 0, 0, 1.085000f, 1.305000f, 9.910000f},
    {275, 0, 1, -1.085000f, 1.305000f, 9.910000f},
    {275, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {275, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {275, 1, 0, 1.100000f, 1.280000f, 9.850000f},
    {275, 1, 1, -1.100000f, 1.280000f, 9.850000f},
    {275, 1, 2, 0.120000f, 3.440000f, 9.900000f},
    {275, 1, 3, -0.120000f, 3.440000f, 9.900000f},
    {276, 0, 0, 1.085000f, 1.305000f, 9.910000f},
    {276, 0, 1, -1.085000f, 1.305000f, 9.910000f},
    {276, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {276, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {276, 1, 0, 1.085000f, 1.305000f, 9.910000f},
    {276, 1, 1, -1.085000f, 1.305000f, 9.910000f},
    {276, 1, 2, 0.100000f, 3.380000f, 9.900000f},
    {276, 1, 3, -0.100000f, 3.380000f, 9.900000f},
    {277, 0, 0, 1.085000f, 1.305000f, 9.910000f},
    {277, 0, 1, -1.085000f, 1.305000f, 9.910000f},
    {277, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {277, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {277, 1, 0, 1.085000f, 1.305000f, 9.910000f},
    {277, 1, 1, -1.085000f, 1.305000f, 9.910000f},
    {277, 1, 2, 0.100000f, 3.380000f, 9.900000f},
    {277, 1, 3, -0.100000f, 3.380000f, 9.900000f},
    {278, 0, 0, 1.085000f, 1.305000f, 9.910000f},
    {278, 0, 1, -1.085000f, 1.305000f, 9.910000f},
    {278, 0, 2, 0.100000f, 3.380000f, 9.900000f},
    {278, 0, 3, -0.100000f, 3.380000f, 9.900000f},
    {278, 1, 0, 1.085000f, 1.305000f, 9.910000f},
    {278, 1, 1, -1.085000f, 1.305000f, 9.910000f},
    {278, 1, 2, 0.100000f, 3.380000f, 9.900000f},
    {278, 1, 3, -0.100000f, 3.380000f, 9.900000f},
    {279, 0, 0, 1.100000f, 1.280000f, 9.850000f},
    {279, 0, 1, -1.100000f, 1.280000f, 9.850000f},
    {279, 0, 2, 0.120000f, 3.440000f, 9.900000f},
    {279, 0, 3, -0.120000f, 3.440000f, 9.900000f},
    {279, 1, 0, 1.100000f, 1.280000f, 9.850000f},
    {279, 1, 1, -1.100000f, 1.280000f, 9.850000f},
    {279, 1, 2, 0.120000f, 3.440000f, 9.900000f},
    {279, 1, 3, -0.120000f, 3.440000f, 9.900000f},
    {280, 0, 0, 0.970000f, 1.430000f, 9.600000f},
    {280, 0, 1, -0.970000f, 1.430000f, 9.600000f},
    {280, 0, 2, 0.980000f, 1.950000f, 9.619000f},
    {280, 0, 3, -0.980000f, 1.950000f, 9.619000f},
    {280, 1, 0, 0.970000f, 1.430000f, 9.600000f},
    {280, 1, 1, -0.970000f, 1.430000f, 9.600000f},
    {280, 1, 2, 0.980000f, 1.950000f, 9.619000f},
    {280, 1, 3, -0.980000f, 1.950000f, 9.619000f},
    {281, 0, 0, 0.985000f, 1.510000f, 9.700000f},
    {281, 0, 1, -0.985000f, 1.510000f, 9.700000f},
    {281, 0, 2, 0.995000f, 2.040000f, 9.710000f},
    {281, 0, 3, -0.995000f, 2.040000f, 9.710000f},
    {281, 1, 0, 0.985000f, 1.510000f, 9.700000f},
    {281, 1, 1, -0.985000f, 1.510000f, 9.700000f},
    {281, 1, 2, 0.995000f, 2.040000f, 9.710000f},
    {281, 1, 3, -0.995000f, 2.040000f, 9.710000f},
    {282, 0, 0, 0.960000f, 1.570000f, 9.710000f},
    {282, 0, 1, -0.960000f, 1.570000f, 9.710000f},
    {282, 0, 2, 0.980000f, 2.080000f, 9.730000f},
    {282, 0, 3, -0.980000f, 2.080000f, 9.730000f},
    {282, 1, 0, 0.960000f, 1.570000f, 9.710000f},
    {282, 1, 1, -0.960000f, 1.570000f, 9.710000f},
    {282, 1, 2, 0.980000f, 2.080000f, 9.730000f},
    {282, 1, 3, -0.980000f, 2.080000f, 9.730000f},
    {283, 0, 0, 0.972000f, 1.500000f, 10.090000f},
    {283, 0, 1, -0.972000f, 1.500000f, 10.090000f},
    {283, 0, 2, 0.962000f, 1.906000f, 10.104000f},
    {283, 0, 3, -0.962000f, 1.906000f, 10.104000f},
    {283, 1, 0, 0.972000f, 1.500000f, 10.090000f},
    {283, 1, 1, -0.972000f, 1.500000f, 10.090000f},
    {283, 1, 2, 0.962000f, 1.906000f, 10.104000f},
    {283, 1, 3, -0.962000f, 1.906000f, 10.104000f},
    {284, 0, 0, 0.985000f, 1.490000f, 10.100000f},
    {284, 0, 1, -0.985000f, 1.490000f, 10.100000f},
    {284, 0, 2, 0.962000f, 1.890000f, 10.194000f},
    {284, 0, 3, -0.962000f, 1.890000f, 10.194000f},
    {284, 1, 0, 0.985000f, 1.490000f, 10.100000f},
    {284, 1, 1, -0.985000f, 1.490000f, 10.100000f},
    {284, 1, 2, 0.962000f, 1.890000f, 10.194000f},
    {284, 1, 3, -0.962000f, 1.890000f, 10.194000f},
    {285, 0, 0, 0.966000f, 1.500000f, 10.088000f},
    {285, 0, 1, -0.966000f, 1.500000f, 10.088000f},
    {285, 0, 2, 0.972000f, 1.900000f, 10.088000f},
    {285, 0, 3, -0.972000f, 1.900000f, 10.088000f},
    {285, 0, 4, 0.000000f, 3.990000f, 9.695000f},
    {285, 1, 0, 0.966000f, 1.500000f, 10.088000f},
    {285, 1, 1, -0.966000f, 1.500000f, 10.088000f},
    {285, 1, 2, 0.972000f, 1.900000f, 10.088000f},
    {285, 1, 3, -0.972000f, 1.900000f, 10.088000f},
    {285, 1, 4, 0.000000f, 3.990000f, 9.695000f},
    {286, 0, 0, 0.976000f, 1.473000f, 10.085000f},
    {286, 0, 1, -0.976000f, 1.473000f, 10.085000f},
    {286, 0, 2, 0.000000f, 3.985000f, 9.695000f},
    {286, 0, 3, 0.966000f, 1.832000f, 10.094000f},
    {286, 0, 4, -0.966000f, 1.832000f, 10.094000f},
    {286, 1, 0, 0.711000f, 1.371000f, 9.610000f},
    {286, 1, 1, -0.711000f, 1.371000f, 9.610000f},
    {286, 1, 2, 0.465000f, 1.352000f, 9.726000f},
    {286, 1, 3, -0.465000f, 1.352000f, 9.726000f},
    {286, 1, 4, 0.155000f, 3.130000f, 8.160000f},
    {286, 1, 5, -0.155000f, 3.130000f, 8.160000f},
    {287, 0, 0, 1.095000f, 1.330000f, 9.690000f},
    {287, 0, 1, -1.095000f, 1.330000f, 9.690000f},
    {287, 0, 2, 0.206000f, 3.380000f, 9.615000f},
    {287, 0, 3, -0.206000f, 3.380000f, 9.615000f},
    {287, 1, 0, 1.095000f, 1.330000f, 9.690000f},
    {287, 1, 1, -1.095000f, 1.330000f, 9.690000f},
    {287, 1, 2, 0.206000f, 3.380000f, 9.615000f},
    {287, 1, 3, -0.206000f, 3.380000f, 9.615000f},
    {288, 0, 0, 1.095000f, 1.330000f, 9.690000f},
    {288, 0, 1, -1.095000f, 1.330000f, 9.690000f},
    {288, 0, 2, 0.206000f, 3.380000f, 9.615000f},
    {288, 0, 3, -0.206000f, 3.380000f, 9.615000f},
    {288, 1, 0, 1.095000f, 1.330000f, 9.690000f},
    {288, 1, 1, -1.095000f, 1.330000f, 9.690000f},
    {288, 1, 2, 0.206000f, 3.380000f, 9.615000f},
    {288, 1, 3, -0.206000f, 3.380000f, 9.615000f},
    {289, 0, 0, 1.095000f, 1.330000f, 9.690000f},
    {289, 0, 1, -1.095000f, 1.330000f, 9.690000f},
    {289, 0, 2, 0.206000f, 3.380000f, 9.615000f},
    {289, 0, 3, -0.206000f, 3.380000f, 9.615000f},
    {289, 1, 0, 1.095000f, 1.330000f, 9.690000f},
    {289, 1, 1, -1.095000f, 1.330000f, 9.690000f},
    {289, 1, 2, 0.206000f, 3.380000f, 9.615000f},
    {289, 1, 3, -0.206000f, 3.380000f, 9.615000f},
    {290, 0, 0, 1.095000f, 1.330000f, 9.690000f},
    {290, 0, 1, -1.095000f, 1.330000f, 9.690000f},
    {290, 0, 2, 0.206000f, 3.380000f, 9.615000f},
    {290, 0, 3, -0.206000f, 3.380000f, 9.615000f},
    {290, 1, 0, 1.095000f, 1.330000f, 9.690000f},
    {290, 1, 1, -1.095000f, 1.330000f, 9.690000f},
    {290, 1, 2, 0.206000f, 3.380000f, 9.615000f},
    {290, 1, 3, -0.206000f, 3.380000f, 9.615000f},
    {291, 0, 0, 1.095000f, 1.330000f, 9.690000f},
    {291, 0, 1, -1.095000f, 1.330000f, 9.690000f},
    {291, 0, 2, 0.206000f, 3.380000f, 9.615000f},
    {291, 0, 3, -0.206000f, 3.380000f, 9.615000f},
    {291, 1, 0, 1.095000f, 1.330000f, 9.690000f},
    {291, 1, 1, -1.095000f, 1.330000f, 9.690000f},
    {291, 1, 2, 0.206000f, 3.380000f, 9.615000f},
    {291, 1, 3, -0.206000f, 3.380000f, 9.615000f},
    {292, 0, 0, 1.020000f, 1.340000f, 9.840000f},
    {292, 0, 1, -1.020000f, 1.340000f, 9.840000f},
    {292, 0, 2, 1.020000f, 1.690000f, 9.890000f},
    {292, 0, 3, -1.020000f, 1.690000f, 9.890000f},
    {292, 1, 0, 1.020000f, 1.340000f, 9.840000f},
    {292, 1, 1, -1.020000f, 1.340000f, 9.840000f},
    {292, 1, 2, 1.020000f, 1.680000f, 9.940000f},
    {292, 1, 3, -1.020000f, 1.680000f, 9.940000f},
    {293, 0, 0, 1.020000f, 1.340000f, 9.850000f},
    {293, 0, 1, -1.020000f, 1.340000f, 9.850000f},
    {293, 0, 2, 1.020000f, 1.690000f, 9.890000f},
    {293, 0, 3, -1.020000f, 1.690000f, 9.890000f},
    {293, 1, 0, 1.020000f, 1.330000f, 9.860000f},
    {293, 1, 1, -1.020000f, 1.330000f, 9.860000f},
    {293, 1, 2, 1.020000f, 1.690000f, 9.890000f},
    {293, 1, 3, -1.020000f, 1.690000f, 9.890000f},
    {294, 0, 0, 1.020000f, 1.340000f, 9.840000f},
    {294, 0, 1, -1.020000f, 1.340000f, 9.840000f},
    {294, 0, 2, 1.020000f, 1.700000f, 9.890000f},
    {294, 0, 3, -1.020000f, 1.700000f, 9.890000f},
    {294, 1, 0, 1.020000f, 1.340000f, 9.840000f},
    {294, 1, 1, -1.020000f, 1.340000f, 9.840000f},
    {294, 1, 2, 1.020000f, 1.700000f, 9.890000f},
    {294, 1, 3, -1.020000f, 1.700000f, 9.890000f},
    {295, 0, 0, 1.020000f, 1.340000f, 9.850000f},
    {295, 0, 1, -1.020000f, 1.340000f, 9.850000f},
    {295, 0, 2, 1.020000f, 1.690000f, 9.900000f},
    {295, 0, 3, -1.020000f, 1.690000f, 9.900000f},
    {295, 1, 0, 1.020000f, 1.340000f, 9.850000f},
    {295, 1, 1, -1.020000f, 1.340000f, 9.850000f},
    {295, 1, 2, 1.020000f, 1.690000f, 9.900000f},
    {295, 1, 3, -1.020000f, 1.690000f, 9.900000f},
    {296, 0, 0, 0.895000f, 1.520000f, 9.700000f},
    {296, 0, 1, -0.895000f, 1.520000f, 9.700000f},
    {296, 0, 2, 0.655000f, 1.520000f, 9.700000f},
    {296, 0, 3, -0.655000f, 1.520000f, 9.700000f},
    {296, 1, 0, 0.895000f, 1.520000f, 9.700000f},
    {296, 1, 1, -0.895000f, 1.520000f, 9.700000f},
    {296, 1, 2, 0.655000f, 1.520000f, 9.700000f},
    {296, 1, 3, -0.655000f, 1.520000f, 9.700000f},
    {298, 0, 0, 0.895000f, 1.520000f, 9.700000f},
    {298, 0, 1, -0.895000f, 1.520000f, 9.700000f},
    {298, 0, 2, 0.655000f, 1.520000f, 9.700000f},
    {298, 0, 3, -0.655000f, 1.520000f, 9.700000f},
    {298, 1, 0, 0.895000f, 1.520000f, 9.700000f},
    {298, 1, 1, -0.895000f, 1.520000f, 9.700000f},
    {298, 1, 2, 0.655000f, 1.520000f, 9.700000f},
    {298, 1, 3, -0.655000f, 1.520000f, 9.700000f},
    {297, 0, 0, 0.970000f, 1.430000f, 9.669000f},
    {297, 0, 1, -0.970000f, 1.430000f, 9.669000f},
    {297, 0, 2, 0.720000f, 1.425000f, 9.700000f},
    {297, 0, 3, -0.720000f, 1.425000f, 9.720000f},
    {297, 1, 0, 0.970000f, 1.430000f, 9.669000f},
    {297, 1, 1, -0.970000f, 1.430000f, 9.669000f},
    {297, 1, 2, 0.720000f, 1.425000f, 9.700000f},
    {297, 1, 3, -0.720000f, 1.425000f, 9.720000f},
    {299, 0, 0, 0.895000f, 1.510000f, 9.710000f},
    {299, 0, 1, -0.895000f, 1.510000f, 9.710000f},
    {299, 0, 2, 0.655000f, 1.510000f, 9.700000f},
    {299, 0, 3, -0.655000f, 1.510000f, 9.700000f},
    {299, 1, 0, 0.895000f, 1.510000f, 9.710000f},
    {299, 1, 1, -0.895000f, 1.510000f, 9.710000f},
    {299, 1, 2, 0.655000f, 1.510000f, 9.700000f},
    {299, 1, 3, -0.655000f, 1.510000f, 9.700000f},
    {300, 0, 0, 0.988000f, 1.488000f, 9.700000f},
    {300, 0, 1, -0.988000f, 1.488000f, 9.700000f},
    {300, 0, 2, 0.756000f, 1.488000f, 9.690000f},
    {300, 0, 3, -0.756000f, 1.488000f, 9.690000f},
    {300, 1, 0, 0.988000f, 1.488000f, 9.700000f},
    {300, 1, 1, -0.988000f, 1.488000f, 9.700000f},
    {300, 1, 2, 0.756000f, 1.488000f, 9.740000f},
    {300, 1, 3, -0.756000f, 1.488000f, 9.740000f},
    {301, 0, 0, 0.990000f, 1.410000f, 9.810000f},
    {301, 0, 1, -0.990000f, 1.410000f, 9.810000f},
    {301, 0, 2, 0.760000f, 1.400000f, 9.830000f},
    {301, 0, 3, -0.760000f, 1.400000f, 9.830000f},
    {301, 1, 0, 0.990000f, 1.410000f, 9.810000f},
    {301, 1, 1, -0.990000f, 1.410000f, 9.810000f},
    {301, 1, 2, 0.760000f, 1.400000f, 9.830000f},
    {301, 1, 3, -0.760000f, 1.400000f, 9.830000f},
    {302, 0, 0, 0.990000f, 1.400000f, 9.820000f},
    {302, 0, 1, -0.990000f, 1.400000f, 9.820000f},
    {302, 0, 2, 0.760000f, 1.400000f, 9.830000f},
    {302, 0, 3, -0.760000f, 1.400000f, 9.830000f},
    {302, 1, 0, 0.990000f, 1.400000f, 9.820000f},
    {302, 1, 1, -0.990000f, 1.400000f, 9.820000f},
    {302, 1, 2, 0.760000f, 1.400000f, 9.830000f},
    {302, 1, 3, -0.760000f, 1.400000f, 9.830000f},
    {303, 0, 0, 0.950000f, 1.400000f, 9.830000f},
    {303, 0, 1, -0.950000f, 1.400000f, 9.830000f},
    {303, 0, 2, 0.760000f, 1.400000f, 9.830000f},
    {303, 0, 3, -0.760000f, 1.400000f, 9.830000f},
    {303, 1, 0, 0.950000f, 1.400000f, 9.830000f},
    {303, 1, 1, -0.950000f, 1.400000f, 9.830000f},
    {303, 1, 2, 0.760000f, 1.400000f, 9.830000f},
    {303, 1, 3, -0.760000f, 1.400000f, 9.830000f},
    {304, 0, 0, 0.950000f, 1.420000f, 9.820000f},
    {304, 0, 1, -0.950000f, 1.420000f, 9.820000f},
    {304, 0, 2, 0.760000f, 1.400000f, 9.830000f},
    {304, 0, 3, -0.760000f, 1.400000f, 9.830000f},
    {304, 1, 0, 0.950000f, 1.420000f, 9.820000f},
    {304, 1, 1, -0.950000f, 1.420000f, 9.820000f},
    {304, 1, 2, 0.760000f, 1.400000f, 9.830000f},
    {304, 1, 3, -0.760000f, 1.400000f, 9.830000f},
    {305, 0, 0, 0.656000f, 1.452000f, 9.840000f},
    {305, 0, 1, -0.656000f, 1.452000f, 9.840000f},
    {305, 0, 2, 0.890000f, 1.452000f, 9.830000f},
    {305, 0, 3, -0.890000f, 1.452000f, 9.830000f},
    {305, 1, 0, 0.656000f, 1.452000f, 9.840000f},
    {305, 1, 1, -0.656000f, 1.452000f, 9.840000f},
    {305, 1, 2, 0.890000f, 1.452000f, 9.830000f},
    {305, 1, 3, -0.890000f, 1.452000f, 9.830000f},
    {306, 0, 0, 0.656000f, 1.452000f, 9.840000f},
    {306, 0, 1, -0.656000f, 1.452000f, 9.840000f},
    {306, 0, 2, 0.890000f, 1.452000f, 9.830000f},
    {306, 0, 3, -0.890000f, 1.452000f, 9.830000f},
    {306, 1, 0, 0.656000f, 1.452000f, 9.840000f},
    {306, 1, 1, -0.656000f, 1.452000f, 9.840000f},
    {306, 1, 2, 0.890000f, 1.452000f, 9.830000f},
    {306, 1, 3, -0.890000f, 1.452000f, 9.830000f},
    {307, 0, 0, 0.860000f, 1.400000f, 9.840000f},
    {307, 0, 1, -0.860000f, 1.400000f, 9.840000f},
    {307, 0, 2, 0.900000f, 3.310000f, 9.770000f},
    {307, 0, 3, -0.900000f, 3.310000f, 9.770000f},
    {307, 1, 0, 0.860000f, 1.400000f, 9.840000f},
    {307, 1, 1, -0.860000f, 1.400000f, 9.840000f},
    {307, 1, 2, 0.900000f, 3.310000f, 9.770000f},
    {307, 1, 3, -0.900000f, 3.310000f, 9.770000f},
    {308, 0, 0, 0.860000f, 1.400000f, 9.840000f},
    {308, 0, 1, -0.860000f, 1.400000f, 9.840000f},
    {308, 0, 2, 0.900000f, 3.310000f, 9.770000f},
    {308, 0, 3, -0.900000f, 3.310000f, 9.770000f},
    {308, 1, 0, 0.860000f, 1.400000f, 9.840000f},
    {308, 1, 1, -0.860000f, 1.400000f, 9.840000f},
    {308, 1, 2, 0.900000f, 3.310000f, 9.770000f},
    {308, 1, 3, -0.900000f, 3.310000f, 9.770000f},
    {309, 0, 0, 0.860000f, 1.400000f, 9.840000f},
    {309, 0, 1, -0.860000f, 1.400000f, 9.840000f},
    {309, 0, 2, 0.900000f, 3.310000f, 9.770000f},
    {309, 0, 3, -0.900000f, 3.310000f, 9.770000f},
    {309, 1, 0, 0.860000f, 1.400000f, 9.840000f},
    {309, 1, 1, -0.860000f, 1.400000f, 9.840000f},
    {309, 1, 2, 0.900000f, 3.310000f, 9.770000f},
    {309, 1, 3, -0.900000f, 3.310000f, 9.770000f},
    {310, 0, 0, 1.130000f, 1.720000f, 9.799000f},
    {310, 0, 1, -1.130000f, 1.720000f, 9.799000f},
    {310, 0, 2, 0.880000f, 1.700000f, 9.830000f},
    {310, 0, 3, -0.880000f, 1.700000f, 9.830000f},
    {310, 1, 0, 1.130000f, 1.720000f, 9.799000f},
    {310, 1, 1, -1.130000f, 1.720000f, 9.799000f},
    {310, 1, 2, 0.880000f, 1.700000f, 9.830000f},
    {310, 1, 3, -0.880000f, 1.700000f, 9.830000f},
    {311, 0, 0, 1.130000f, 1.720000f, 9.799000f},
    {311, 0, 1, -1.130000f, 1.720000f, 9.799000f},
    {311, 0, 2, 0.880000f, 1.700000f, 9.830000f},
    {311, 0, 3, -0.880000f, 1.700000f, 9.830000f},
    {311, 1, 0, 1.130000f, 1.720000f, 9.799000f},
    {311, 1, 1, -1.130000f, 1.720000f, 9.799000f},
    {311, 1, 2, 0.880000f, 1.700000f, 9.830000f},
    {311, 1, 3, -0.880000f, 1.700000f, 9.830000f},
    {312, 0, 0, 1.130000f, 1.720000f, 9.799000f},
    {312, 0, 1, -1.130000f, 1.720000f, 9.799000f},
    {312, 0, 2, 0.880000f, 1.700000f, 9.830000f},
    {312, 0, 3, -0.880000f, 1.700000f, 9.830000f},
    {312, 1, 0, 1.130000f, 1.720000f, 9.799000f},
    {312, 1, 1, -1.130000f, 1.720000f, 9.799000f},
    {312, 1, 2, 0.880000f, 1.700000f, 9.830000f},
    {312, 1, 3, -0.880000f, 1.700000f, 9.830000f},
    {313, 0, 0, 0.958000f, 0.958000f, 9.663000f},
    {313, 0, 1, -0.958000f, 0.958000f, 9.663000f},
    {313, 0, 2, 0.000000f, 3.564000f, 9.784000f},
    {313, 0, 3, 0.232000f, 3.564000f, 9.784000f},
    {313, 0, 4, -0.232000f, 3.564000f, 9.784000f},
    {313, 1, 0, 0.958000f, 0.958000f, 9.663000f},
    {313, 1, 1, -0.958000f, 0.958000f, 9.663000f},
    {313, 1, 2, 0.000000f, 3.564000f, 9.784000f},
    {313, 1, 3, 0.232000f, 3.564000f, 9.784000f},
    {313, 1, 4, -0.232000f, 3.564000f, 9.784000f},
    {314, 0, 0, 0.975000f, 1.405000f, 9.740000f},
    {314, 0, 1, -0.975000f, 1.405000f, 9.740000f},
    {314, 0, 2, 0.720000f, 1.415000f, 9.770000f},
    {314, 0, 3, -0.720000f, 1.415000f, 9.770000f},
    {314, 1, 0, 0.975000f, 1.405000f, 9.740000f},
    {314, 1, 1, -0.975000f, 1.405000f, 9.740000f},
    {314, 1, 2, 0.720000f, 1.415000f, 9.770000f},
    {314, 1, 3, -0.720000f, 1.415000f, 9.770000f},
    {315, 0, 0, 0.975000f, 1.405000f, 9.740000f},
    {315, 0, 1, -0.975000f, 1.405000f, 9.740000f},
    {315, 0, 2, 0.720000f, 1.415000f, 9.770000f},
    {315, 0, 3, -0.720000f, 1.415000f, 9.770000f},
    {315, 1, 0, 0.975000f, 1.405000f, 9.740000f},
    {315, 1, 1, -0.975000f, 1.405000f, 9.740000f},
    {315, 1, 2, 0.720000f, 1.415000f, 9.770000f},
    {315, 1, 3, -0.720000f, 1.415000f, 9.770000f},
    {316, 0, 0, 0.975000f, 1.405000f, 9.740000f},
    {316, 0, 1, -0.975000f, 1.405000f, 9.740000f},
    {316, 0, 2, 0.720000f, 1.415000f, 9.770000f},
    {316, 0, 3, -0.720000f, 1.415000f, 9.770000f},
    {316, 1, 0, 0.975000f, 1.405000f, 9.740000f},
    {316, 1, 1, -0.975000f, 1.405000f, 9.740000f},
    {316, 1, 2, 0.720000f, 1.415000f, 9.770000f},
    {316, 1, 3, -0.720000f, 1.415000f, 9.770000f},
    {317, 0, 0, 0.975000f, 1.405000f, 9.740000f},
    {317, 0, 1, -0.975000f, 1.405000f, 9.740000f},
    {317, 0, 2, 0.720000f, 1.415000f, 9.770000f},
    {317, 0, 3, -0.720000f, 1.415000f, 9.770000f},
    {317, 1, 0, 0.975000f, 1.415000f, 9.750000f},
    {317, 1, 1, -0.975000f, 1.415000f, 9.750000f},
    {317, 1, 2, 0.720000f, 1.415000f, 9.770000f},
    {317, 1, 3, -0.720000f, 1.415000f, 9.770000f},
    {318, 0, 0, 0.835000f, 1.260000f, 9.800000f},
    {318, 0, 1, -0.835000f, 1.260000f, 9.800000f},
    {318, 0, 2, 0.956000f, 1.382000f, 9.890000f},
    {318, 0, 3, -0.955000f, 1.382000f, 9.890000f},
    {318, 0, 4, 0.710000f, 1.392000f, 9.920000f},
    {318, 0, 5, -0.710000f, 1.392000f, 9.920000f},
    {318, 1, 0, 0.835000f, 1.260000f, 9.800000f},
    {318, 1, 1, -0.835000f, 1.260000f, 9.800000f},
    {318, 1, 2, 0.956000f, 1.382000f, 9.890000f},
    {318, 1, 3, -0.955000f, 1.382000f, 9.890000f},
    {318, 1, 4, 0.710000f, 1.392000f, 9.920000f},
    {318, 1, 5, -0.710000f, 1.392000f, 9.920000f},
    {319, 0, 0, 0.880000f, 1.020000f, 9.840000f},
    {319, 0, 1, -0.880000f, 1.020000f, 9.840000f},
    {319, 0, 2, 0.950000f, 1.390000f, 9.920000f},
    {319, 0, 3, -0.950000f, 1.390000f, 9.920000f},
    {319, 0, 4, 0.730000f, 1.390000f, 9.920000f},
    {319, 0, 5, -0.730000f, 1.390000f, 9.920000f},
    {319, 1, 0, 0.880000f, 1.020000f, 9.840000f},
    {319, 1, 1, -0.880000f, 1.020000f, 9.840000f},
    {319, 1, 2, 0.950000f, 1.390000f, 9.920000f},
    {319, 1, 3, -0.950000f, 1.390000f, 9.920000f},
    {319, 1, 4, 0.730000f, 1.390000f, 9.920000f},
    {319, 1, 5, -0.730000f, 1.390000f, 9.920000f},
    {320, 0, 0, 0.835000f, 1.290000f, 9.830000f},
    {320, 0, 1, -0.835000f, 1.290000f, 9.830000f},
    {320, 0, 2, 0.956000f, 1.392000f, 9.860000f},
    {320, 0, 3, -0.956000f, 1.392000f, 9.860000f},
    {320, 0, 4, 0.710000f, 1.392000f, 9.889000f},
    {320, 0, 5, -0.710000f, 1.392000f, 9.889000f},
    {320, 1, 0, 0.816000f, 1.018000f, 9.850000f},
    {320, 1, 1, -0.816000f, 1.018000f, 9.850000f},
    {320, 1, 2, 0.955000f, 1.400000f, 9.850000f},
    {320, 1, 3, -0.955000f, 1.400000f, 9.850000f},
    {320, 1, 0, 0.816000f, 1.018000f, 9.850000f},
    {320, 1, 1, -0.816000f, 1.018000f, 9.850000f},
    {320, 1, 2, 0.955000f, 1.400000f, 9.850000f},
    {320, 1, 3, -0.955000f, 1.400000f, 9.850000f},
    {321, 0, 0, 0.816000f, 1.018000f, 9.830000f},
    {321, 0, 1, -0.816000f, 1.018000f, 9.830000f},
    {321, 0, 2, 0.965000f, 1.390000f, 9.850000f},
    {321, 0, 3, -0.965000f, 1.390000f, 9.850000f},
    {321, 1, 0, 0.816000f, 1.018000f, 9.830000f},
    {321, 1, 1, -0.816000f, 1.018000f, 9.830000f},
    {321, 1, 2, 0.965000f, 1.390000f, 9.850000f},
    {321, 1, 3, -0.965000f, 1.390000f, 9.850000f},
    {321, 0, 0, 0.816000f, 1.018000f, 9.830000f},
    {321, 0, 1, -0.816000f, 1.018000f, 9.830000f},
    {321, 0, 2, 0.965000f, 1.390000f, 9.850000f},
    {321, 0, 3, -0.965000f, 1.390000f, 9.850000f},
    {321, 1, 0, 0.816000f, 1.018000f, 9.830000f},
    {321, 1, 1, -0.816000f, 1.018000f, 9.830000f},
    {321, 1, 2, 0.965000f, 1.390000f, 9.850000f},
    {321, 1, 3, -0.965000f, 1.390000f, 9.850000f},
    {322, 0, 0, 0.816000f, 1.018000f, 9.830000f},
    {322, 0, 1, -0.816000f, 1.018000f, 9.830000f},
    {322, 0, 2, 0.965000f, 1.390000f, 9.850000f},
    {322, 0, 3, -0.965000f, 1.390000f, 9.850000f},
    {322, 1, 0, 0.816000f, 1.018000f, 9.830000f},
    {322, 1, 1, -0.816000f, 1.018000f, 9.830000f},
    {322, 1, 2, 0.965000f, 1.390000f, 9.850000f},
    {322, 1, 3, -0.965000f, 1.390000f, 9.850000f},
    {323, 0, 0, 0.816000f, 1.018000f, 9.830000f},
    {323, 0, 1, -0.816000f, 1.018000f, 9.830000f},
    {323, 0, 2, 0.965000f, 1.390000f, 9.850000f},
    {323, 0, 3, -0.965000f, 1.390000f, 9.850000f},
    {323, 1, 0, 0.816000f, 1.018000f, 9.830000f},
    {323, 1, 1, -0.816000f, 1.018000f, 9.830000f},
    {323, 1, 2, 0.965000f, 1.390000f, 9.850000f},
    {323, 1, 3, -0.965000f, 1.390000f, 9.850000f},
    {324, 0, 0, 0.830000f, 0.950000f, 9.735000f},
    {324, 0, 1, -0.830000f, 0.950000f, 9.735000f},
    {324, 0, 2, 0.000000f, 1.558000f, 9.986000f},
    {324, 0, 3, 0.305000f, 1.558000f, 9.986000f},
    {324, 0, 4, -0.305000f, 1.558000f, 9.986000f},
    {324, 0, 5, 0.000000f, 4.060000f, 4.930000f},
    {324, 0, 6, 0.185000f, 4.060000f, 4.930000f},
    {324, 0, 7, -0.185000f, 4.060000f, 4.930000f},
    {324, 1, 0, 0.830000f, 0.950000f, 9.735000f},
    {324, 1, 1, -0.830000f, 0.950000f, 9.735000f},
    {324, 1, 2, 0.000000f, 1.558000f, 9.986000f},
    {324, 1, 3, 0.305000f, 1.558000f, 9.986000f},
    {324, 1, 4, -0.305000f, 1.558000f, 9.986000f},
    {324, 1, 5, 0.000000f, 4.060000f, 4.930000f},
    {324, 1, 6, 0.185000f, 4.060000f, 4.930000f},
    {324, 1, 7, -0.185000f, 4.060000f, 4.930000f},
    {325, 0, 0, 0.830000f, 0.950000f, 9.735000f},
    {325, 0, 1, -0.830000f, 0.950000f, 9.735000f},
    {325, 0, 2, 0.000000f, 1.558000f, 9.986000f},
    {325, 0, 3, 0.305000f, 1.558000f, 9.986000f},
    {325, 0, 4, -0.305000f, 1.558000f, 9.986000f},
    {325, 0, 5, 0.000000f, 4.060000f, 4.930000f},
    {325, 0, 6, 0.185000f, 4.060000f, 4.930000f},
    {325, 0, 7, -0.185000f, 4.060000f, 4.930000f},
    {325, 1, 0, 0.830000f, 0.950000f, 9.735000f},
    {325, 1, 1, -0.830000f, 0.950000f, 9.735000f},
    {325, 1, 2, 0.000000f, 1.558000f, 9.986000f},
    {325, 1, 3, 0.305000f, 1.558000f, 9.986000f},
    {325, 1, 4, -0.305000f, 1.558000f, 9.986000f},
    {325, 1, 5, 0.000000f, 4.060000f, 4.930000f},
    {325, 1, 6, 0.185000f, 4.060000f, 4.930000f},
    {325, 1, 7, -0.185000f, 4.060000f, 4.930000f},
    {326, 0, 0, 1.184000f, 1.506000f, 10.090000f},
    {326, 0, 1, -1.184000f, 1.506000f, 10.090000f},
    {326, 0, 2, 0.680000f, 1.480000f, 10.200000f},
    {326, 0, 3, -0.680000f, 1.480000f, 10.200000f},
    {326, 0, 4, 0.930000f, 1.480000f, 10.175000f},
    {326, 0, 5, -0.930000f, 1.480000f, 10.175000f},
    {326, 1, 0, 1.164000f, 1.496000f, 10.090000f},
    {326, 1, 1, -1.164000f, 1.496000f, 10.090000f},
    {326, 1, 2, 0.670000f, 1.480000f, 10.200000f},
    {326, 1, 3, -0.670000f, 1.480000f, 10.200000f},
    {326, 1, 4, 0.930000f, 1.480000f, 10.135000f},
    {326, 1, 5, -0.930000f, 1.480000f, 10.135000f},
    {327, 0, 0, 1.184000f, 1.506000f, 10.090000f},
    {327, 0, 1, -1.184000f, 1.506000f, 10.090000f},
    {327, 0, 2, 0.680000f, 1.480000f, 10.200000f},
    {327, 0, 3, -0.680000f, 1.480000f, 10.200000f},
    {327, 0, 4, 0.930000f, 1.480000f, 10.175000f},
    {327, 0, 5, -0.930000f, 1.480000f, 10.175000f},
    {327, 1, 0, 1.164000f, 1.496000f, 10.090000f},
    {327, 1, 1, -1.164000f, 1.496000f, 10.090000f},
    {327, 1, 2, 0.670000f, 1.480000f, 10.200000f},
    {327, 1, 3, -0.670000f, 1.480000f, 10.200000f},
    {327, 1, 4, 0.930000f, 1.480000f, 10.135000f},
    {327, 1, 5, -0.930000f, 1.480000f, 10.135000f},
    {328, 0, 0, 0.620000f, 0.740000f, 9.660000f},
    {328, 0, 1, -0.620000f, 0.710000f, 9.660000f},
    {328, 0, 2, 0.740000f, 1.440000f, 9.660000f},
    {328, 0, 3, -0.740000f, 1.440000f, 9.660000f},
    {328, 1, 0, 0.620000f, 0.740000f, 9.660000f},
    {328, 1, 1, -0.620000f, 0.710000f, 9.660000f},
    {328, 1, 2, 0.740000f, 1.440000f, 9.660000f},
    {328, 1, 3, -0.740000f, 1.440000f, 9.660000f},
    {329, 0, 0, 0.966000f, 1.388000f, 9.580000f},
    {329, 0, 1, -0.966000f, 1.388000f, 9.580000f},
    {329, 0, 2, 0.974000f, 1.738000f, 9.574000f},
    {329, 0, 3, -0.974000f, 1.738000f, 9.644000f},
    {329, 0, 4, 0.000000f, 3.660000f, 9.124000f},
    {329, 1, 0, 0.966000f, 1.388000f, 9.580000f},
    {329, 1, 1, -0.966000f, 1.388000f, 9.580000f},
    {329, 1, 2, 0.974000f, 1.738000f, 9.574000f},
    {329, 1, 3, -0.974000f, 1.738000f, 9.644000f},
    {329, 1, 4, 0.000000f, 3.660000f, 9.124000f},
    {330, 0, 0, 0.946000f, 1.378000f, 9.570000f},
    {330, 0, 1, -0.946000f, 1.378000f, 9.570000f},
    {330, 0, 2, 0.944000f, 1.738000f, 9.584000f},
    {330, 0, 3, -0.944000f, 1.738000f, 9.584000f},
    {330, 0, 4, 0.000000f, 3.660000f, 9.124000f},
    {330, 1, 0, 0.946000f, 1.378000f, 9.570000f},
    {330, 1, 1, -0.946000f, 1.378000f, 9.570000f},
    {330, 1, 2, 0.944000f, 1.738000f, 9.584000f},
    {330, 1, 3, -0.944000f, 1.738000f, 9.584000f},
    {330, 1, 4, 0.000000f, 3.660000f, 9.124000f},
    {331, 0, 0, 0.155000f, 1.325000f, 10.332000f},
    {331, 0, 1, -0.155000f, 1.325000f, 10.260000f},
    {331, 0, 2, 0.215000f, 2.255000f, 10.180000f},
    {331, 0, 3, -0.215000f, 2.255000f, 10.180000f},
    {331, 0, 4, 0.000000f, 2.255000f, 10.180000f},
    {331, 1, 0, 0.155000f, 1.325000f, 10.332000f},
    {331, 1, 1, -0.155000f, 1.325000f, 10.332000f},
    {331, 1, 2, 0.215000f, 2.255000f, 10.322000f},
    {331, 1, 3, -0.215000f, 2.255000f, 10.322000f},
    {331, 1, 4, 0.000000f, 2.255000f, 10.322000f},
    {332, 0, 0, 0.475000f, 1.880000f, 10.259000f},
    {332, 0, 1, -0.475000f, 1.880000f, 10.259000f},
    {332, 0, 2, 0.000000f, 3.170000f, 8.809000f},
    {332, 0, 3, 0.680000f, 2.210000f, 9.950000f},
    {332, 0, 4, -0.680000f, 2.210000f, 9.950000f},
    {332, 1, 0, 0.475000f, 1.880000f, 10.259000f},
    {332, 1, 1, -0.475000f, 1.880000f, 10.259000f},
    {332, 1, 2, 0.000000f, 3.170000f, 8.809000f},
    {332, 1, 3, 0.680000f, 2.210000f, 9.950000f},
    {332, 1, 4, -0.680000f, 2.210000f, 9.950000f},
    {333, 0, 0, 0.475000f, 1.880000f, 10.259000f},
    {333, 0, 1, -0.475000f, 1.880000f, 10.259000f},
    {333, 0, 2, 0.000000f, 3.170000f, 8.809000f},
    {333, 0, 3, 0.680000f, 2.210000f, 9.950000f},
    {333, 0, 4, -0.680000f, 2.210000f, 9.950000f},
    {333, 1, 0, 0.475000f, 1.880000f, 10.259000f},
    {333, 1, 1, -0.475000f, 1.880000f, 10.259000f},
    {333, 1, 2, 0.000000f, 3.170000f, 8.809000f},
    {333, 1, 3, 0.680000f, 2.210000f, 9.950000f},
    {333, 1, 4, -0.680000f, 2.210000f, 9.950000f},
    {334, 0, 0, 0.565000f, 1.870000f, 10.200000f},
    {334, 0, 1, -0.565000f, 1.870000f, 10.200000f},
    {334, 0, 2, 0.080000f, 3.346000f, 8.330000f},
    {334, 0, 3, -0.080000f, 3.346000f, 8.330000f},
    {334, 0, 4, 0.730000f, 2.165000f, 9.880000f},
    {334, 0, 5, -0.730000f, 2.165000f, 9.880000f},
    {334, 1, 0, 1.086000f, 1.770000f, 10.388000f},
    {334, 1, 1, -1.086000f, 1.770000f, 10.388000f},
    {334, 1, 2, 0.080000f, 3.970000f, 9.834000f},
    {334, 1, 3, -0.080000f, 3.970000f, 9.834000f},
    {334, 1, 4, 0.878000f, 1.764000f, 10.448000f},
    {334, 1, 5, -0.878000f, 1.764000f, 10.448000f},
    {335, 0, 0, 0.565000f, 1.870000f, 10.200000f},
    {335, 0, 1, -0.565000f, 1.870000f, 10.200000f},
    {335, 0, 2, 0.080000f, 3.346000f, 8.330000f},
    {335, 0, 3, -0.080000f, 3.346000f, 8.330000f},
    {335, 0, 4, 0.730000f, 2.165000f, 9.880000f},
    {335, 0, 5, -0.730000f, 2.165000f, 9.880000f},
    {335, 1, 0, 1.086000f, 1.770000f, 10.388000f},
    {335, 1, 1, -1.086000f, 1.770000f, 10.388000f},
    {335, 1, 2, 0.080000f, 3.970000f, 9.834000f},
    {335, 1, 3, -0.080000f, 3.970000f, 9.834000f},
    {335, 1, 4, 0.878000f, 1.764000f, 10.448000f},
    {335, 1, 5, -0.878000f, 1.764000f, 10.448000f},
    {336, 0, 0, 0.254000f, 1.540000f, 10.315000f},
    {336, 0, 1, -0.254000f, 1.540000f, 10.315000f},
    {336, 0, 2, 1.255000f, 1.595000f, 10.190000f},
    {336, 0, 3, -1.255000f, 1.595000f, 10.190000f},
    {336, 0, 4, 1.060000f, 1.505000f, 10.220000f},
    {336, 0, 5, -1.060000f, 1.505000f, 10.220000f},
    {336, 1, 0, 0.662000f, 1.580000f, 10.420000f},
    {336, 1, 1, -0.662000f, 1.580000f, 10.420000f},
    {336, 1, 2, 0.960000f, 1.515000f, 10.385000f},
    {336, 1, 3, -0.960000f, 1.515000f, 10.385000f},
    {336, 1, 4, 1.154000f, 1.600000f, 10.350000f},
    {336, 1, 5, -1.154000f, 1.600000f, 10.350000f},
    {337, 0, 0, 0.254000f, 1.540000f, 10.315000f},
    {337, 0, 1, -0.254000f, 1.540000f, 10.315000f},
    {337, 0, 2, 1.255000f, 1.595000f, 10.190000f},
    {337, 0, 3, -1.255000f, 1.595000f, 10.190000f},
    {337, 0, 4, 1.060000f, 1.505000f, 10.220000f},
    {337, 0, 5, -1.060000f, 1.505000f, 10.220000f},
    {337, 1, 0, 0.662000f, 1.580000f, 10.420000f},
    {337, 1, 1, -0.662000f, 1.580000f, 10.420000f},
    {337, 1, 2, 0.960000f, 1.515000f, 10.385000f},
    {337, 1, 3, -0.960000f, 1.515000f, 10.385000f},
    {337, 1, 4, 1.154000f, 1.600000f, 10.350000f},
    {337, 1, 5, -1.154000f, 1.600000f, 10.350000f},
    {338, 0, 0, 0.662000f, 1.580000f, 10.420000f},
    {338, 0, 1, -0.662000f, 1.580000f, 10.420000f},
    {338, 0, 2, 0.960000f, 1.515000f, 10.385000f},
    {338, 0, 3, -0.960000f, 1.515000f, 10.385000f},
    {338, 0, 4, 1.154000f, 1.600000f, 10.350000f},
    {338, 0, 5, -1.154000f, 1.600000f, 10.350000f},
    {339, 0, 0, 0.662000f, 1.600000f, 10.285000f},
    {339, 0, 1, -0.662000f, 1.600000f, 10.285000f},
    {339, 0, 2, 0.960000f, 1.515000f, 10.385000f},
    {339, 0, 3, -0.960000f, 1.515000f, 10.385000f},
    {339, 0, 4, 1.154000f, 1.600000f, 10.350000f},
    {339, 0, 5, -1.154000f, 1.600000f, 10.350000f},
    {339, 1, 0, 0.254000f, 1.540000f, 10.315000f},
    {339, 1, 1, -0.254000f, 1.540000f, 10.315000f},
    {339, 1, 2, 1.255000f, 1.595000f, 10.190000f},
    {339, 1, 3, -1.255000f, 1.595000f, 10.190000f},
    {339, 1, 4, 1.060000f, 1.505000f, 10.220000f},
    {339, 1, 5, -1.060000f, 1.505000f, 10.220000f},
    {340, 0, 0, 0.320000f, 2.990000f, 7.537000f},
    {340, 0, 1, -0.320000f, 2.990000f, 7.537000f},
    {340, 0, 2, 0.500000f, 2.990000f, 7.567000f},
    {340, 0, 3, -0.500000f, 2.990000f, 7.567000f},
    {340, 1, 0, 0.320000f, 2.990000f, 7.537000f},
    {340, 1, 1, -0.320000f, 2.990000f, 7.537000f},
    {340, 1, 2, 0.500000f, 2.990000f, 7.567000f},
    {340, 1, 3, -0.500000f, 2.990000f, 7.567000f},
    {341, 0, 0, 1.140000f, 1.340000f, 10.354000f},
    {341, 0, 1, -1.140000f, 1.340000f, 10.354000f},
    {341, 0, 2, 1.049000f, 3.291000f, 10.390000f},
    {341, 0, 3, -1.049000f, 3.291000f, 10.390000f},
    {341, 1, 0, 1.140000f, 1.340000f, 10.354000f},
    {341, 1, 1, -1.140000f, 1.340000f, 10.354000f},
    {341, 1, 2, 1.049000f, 3.291000f, 10.390000f},
    {341, 1, 3, -1.049000f, 3.291000f, 10.390000f},
    {342, 0, 0, 1.140000f, 1.340000f, 10.365000f},
    {342, 0, 1, -1.140000f, 1.340000f, 10.365000f},
    {342, 0, 2, 1.049000f, 3.291000f, 10.390000f},
    {342, 0, 3, -1.049000f, 3.291000f, 10.390000f},
    {342, 1, 0, 1.140000f, 1.340000f, 10.365000f},
    {342, 1, 1, -1.140000f, 1.340000f, 10.365000f},
    {342, 1, 2, 1.049000f, 3.291000f, 10.390000f},
    {342, 1, 3, -1.049000f, 3.291000f, 10.390000f},
    {343, 0, 0, 1.140000f, 1.340000f, 10.364000f},
    {343, 0, 1, -1.140000f, 1.340000f, 10.364000f},
    {343, 0, 2, 1.059000f, 3.281000f, 10.390000f},
    {343, 0, 3, -1.059000f, 3.281000f, 10.390000f},
    {343, 1, 0, 1.140000f, 1.340000f, 10.364000f},
    {343, 1, 1, -1.140000f, 1.340000f, 10.364000f},
    {343, 1, 2, 1.059000f, 3.281000f, 10.390000f},
    {343, 1, 3, -1.059000f, 3.281000f, 10.390000f},
    {344, 0, 2, 1.176000f, 2.000000f, 8.380000f},
    {344, 0, 3, -1.176000f, 2.000000f, 8.380000f},
    {344, 1, 0, 1.005000f, 1.555000f, 10.470000f},
    {344, 1, 1, -1.005000f, 1.555000f, 10.470000f},
    {345, 0, 2, 1.176000f, 2.000000f, 8.380000f},
    {345, 0, 3, -1.176000f, 2.000000f, 8.380000f},
    {346, 0, 0, 1.005000f, 1.555000f, 10.470000f},
    {346, 0, 1, -1.005000f, 1.555000f, 10.470000f},
    {347, 0, 2, 1.176000f, 2.000000f, 8.380000f},
    {347, 0, 3, -1.176000f, 2.000000f, 8.380000f},
    {347, 1, 0, 1.020000f, 1.550000f, 10.580000f},
    {347, 1, 1, -1.020000f, 1.550000f, 10.580000f},
    {347, 1, 0, 1.020000f, 1.550000f, 10.580000f},
    {347, 1, 1, -1.020000f, 1.550000f, 10.580000f},
    {348, 0, 2, 1.185000f, 2.000000f, 8.360000f},
    {348, 0, 3, -1.185000f, 2.000000f, 8.360000f},
    {349, 0, 2, 1.176000f, 2.000000f, 8.380000f},
    {349, 0, 3, -1.176000f, 2.000000f, 8.380000f},
    {350, 0, 2, 1.175000f, 2.000000f, 8.350000f},
    {350, 0, 3, -1.175000f, 2.000000f, 8.350000f},
    {351, 0, 2, 0.740000f, 3.505000f, 8.950000f},
    {351, 0, 3, -0.740000f, 3.505000f, 8.950000f},
    {351, 1, 0, 1.002000f, 1.529000f, 9.030000f},
    {351, 1, 1, -1.002000f, 1.529000f, 9.030000f},
    {352, 0, 2, 0.740000f, 3.505000f, 8.950000f},
    {352, 0, 3, -0.740000f, 3.505000f, 8.950000f},
    {352, 1, 0, 1.016000f, 1.550000f, 10.590000f},
    {352, 1, 1, -1.016000f, 1.550000f, 10.590000f},
    {353, 0, 2, 0.740000f, 3.505000f, 8.950000f},
    {353, 0, 3, -0.740000f, 3.505000f, 8.950000f},
    {354, 0, 2, 0.730000f, 2.040000f, 8.680000f},
    {354, 0, 3, -0.730000f, 2.040000f, 8.680000f},
    {355, 0, 2, 0.730000f, 2.040000f, 8.680000f},
    {355, 0, 3, -0.730000f, 2.040000f, 8.680000f},
    {356, 0, 0, 0.450000f, 3.238000f, 8.676000f},
    {356, 0, 1, -0.450000f, 3.238000f, 8.676000f},
    {356, 0, 2, 0.270000f, 3.218000f, 8.866000f},
    {356, 0, 3, -0.270000f, 3.218000f, 8.866000f},
    {356, 0, 4, 0.090000f, 3.218000f, 8.866000f},
    {356, 0, 5, -0.090000f, 3.218000f, 8.866000f},
    {356, 1, 0, 0.450000f, 3.238000f, 8.676000f},
    {356, 1, 1, -0.450000f, 3.238000f, 8.676000f},
    {356, 1, 2, 0.270000f, 3.218000f, 8.866000f},
    {356, 1, 3, -0.270000f, 3.218000f, 8.866000f},
    {356, 1, 4, 0.090000f, 3.218000f, 8.866000f},
    {356, 1, 5, -0.090000f, 3.218000f, 8.866000f},
    {357, 0, 0, 1.072000f, 2.172000f, 9.990000f},
    {357, 0, 1, -1.072000f, 2.172000f, 9.990000f},
    {357, 0, 2, 1.072000f, 2.078000f, 10.070000f},
    {357, 0, 3, -1.072000f, 2.058000f, 10.070000f},
    {357, 0, 4, 1.264000f, 2.082000f, 9.952000f},
    {357, 0, 5, -1.264000f, 2.082000f, 9.952000f},
    {357, 1, 0, 1.072000f, 2.172000f, 9.990000f},
    {357, 1, 1, -1.072000f, 2.172000f, 9.990000f},
    {357, 1, 2, 1.072000f, 2.078000f, 10.070000f},
    {357, 1, 3, -1.072000f, 2.058000f, 10.070000f},
    {357, 1, 4, 1.264000f, 2.082000f, 9.952000f},
    {357, 1, 5, -1.264000f, 2.082000f, 9.952000f},
    {358, 0, 0, 1.076000f, 3.100000f, 9.320000f},
    {358, 0, 1, -1.076000f, 3.100000f, 9.320000f},
    {358, 0, 2, 0.830000f, 1.825000f, 9.434000f},
    {358, 0, 3, -0.830000f, 1.825000f, 9.434000f},
    {358, 1, 0, 1.076000f, 3.100000f, 9.320000f},
    {358, 1, 1, -1.076000f, 3.100000f, 9.320000f},
    {358, 1, 2, 0.830000f, 1.825000f, 9.434000f},
    {358, 1, 3, -0.830000f, 1.825000f, 9.434000f},
    {360, 0, 0, 1.036000f, 1.486000f, 9.676000f},
    {360, 0, 1, -1.036000f, 1.486000f, 9.676000f},
    {360, 0, 2, 0.790000f, 1.486000f, 9.850000f},
    {360, 0, 3, -0.790000f, 1.486000f, 9.850000f},
    {360, 0, 4, 0.086000f, 3.384000f, 9.780000f},
    {360, 0, 5, -0.086000f, 3.384000f, 9.780000f},
    {360, 1, 0, 1.036000f, 1.486000f, 9.676000f},
    {360, 1, 1, -1.036000f, 1.486000f, 9.676000f},
    {360, 1, 2, 0.790000f, 1.486000f, 9.850000f},
    {360, 1, 3, -0.790000f, 1.486000f, 9.850000f},
    {360, 1, 4, 0.086000f, 3.384000f, 9.780000f},
    {360, 1, 5, -0.086000f, 3.384000f, 9.780000f},
    {359, 0, 0, 1.088000f, 2.058000f, 7.720000f},
    {359, 0, 1, -1.088000f, 2.058000f, 7.720000f},
    {359, 0, 2, 0.882000f, 2.068000f, 7.740000f},
    {359, 0, 3, -0.882000f, 2.068000f, 7.740000f},
    {359, 1, 0, 1.088000f, 2.058000f, 7.720000f},
    {359, 1, 1, -1.088000f, 2.058000f, 7.720000f},
    {359, 1, 2, 0.882000f, 2.068000f, 7.740000f},
    {359, 1, 3, -0.882000f, 2.068000f, 7.740000f},
    {361, 0, 0, 1.005000f, 1.520000f, 9.670000f},
    {361, 0, 1, -1.005000f, 1.520000f, 9.670000f},
    {361, 0, 2, 0.750000f, 1.540000f, 9.680000f},
    {361, 0, 3, -0.750000f, 1.540000f, 9.680000f},
    {361, 1, 0, 1.005000f, 1.520000f, 9.670000f},
    {361, 1, 1, -1.005000f, 1.520000f, 9.670000f},
    {361, 1, 2, 0.750000f, 1.540000f, 9.680000f},
    {361, 1, 3, -0.750000f, 1.540000f, 9.680000f},
    {362, 0, 0, 1.005000f, 1.520000f, 9.670000f},
    {362, 0, 1, -1.005000f, 1.520000f, 9.670000f},
    {362, 0, 2, 0.750000f, 1.540000f, 9.680000f},
    {362, 0, 3, -0.750000f, 1.540000f, 9.680000f},
    {362, 1, 0, 1.005000f, 1.520000f, 9.670000f},
    {362, 1, 1, -1.005000f, 1.520000f, 9.670000f},
    {362, 1, 2, 0.750000f, 1.540000f, 9.680000f},
    {362, 1, 3, -0.750000f, 1.540000f, 9.680000f},
    };
    count = std::size(kTable);
    return kTable;
}

// Inverse of `originalTrainArchiveForFileId`, so a decoded formation's archive
// name can key the table without threading a second id through the loader.
inline int originalTrainFileIdForArchive(const char* archiveName) {
    if (archiveName == nullptr) return -1;
    for (int id = 270; id <= 362; ++id) {
        const char* name = originalTrainArchiveForFileId(id);
        if (name != nullptr && std::strcmp(name, archiveName) == 0) return id;
    }
    return -1;
}

inline bool trainLightSlotTranslation(int fileNameDataId, int carSlot, int slot,
                                      float out[3]) {
    size_t count = 0;
    const TrainLightSlotEntry* table = trainLightSlotTable(count);
    for (size_t i = 0; i < count; ++i) {
        const TrainLightSlotEntry& e = table[i];
        if (e.fileNameDataId != fileNameDataId ||
            e.carSlot != carSlot || e.slot != slot) {
            continue;
        }
        out[0] = e.x; out[1] = e.y; out[2] = e.z;
        return true;
    }
    return false;
}

// One drawn light-slot group.  `trans` is already permuted into the renderer's
// (along, lateral, up) frame, matching `TrainCarAmsMesh::xyz`.  The vertices
// this part indexes stay in LOCAL space: `objCalcCoord` applies
// `ttScaleMatrix` and only then `SetTranslation`, so the world position is
// `trans + scale * local`, with `scale` recomputed every frame.
struct TrainCarLightPart {
    int slot = -1;
    bool bright = false;
    bool rear = false;          // the part's draw flags carry 0x4 (rear-only: fb0/fb1); else it is front-only (0x2: ff0/ff1)
    float trans[3] = {0.0f, 0.0f, 0.0f};
    int vertexFirst = 0;
    int vertexCount = 0;
    int triangleFirst = 0;
    int triangleCount = 0;
    float cullOff[3] = {0.0f, 0.0f, 0.0f};   // the part's ALMS header bounds (see TrainCarAmsMesh::Span)
    float cullExtent = 0.0f;
};

struct TrainCarLightMesh {
    std::vector<float> xyz;
    std::vector<float> uv;
    std::vector<uint16_t> triangles;
    std::vector<TrainCarLightPart> parts;
    // The integers the original draws the lamp's vertex list with (GL_SHORT, file axes (lateral, up, along)) and the list's L (ConvIndexBlock 0x3924c0: diag(law.scale / 4096) | offset), parallel
    // to xyz (3 int16 / 1 law index per vertex; one law entry per block). The exact lamp draw (render/gl_renderer.h drawTaikouTrain) needs them; xyz stays the CPU-evaluated legacy placement.
    std::vector<int16_t> raw;
    std::vector<uint16_t> lawIdx;
    std::vector<TrainPartLaw> laws;
};

// Decode the light-slot part groups `decodeTrainCarAmsMesh` deliberately
// leaves out.  Same archive, same car slot, same AMS decode and same axis
// permutation; the difference is that each group keeps its own translation and
// its own draw range so the renderer can rescale it per frame.
//
// Only slots 0..3 (`fb0`, `fb1`, `ff0`, `ff1`) are emitted.  Slots 4..7 exist
// in the shipped translation table (144 of the 775 entries) but no dumped
// `carTypeDef[+0xb0]` link record carries flag 0x80/0x100/0x200/0x400, so the
// AMS part names that occupy them are unknown and guessing one would be a
// fabrication.  They are left undrawn, and said so in UNRESOLVED_ITEMS.md.
inline bool decodeTrainCarLightMesh(const uint8_t* data, size_t size,
                                    int carSlot, int fileNameDataId,
                                    TrainCarLightMesh& out,
                                    bool isFirstCar = false,
                                    bool isLastCar = false,
                                    bool allEnds = false) {
    out = TrainCarLightMesh{};
    if (!data || size < 8) return false;
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(data, size);
    } catch (...) {
        return false;
    }
    carSlot = resolveTrainCarAmsSlot(entries, carSlot);
    for (const auto& entry : entries) {
        int slotIndex = -1;
        std::string part;
        if (!parseTrainCarAmsName(entry.name, slotIndex, part)) continue;
        if (slotIndex != carSlot || !trainCarAmsPartIsLightSlot(part)) continue;
        const uint32_t flags = trainCarAmsPartDrawFlags(part);
        // Same consist-position gate as the body parts: `fb*` carry 0x4
        // (rear only), `ff*` carry 0x2 (front only). allEnds: the host picks the
        // end by the car's position in the train's car list (the other trains),
        // so keep every part that is visible on at least one end.
        if (allEnds ? !(trainCarAmsPartIsVisible(flags, true, false) || trainCarAmsPartIsVisible(flags, false, true))
                    : !trainCarAmsPartIsVisible(flags, isFirstCar, isLastCar)) continue;
        const int lightSlot = trainLightSlotIndexForFlags(flags);
        if (lightSlot < 0) continue;
        float trans[3] = {0.0f, 0.0f, 0.0f};
        if (!trainLightSlotTranslation(fileNameDataId, carSlot, lightSlot,
                                       trans)) {
            continue;  // no authored position for this car type: do not guess
        }
        std::vector<uint8_t> payload;
        try {
            payload = extractAlarEntry(data, size, entry);
        } catch (...) {
            continue;
        }
        if (payload.size() < 4 ||
            std::memcmp(payload.data(), "ALMS", 4) != 0) {
            continue;
        }
        AmsResource res;
        try {
            res = parseAmsResource(payload.data(), payload.size());
        } catch (...) {
            continue;
        }
        for (const auto& block : res.blocks) {
            AmsCarMesh mesh =
                decodeAmsV10CarMesh(block.raw.data(), block.raw.size());
            if (mesh.vertexCount <= 0 || mesh.indexCount < 3) continue;
            if (!mesh.hasUv) continue;   // untextured stride-9 block (see the body path above)
            // Same UV as the body path above: the file's u16/4096 unchanged.
            const uint32_t base = static_cast<uint32_t>(out.xyz.size() / 3);
            if (base + static_cast<uint32_t>(mesh.vertexCount) > 0xffffu) {
                continue;
            }
            TrainCarLightPart p;
            p.slot = lightSlot;
            p.bright = trainLightSlotIsBright(lightSlot);
            p.rear = (flags & 0x00000004u) != 0u;
            // record order is (lateral, up, along); renderer order is
            // (along, lateral, up), the same permutation the body takes.
            p.trans[0] = trans[2];
            p.trans[1] = trans[0];
            p.trans[2] = trans[1];
            p.vertexFirst = static_cast<int>(base);
            p.triangleFirst = static_cast<int>(out.triangles.size());
            for (int k = 0; k < 3; ++k) p.cullOff[k] = res.header.boundsF[k];
            p.cullExtent = res.header.boundsF[3];
            const TrainPosLaw law = trainPosLaw(res.header);
            // The block's L as the body parts keep it (decodeTrainCarAmsMesh): scale law.scale / 4096 (a power-of-two division, exact), offset = the ALMS header's boundsF[0..2]; order 8 = the lamps
            // (trainCarAmsPartDrawOrder note: "lamps 8"; the additive objects are drawn after every opaque one anyway). A block without the integers leaves the exact path off for its vertices.
            uint16_t lawId = kTrainNoLaw;
            if (mesh.rawPos.size() == static_cast<size_t>(mesh.vertexCount) * 3) {
                TrainPartLaw pl;
                pl.scale = law.scale / 4096.0f;
                for (int k = 0; k < 3; ++k) pl.off[k] = law.offset[k];
                pl.order = 8;
                out.laws.push_back(pl);
                lawId = static_cast<uint16_t>(out.laws.size() - 1);
            }
            for (int v = 0; v < mesh.vertexCount; ++v) {
                out.xyz.push_back(law.offset[2] + mesh.xyz[3 * v + 2] * law.scale);   // along
                out.xyz.push_back(law.offset[0] + mesh.xyz[3 * v + 0] * law.scale);   // lateral
                out.xyz.push_back(law.offset[1] + mesh.xyz[3 * v + 1] * law.scale);   // up
                out.uv.push_back(mesh.uv[2 * v + 0]);
                out.uv.push_back(mesh.uv[2 * v + 1]);
                for (int k = 0; k < 3; ++k) out.raw.push_back(lawId != kTrainNoLaw ? mesh.rawPos[3 * static_cast<size_t>(v) + k] : static_cast<int16_t>(0));
                out.lawIdx.push_back(lawId);
            }
            // Triangle list, as the body path above.
            for (int t = 0; t + 2 < mesh.indexCount; t += 3) {
                int a = mesh.strip[t], b = mesh.strip[t + 1],
                    c = mesh.strip[t + 2];
                if (a == b || b == c || c == a) continue;
                out.triangles.push_back(static_cast<uint16_t>(base + a));
                out.triangles.push_back(static_cast<uint16_t>(base + b));
                out.triangles.push_back(static_cast<uint16_t>(base + c));
            }
            p.vertexCount = static_cast<int>(out.xyz.size() / 3) - p.vertexFirst;
            p.triangleCount =
                static_cast<int>(out.triangles.size()) - p.triangleFirst;
            if (p.triangleCount >= 3) out.parts.push_back(p);
        }
    }
    return !out.parts.empty();
}

}  // namespace dgf
