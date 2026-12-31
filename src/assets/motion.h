// motion.h — Lossless AMT motion-stream directory helpers.
// Spec: BLOCK_J_RENDERING.md AMT motion-resource indirection boundary.
// This is NEW code written against the traced runtime envelope, not decompiled C.

#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

namespace dgf {

// The AMT body stream has a version-dependent header at +0x00. GetMotionHeader
// uses the first count as the prefix length and resolves motion header i from
// the combined uint32 offset table. GetPropName uses the second count to find
// the property-name uint16 table after that same combined table.
struct AmtStreamDirectory {
    uint8_t version = 0;
    uint32_t prefixOffsetCount = 0;       // +0x06: u8 before v3, u16 from v3
    uint32_t motionHeaderCount = 0;       // +0x07 before v3, +0x09 from v3
    uint32_t propertyNameCount = 0;       // +0x08 in both versions
    size_t offsetTable = 0x0c;
    size_t propertyOffsetTable = 0;
    std::vector<uint32_t> offsetTokens;
    std::vector<size_t> motionHeaderOffsets;
    std::vector<uint16_t> propertyNameOffsetTokens;
    std::vector<size_t> propertyNameOffsets;
};

inline size_t amtResolveOffset(size_t dataSize, size_t baseOffset, uint32_t relativeOffset,
                               const char* what) {
    if (relativeOffset > dataSize - baseOffset) {
        throw std::runtime_error(std::string("AMT: ") + what + " out of bounds");
    }
    return baseOffset + static_cast<size_t>(relativeOffset);
}

inline AmtStreamDirectory parseAmtStreamDirectory(const uint8_t* data, size_t dataSize) {
    if (dataSize < 0x0c) throw std::runtime_error("AMT: stream header too small");

    AmtStreamDirectory result;
    result.version = data[4];
    std::memcpy(&result.prefixOffsetCount, data + 6,
                result.version < 3 ? sizeof(uint8_t) : sizeof(uint16_t));
    if (result.version < 3) {
        result.motionHeaderCount = data[7];
    } else {
        result.motionHeaderCount = data[9];
    }
    result.propertyNameCount = data[8];

    const size_t combinedCount = static_cast<size_t>(result.prefixOffsetCount) +
                                  static_cast<size_t>(result.motionHeaderCount);
    if (combinedCount > (dataSize - result.offsetTable) / sizeof(uint32_t)) {
        throw std::runtime_error("AMT: motion offset table out of bounds");
    }
    result.offsetTokens.reserve(combinedCount);
    for (size_t i = 0; i < combinedCount; ++i) {
        uint32_t token;
        std::memcpy(&token, data + result.offsetTable + i * sizeof(token), sizeof(token));
        result.offsetTokens.push_back(token);
    }

    result.propertyOffsetTable = result.offsetTable + combinedCount * sizeof(uint32_t);
    if (result.propertyNameCount >
        (dataSize - result.propertyOffsetTable) / sizeof(uint16_t)) {
        throw std::runtime_error("AMT: property-name offset table out of bounds");
    }
    result.propertyNameOffsetTokens.reserve(result.propertyNameCount);
    for (size_t i = 0; i < result.propertyNameCount; ++i) {
        uint16_t token;
        std::memcpy(&token,
                    data + result.propertyOffsetTable + i * sizeof(token), sizeof(token));
        result.propertyNameOffsetTokens.push_back(token);
    }

    result.motionHeaderOffsets.reserve(result.motionHeaderCount);
    for (size_t i = 0; i < result.motionHeaderCount; ++i) {
        result.motionHeaderOffsets.push_back(amtResolveOffset(
            dataSize, 0, result.offsetTokens[result.prefixOffsetCount + i],
            "motion header"));
    }
    result.propertyNameOffsets.reserve(result.propertyNameCount);
    for (uint16_t token : result.propertyNameOffsetTokens) {
        result.propertyNameOffsets.push_back(amtResolveOffset(
            dataSize, 0, token, "property name"));
    }
    return result;
}

inline uint16_t amtReadU16(const uint8_t* data, size_t dataSize, size_t offset,
                           const char* what);

struct AmtStaticControlDirectory {
    size_t headerOffset = 0;
    uint8_t formatVersion = 0;
    std::vector<uint16_t> relativeTokens;
    std::vector<size_t> blockOffsets;
};

// GetStaticControl* receives a selected control index from its caller. The
// caller therefore supplies the count here; the header does not expose a
// standalone count in the traced helper family.
inline AmtStaticControlDirectory parseAmtStaticControlDirectory(
    const uint8_t* data, size_t dataSize, size_t headerOffset, uint8_t formatVersion,
    size_t controlCount) {
    if (headerOffset > dataSize || dataSize - headerOffset < 8 ||
        controlCount > (dataSize - headerOffset - 8) / 2) {
        throw std::runtime_error("AMT: static-control directory out of bounds");
    }
    AmtStaticControlDirectory result;
    result.headerOffset = headerOffset;
    result.formatVersion = formatVersion;
    result.relativeTokens.reserve(controlCount);
    result.blockOffsets.reserve(controlCount);
    uint64_t cumulative = 0;
    for (size_t index = 0; index < controlCount; ++index) {
        const uint16_t token = amtReadU16(data, dataSize, headerOffset + 8 + index * 2,
                                          "static-control directory token");
        result.relativeTokens.push_back(token);
        if (formatVersion < 2) {
            cumulative = token;
        } else {
            cumulative += token;
        }
        if (cumulative < 0x20 || cumulative - 0x20 > dataSize - headerOffset) {
            throw std::runtime_error("AMT: static-control block offset out of bounds");
        }
        result.blockOffsets.push_back(headerOffset + static_cast<size_t>(cumulative - 0x20));
    }
    return result;
}

// Once a static-control block has been selected, the legacy (<2) envelope is
// independent of the header's version-dependent directory. The first two
// bytes count the value-offset and property-index arrays; the value offsets
// begin at the next even-aligned halfword table and resolve from the block.
struct AmtStaticControlBlock {
    size_t offset = 0;
    uint8_t valueCount = 0;
    uint8_t propertyCount = 0;
    size_t valueOffsetTable = 0;
    std::vector<uint8_t> propertyIndices;
    std::vector<uint16_t> valueOffsetTokens;
    std::vector<size_t> valueOffsets;
};

inline AmtStaticControlBlock parseAmtStaticControlBlock(const uint8_t* data, size_t dataSize,
                                                        size_t blockOffset) {
    if (blockOffset > dataSize || dataSize - blockOffset < 2) {
        throw std::runtime_error("AMT: static-control block header out of bounds");
    }
    AmtStaticControlBlock result;
    result.offset = blockOffset;
    result.valueCount = data[blockOffset];
    result.propertyCount = data[blockOffset + 1];
    const size_t bytePrefix = static_cast<size_t>(result.valueCount) + result.propertyCount;
    const size_t table = blockOffset + 2 + bytePrefix + (bytePrefix & 1u);
    const size_t propertyBytes = result.propertyCount;
    if (table < blockOffset || propertyBytes > dataSize - (blockOffset + 2) ||
        table > dataSize || static_cast<size_t>(result.valueCount) >
                                (dataSize - table) / sizeof(uint16_t)) {
        throw std::runtime_error("AMT: static-control arrays out of bounds");
    }
    result.valueOffsetTable = table;
    result.propertyIndices.assign(data + blockOffset + 2,
                                  data + blockOffset + 2 + propertyBytes);
    result.propertyIndices.shrink_to_fit();
    result.valueOffsetTokens.reserve(result.valueCount);
    result.valueOffsets.reserve(result.valueCount);
    for (size_t index = 0; index < result.valueCount; ++index) {
        const uint16_t token = amtReadU16(data, dataSize,
                                          table + index * sizeof(uint16_t),
                                          "static-control value offset");
        result.valueOffsetTokens.push_back(token);
        const size_t resolved = blockOffset + static_cast<size_t>(token & 0xfffeu);
        if (resolved < blockOffset || resolved > dataSize) {
            throw std::runtime_error("AMT: static-control value out of bounds");
        }
        result.valueOffsets.push_back(resolved);
    }
    return result;
}

inline std::string parseAmtPropertyName(const uint8_t* data, size_t dataSize,
                                        size_t offset) {
    if (offset >= dataSize) throw std::runtime_error("AMT: property name out of bounds");
    const char* begin = reinterpret_cast<const char*>(data + offset);
    const void* end = std::memchr(begin, '\0', dataSize - offset);
    if (end == nullptr) throw std::runtime_error("AMT: unterminated property name");
    return std::string(begin, static_cast<const char*>(end));
}

inline uint16_t amtReadU16(const uint8_t* data, size_t dataSize, size_t offset,
                           const char* what) {
    if (offset > dataSize || dataSize - offset < sizeof(uint16_t)) {
        throw std::runtime_error(std::string("AMT: ") + what + " out of bounds");
    }
    uint16_t value;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

// Runtime AMT property descriptors are 0x14-byte records allocated by Init;
// they are not an on-disk fixed channel format. The raw image is retained so
// the three bytes not yet assigned a consumer role remain lossless.
struct AmtRuntimePropertyDescriptor {
    size_t offset = 0;
    std::array<uint8_t, 0x14> raw{};
    uint32_t motionDataBase = 0;       // +0x00
    uint32_t interpolationCallback = 0;  // +0x04
    uint32_t propertySet = 0;           // +0x08
    uint32_t property = 0;              // +0x0c
    uint8_t unknown10 = 0;
    uint8_t unknown11 = 0;
    uint8_t aliasMatching = 0;          // +0x12
    uint8_t unknown13 = 0;
};

inline AmtRuntimePropertyDescriptor parseAmtRuntimePropertyDescriptor(
    const uint8_t* data, size_t dataSize, size_t offset) {
    if (offset > dataSize || dataSize - offset < 0x14) {
        throw std::runtime_error("AMT: runtime property descriptor out of bounds");
    }
    AmtRuntimePropertyDescriptor result;
    result.offset = offset;
    std::memcpy(result.raw.data(), data + offset, result.raw.size());
    std::memcpy(&result.motionDataBase, result.raw.data() + 0x00, sizeof(uint32_t));
    std::memcpy(&result.interpolationCallback, result.raw.data() + 0x04, sizeof(uint32_t));
    std::memcpy(&result.propertySet, result.raw.data() + 0x08, sizeof(uint32_t));
    std::memcpy(&result.property, result.raw.data() + 0x0c, sizeof(uint32_t));
    result.unknown10 = result.raw[0x10];
    result.unknown11 = result.raw[0x11];
    result.aliasMatching = result.raw[0x12];
    result.unknown13 = result.raw[0x13];
    return result;
}

// StringMotionFunc keeps its cursor on the value-offset halfword of each
// {threshold, value_offset} pair. The record count is supplied by the
// surrounding property-data envelope; this stream has no independently read
// sentinel in the callback itself.
struct AmtStringMotionRecord {
    size_t offset = 0;
    uint16_t threshold = 0;
    uint16_t valueOffsetHalfwords = 0;
    size_t valueOffset = 0;
};

struct AmtStringMotionTrack {
    std::vector<AmtStringMotionRecord> records;
};

inline AmtStringMotionTrack parseAmtStringMotionTrack(const uint8_t* data, size_t dataSize,
                                                      size_t recordCount) {
    if (recordCount > dataSize / 4) {
        throw std::runtime_error("AMT: string-motion record table out of bounds");
    }
    AmtStringMotionTrack result;
    result.records.reserve(recordCount);
    for (size_t index = 0; index < recordCount; ++index) {
        const size_t offset = index * 4;
        const uint16_t threshold = amtReadU16(data, dataSize, offset, "string threshold");
        const uint16_t valueOffsetHalfwords =
            amtReadU16(data, dataSize, offset + 2, "string value offset");
        const size_t valueOffset = offset + static_cast<size_t>(valueOffsetHalfwords) * 2;
        if (valueOffset < offset || valueOffset >= dataSize) {
            throw std::runtime_error("AMT: string-motion value out of bounds");
        }
        if (!result.records.empty() && threshold < result.records.back().threshold) {
            throw std::runtime_error("AMT: string-motion thresholds are not ordered");
        }
        result.records.push_back({offset, threshold, valueOffsetHalfwords, valueOffset});
    }
    return result;
}

// Ordinary property motion records place the threshold immediately before an
// even-sized value payload. PropMotionFunc keeps its cursor on the payload;
// the record count and property value size come from the surrounding runtime
// descriptor/property class.
struct AmtPropertyKeyframe {
    size_t offset = 0;
    uint16_t threshold = 0;
    size_t valueOffset = 0;
    std::vector<uint8_t> valueBytes;
};

struct AmtPropertyKeyframeTrack {
    size_t valueSize = 0;
    size_t paddedValueSize = 0;
    size_t recordStride = 0;
    std::vector<AmtPropertyKeyframe> records;
};

inline AmtPropertyKeyframeTrack parseAmtPropertyKeyframes(const uint8_t* data, size_t dataSize,
                                                           size_t valueSize, size_t recordCount) {
    const size_t paddedValueSize = (valueSize + 1u) & ~size_t(1u);
    if (valueSize > dataSize || paddedValueSize < valueSize ||
        recordCount > (dataSize - valueSize) / (paddedValueSize + 2)) {
        throw std::runtime_error("AMT: property keyframe table out of bounds");
    }
    AmtPropertyKeyframeTrack result;
    result.valueSize = valueSize;
    result.paddedValueSize = paddedValueSize;
    result.recordStride = paddedValueSize + 2;
    result.records.reserve(recordCount);
    for (size_t index = 0; index < recordCount; ++index) {
        const size_t offset = index * result.recordStride;
        const size_t valueOffset = offset + 2;
        const uint16_t threshold = amtReadU16(data, dataSize, offset, "property keyframe threshold");
        if (!result.records.empty() && threshold < result.records.back().threshold) {
            throw std::runtime_error("AMT: property keyframe thresholds are not ordered");
        }
        AmtPropertyKeyframe record;
        record.offset = offset;
        record.threshold = threshold;
        record.valueOffset = valueOffset;
        record.valueBytes.assign(data + valueOffset, data + valueOffset + paddedValueSize);
        result.records.push_back(std::move(record));
    }
    return result;
}

// Marker records are a separate fixed-width stream from NoteTrack. Runtime
// time comparisons use threshold * 0x1000. The dispatch classification below
// mirrors the current ELF's Tick handler; it names the observed callback path,
// not an authored semantic meaning for the marker ID.
enum class AmtMarkerDispatchKind : uint8_t {
    Normal,
    SetNode,       // exact marker ID 0xff40
    JumpMarker,    // (marker ID & 0xfff0) == 0xff80
};

struct AmtMarkerRecord {
    size_t offset = 0;
    uint16_t threshold = 0;
    uint16_t markerId = 0;

    AmtMarkerDispatchKind dispatchKind() const {
        if (markerId == 0xff40u) return AmtMarkerDispatchKind::SetNode;
        if ((markerId & 0xfff0u) == 0xff80u) {
            return AmtMarkerDispatchKind::JumpMarker;
        }
        return AmtMarkerDispatchKind::Normal;
    }
};

struct AmtMarkerTable {
    std::vector<AmtMarkerRecord> records;
    size_t terminatorOffset = 0;
};

inline AmtMarkerTable parseAmtMarkerTable(const uint8_t* data, size_t dataSize) {
    AmtMarkerTable result;
    size_t cursor = 0;
    while (true) {
        const size_t recordOffset = cursor;
        const uint16_t threshold = amtReadU16(data, dataSize, cursor, "marker threshold");
        if (threshold == 0xffff) {
            result.terminatorOffset = cursor;
            break;
        }
        const uint16_t markerId = amtReadU16(data, dataSize, cursor + 2, "marker ID");
        result.records.push_back({recordOffset, threshold, markerId});
        cursor += 4;
    }
    return result;
}

// NoteTrack records have a fixed-width threshold directory followed by
// record-relative halfword areas.  The payload itself is definition-driven;
// these types expose the runtime dispatch envelope while preserving each
// payload byte-for-byte.
struct AmtNotePayload {
    size_t offset = 0;
    size_t size = 0;
    int16_t leadingValue = 0;
    int16_t dispatchOffsetHalfwords = 0;  // payload + 2
    uint16_t callbackCount = 0;
    std::vector<int16_t> callbackOffsets;
    std::vector<size_t> callbackPayloadOffsets;
    std::vector<uint8_t> raw;
};

struct AmtNoteRecord {
    size_t offset = 0;
    uint16_t threshold = 0;
    uint16_t countAreaOffsetHalfwords = 0;
    uint16_t noteCount = 0;
    std::vector<uint16_t> payloadOffsets;
    std::vector<AmtNotePayload> payloads;
};

struct AmtNoteTrack {
    std::vector<AmtNoteRecord> records;
    size_t terminatorOffset = 0;
};

inline size_t amtResolveHalfwordOffset(size_t dataSize, size_t baseOffset,
                                       int16_t relativeHalfwords, const char* what) {
    const int64_t byteDelta = static_cast<int64_t>(relativeHalfwords) * 2;
    const int64_t absolute = static_cast<int64_t>(baseOffset) + byteDelta;
    if (absolute < 0 || static_cast<uint64_t>(absolute) > dataSize) {
        throw std::runtime_error(std::string("AMT: ") + what + " out of bounds");
    }
    return static_cast<size_t>(absolute);
}

inline AmtNoteTrack parseAmtNoteTrack(const uint8_t* data, size_t dataSize) {
    AmtNoteTrack result;
    size_t cursor = 0;
    while (true) {
        const size_t recordOffset = cursor;
        const uint16_t threshold = amtReadU16(data, dataSize, cursor, "note threshold");
        if (threshold == 0xffff) {
            result.terminatorOffset = cursor;
            break;
        }
        if (cursor > dataSize - 4) {
            throw std::runtime_error("AMT: note directory pair out of bounds");
        }
        AmtNoteRecord record;
        record.offset = recordOffset;
        record.threshold = threshold;
        record.countAreaOffsetHalfwords =
            amtReadU16(data, dataSize, cursor + 2, "note count-area offset");
        result.records.push_back(record);
        cursor += 4;
    }

    for (size_t recordIndex = 0; recordIndex < result.records.size(); ++recordIndex) {
        AmtNoteRecord& record = result.records[recordIndex];
        const size_t countArea = record.offset +
                                 static_cast<size_t>(record.countAreaOffsetHalfwords) * 2;
        if (countArea < record.offset || countArea > dataSize - 2) {
            throw std::runtime_error("AMT: note count area out of bounds");
        }
        record.noteCount = amtReadU16(data, dataSize, countArea, "note count");
        const size_t offsetBytes = static_cast<size_t>(record.noteCount + 1) * 2;
        if (offsetBytes > dataSize - countArea) {
            throw std::runtime_error("AMT: note payload-offset area out of bounds");
        }
        record.payloadOffsets.reserve(record.noteCount);
        for (size_t noteIndex = 0; noteIndex < record.noteCount; ++noteIndex) {
            const uint16_t relative = amtReadU16(
                data, dataSize, countArea + 2 + noteIndex * 2, "note payload offset");
            const size_t payloadOffset = countArea + static_cast<size_t>(relative) * 2;
            if (payloadOffset < countArea || payloadOffset > dataSize) {
                throw std::runtime_error("AMT: note payload out of bounds");
            }
            if (!record.payloadOffsets.empty() && payloadOffset < record.payloadOffsets.back()) {
                throw std::runtime_error("AMT: note payload offsets are not ordered");
            }
            record.payloadOffsets.push_back(payloadOffset);
        }

        size_t recordEnd = dataSize;
        if (recordIndex + 1 < result.records.size()) {
            const AmtNoteRecord& next = result.records[recordIndex + 1];
            recordEnd = next.offset + static_cast<size_t>(next.countAreaOffsetHalfwords) * 2;
            if (recordEnd < countArea || recordEnd > dataSize) {
                throw std::runtime_error("AMT: note record boundary out of bounds");
            }
        }
        for (size_t noteIndex = 0; noteIndex < record.payloadOffsets.size(); ++noteIndex) {
            const size_t payloadOffset = record.payloadOffsets[noteIndex];
            const size_t payloadEnd = noteIndex + 1 < record.payloadOffsets.size()
                                          ? record.payloadOffsets[noteIndex + 1]
                                          : recordEnd;
            if (payloadOffset > payloadEnd || payloadEnd > dataSize) {
                throw std::runtime_error("AMT: note payload boundary out of bounds");
            }
            AmtNotePayload payload;
            payload.offset = payloadOffset;
            payload.size = payloadEnd - payloadOffset;
            payload.raw.assign(data + payloadOffset, data + payloadEnd);
            if (payload.size < 4) {
                throw std::runtime_error("AMT: note payload header too small");
            }
            payload.leadingValue = static_cast<int16_t>(amtReadU16(
                data, dataSize, payloadOffset, "note leading value"));
            payload.dispatchOffsetHalfwords = static_cast<int16_t>(amtReadU16(
                data, dataSize, payloadOffset + 2, "note dispatch offset"));
            const size_t dispatch = amtResolveHalfwordOffset(
                dataSize, payloadOffset, payload.dispatchOffsetHalfwords, "note dispatch table");
            if (dispatch > payloadEnd || payloadEnd - dispatch < 2) {
                throw std::runtime_error("AMT: note dispatch table out of payload");
            }
            payload.callbackCount = amtReadU16(data, dataSize, dispatch, "note callback count");
            const size_t callbackBytes = static_cast<size_t>(payload.callbackCount + 1) * 2;
            if (callbackBytes > payloadEnd - dispatch) {
                throw std::runtime_error("AMT: note callback table out of payload");
            }
            payload.callbackOffsets.reserve(payload.callbackCount);
            payload.callbackPayloadOffsets.reserve(payload.callbackCount);
            for (size_t callbackIndex = 0; callbackIndex < payload.callbackCount;
                 ++callbackIndex) {
                const int16_t relative = static_cast<int16_t>(amtReadU16(
                    data, dataSize, dispatch + 2 + callbackIndex * 2, "note callback offset"));
                const size_t callbackPayload = amtResolveHalfwordOffset(
                    dataSize, dispatch, relative, "note callback payload");
                if (callbackPayload < payloadOffset || callbackPayload >= payloadEnd) {
                    throw std::runtime_error("AMT: note callback payload out of payload");
                }
                payload.callbackOffsets.push_back(relative);
                payload.callbackPayloadOffsets.push_back(callbackPayload);
            }
            record.payloads.push_back(std::move(payload));
        }
    }
    return result;
}

}  // namespace dgf
