// allz.h — ALLZ LZ77/LZSS decompressor (clean-room reimplementation).
// Spec: BLOCK_G_PROGRESSION.md G5, spec/structs/dgf_file_format_structs.h (DGF_ALLZ_Header).
// Algorithm: reverse-engineered from ALLzDecoder::Decode (0x3c0320) and verified against
// real game data (areapac00.dat, tokaido_n/map.dat, taikou/tlist08_0.dat, etc.).
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "../gamelogic/core_types.h"
#include <cstdint>
#include <cstring>
#include <vector>
#include <stdexcept>

namespace dgf {

static constexpr uint32_t kAllzMagic = 0x5A4C4C41;  // "ALLZ" little-endian

// ── ALLZ header check (matches ALLzDecoder::HeaderCheck at 0x3c0304) ──
// Returns uncompressed_size if header is valid, -1 otherwise.
inline int32_t allzHeaderCheck(const uint8_t* data, size_t dataSize, size_t headerOff = 0) {
    if (headerOff + 12 > dataSize) return -1;
    uint32_t magic;
    std::memcpy(&magic, data + headerOff, 4);
    if (magic != kAllzMagic) return -1;
    uint8_t version = data[headerOff + 4];
    if (version >= 2) return -1;
    uint32_t uncompressedSize;
    std::memcpy(&uncompressedSize, data + headerOff + 8, 4);
    return static_cast<int32_t>(uncompressedSize);
}

// ── ALLZ decompression (matches tools_allz_decode_prototype.py) ──
// Returns the decompressed data (exactly uncompressed_size bytes).
// Throws std::runtime_error on bad magic, unsupported version, or bad back-reference.
inline std::vector<uint8_t> allzDecompress(const uint8_t* data, size_t dataSize, size_t headerOff = 0) {
    if (headerOff + 12 > dataSize) {
        throw std::runtime_error("ALLZ: header out of bounds");
    }

    uint32_t magic;
    std::memcpy(&magic, data + headerOff, 4);
    if (magic != kAllzMagic) {
        throw std::runtime_error("ALLZ: bad magic");
    }

    uint8_t version = data[headerOff + 4];
    if (version >= 2) {
        throw std::runtime_error("ALLZ: unsupported version");
    }
    uint8_t b_len = data[headerOff + 5];
    uint8_t b_dist = data[headerOff + 6];
    uint8_t b_lit = data[headerOff + 7];
    uint32_t uncompressedSize;
    std::memcpy(&uncompressedSize, data + headerOff + 8, 4);

    // Bit reader state: LSB-first, byte-at-a-time refill.
    // Matches ALLzDecoder::Decode's bit reader exactly.
    uint32_t buf = 0;
    int cnt = 0;
    size_t pos;

    if (version == 0) {
        // Version 0: bitstream starts at headerOff + 0xD,
        // with byte[0xC] >> 1 preloaded as initial bits (7 bits in buffer).
        pos = headerOff + 0xD;
        buf = data[headerOff + 0xC] >> 1;
        cnt = 7;
    } else {
        // Version 1: bitstream starts at headerOff + 0xC, fresh.
        pos = headerOff + 0xC;
        buf = 0;
        cnt = 0;
    }

    struct BitReader {
        const uint8_t* data;
        size_t pos;
        uint32_t buf;
        int cnt;

        uint32_t read_varint(uint8_t base_bits) {
            int width = base_bits;
            while (true) {
                if (cnt == 0) {
                    buf |= data[pos];
                    pos++;
                    cnt = 7;
                } else {
                    cnt--;
                }
                uint32_t bit = buf & 1;
                buf >>= 1;
                if (bit == 0) break;
                width++;
            }
            while (cnt < width) {
                buf |= data[pos] << cnt;
                pos++;
                cnt += 8;
            }
            uint32_t value = buf & ((1u << width) - 1);
            buf >>= width;
            cnt -= width;
            if (width > base_bits) {
                value += ((1u << (width - base_bits)) - 1) << base_bits;
            }
            return value;
        }

        uint32_t read_bit() {
            if (cnt == 0) {
                buf |= data[pos];
                pos++;
                cnt = 7;
            } else {
                cnt--;
            }
            uint32_t bit = buf & 1;
            buf >>= 1;
            return bit;
        }
    };

    BitReader br{data, pos, buf, cnt};

    std::vector<uint8_t> dest;
    dest.reserve(uncompressedSize);

    // Initial literal run: lit_len = varint(b_lit) + 1, copy raw bytes from compressed input.
    uint32_t litLen = br.read_varint(b_lit) + 1;
    for (uint32_t i = 0; i < litLen && dest.size() < uncompressedSize; ++i) {
        dest.push_back(data[br.pos + i]);
    }
    br.pos += litLen;

    // Main decompression loop
    while (dest.size() < uncompressedSize) {
        // distance = varint(b_dist) + 1
        uint32_t distance = br.read_varint(b_dist) + 1;

        // length = varint(b_len) + 3
        uint32_t length = br.read_varint(b_len) + 3;

        // Copy length bytes from dest[dest_len - distance] (self-overlapping allowed)
        if (distance > dest.size()) {
            throw std::runtime_error("ALLZ: bad back-reference");
        }
        size_t start = dest.size() - distance;
        for (uint32_t i = 0; i < length && dest.size() < uncompressedSize; ++i) {
            dest.push_back(dest[start + i]);
        }

        if (dest.size() >= uncompressedSize) break;

        // Read consecutive-match bit
        uint32_t consecutive = br.read_bit();
        if (!consecutive) {
            // Read literal run: lit_len = varint(b_lit) + 1, copy raw bytes
            uint32_t litLen2 = br.read_varint(b_lit) + 1;
            for (uint32_t i = 0; i < litLen2 && dest.size() < uncompressedSize; ++i) {
                dest.push_back(data[br.pos + i]);
            }
            br.pos += litLen2;
        }
    }

    if (dest.size() > uncompressedSize) {
        dest.resize(uncompressedSize);
    }

    return dest;
}

}  // namespace dgf
