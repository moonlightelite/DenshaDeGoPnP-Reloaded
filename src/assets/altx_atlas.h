// altx_atlas.h - the ALTX texture container of the original's .atx files (Data/OptionMenu.atx, Data/DiaThumb.atx, ...): one shared
// BGRA image and a table of child textures (ALTextureChildImp), each a resource id with bounds rectangles inside the image and,
// for flag bit 1, a centre point per rectangle.  Clean-room parser written against the two decompiles of
// ALTextureAtxLoader::Load (0x328240; Ghidra and Binary Ninja agree) and the on-disk files.
//
//   base = the (ALLZ-unwrapped) file
//   base+0x04  u8   descriptor offset mode: 0 = the table entries are absolute offsets, otherwise each entry is the delta from
//                   the previous descriptor (the running sum of the entries; the shipped files use 1)
//   base+0x05  u8   image source flags (bit 1 clear: the image is a plain ALIG stream, ALImageImp::CreateTry on the memory
//                   stream at base + imageOffset; the shipped files hold 0)
//   base+0x06  u16  child descriptor count
//   base+0x08  u32  image offset (the ALIG header)
//   base+0x0c  u16[count]  descriptor offset table
//   descriptor (the child of table entry i; the first one is also the parent texture's own bounds):
//     +0  u32 resource id (ALTextureImp::SetID, the key of ALTextureImp::CreateTry(uint32_t) through the ALShareList)
//     +4  u16 bounds count    +6 u8 flags (bit 0 a name word 0x20 bytes before the descriptor, bit 1 centre points follow the
//                              bounds, bit 2 the min / mag filter setters get 1, else 0)    +7 u8 reserved
//     +8  ALXYWH[count] (x, y, w, h as u16)      then, when flag bit 1: ALPointUM[count] (x, y as s16) at +(count + 1) * 8
// The image is an ALIG BGRA stream (ALImageImp, header "ALIG" ... fourcc "BGRA" at +8, width +0x10, height +0x14, the pixel
// offset +0x1c): uploaded as RGBA (the original's glTexImage2D payload, the sampled hash of OptionMenu.atx is
// s090a524c26019cd7 in the original's GL trace).
#pragma once

#include "allz.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace dgf {

struct AltxBounds {
    uint16_t x = 0, y = 0, w = 0, h = 0;   // ALXYWH
};
struct AltxCenter {
    int16_t x = 0, y = 0;                   // ALPointUM
};
struct AltxChild {
    uint32_t id = 0;                        // descriptor +0
    uint8_t flags = 0;                      // descriptor +6
    std::vector<AltxBounds> bounds;         // descriptor +8
    std::vector<AltxCenter> centers;        // empty unless flag bit 1
    bool linear() const { return (flags & 4) != 0; }   // vtable +0x84 / +0x88 (SetMinFilter / SetMagFilter): 1 when flag bit 2
    // GetCenterX / GetCenterY (0x29a594 family) of pattern `k`: the centre point, 0 without centre points.
    int centerX(size_t k = 0) const { return k < centers.size() ? centers[k].x : 0; }
    int centerY(size_t k = 0) const { return k < centers.size() ? centers[k].y : 0; }
};
struct AltxAtlas {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;              // width * height * 4, true RGBA byte order (the BGRA stream swapped)
    std::vector<AltxChild> children;
    const AltxChild* find(uint32_t id) const {
        for (const auto& c : children)
            if (c.id == id) return &c;
        return nullptr;
    }
};

// Parse an ALTX container (the bytes after any ALLZ wrapper). false when it is not a well-formed ALTX with a BGRA ALIG image.
inline bool parseAltxAtlas(const uint8_t* base, size_t n, AltxAtlas& out) {
    out = AltxAtlas{};
    if (n < 0x10 || std::memcmp(base, "ALTX", 4) != 0) return false;
    const uint8_t mode = base[4];
    uint16_t count = 0;
    uint32_t imageOffset = 0;
    std::memcpy(&count, base + 6, 2);
    std::memcpy(&imageOffset, base + 8, 4);
    if (static_cast<size_t>(0xc) + 2u * count > n) return false;
    // the children (the child loop of ALTextureAtxLoader::Load 0x328240): the descriptor of entry i = base + table[i] (mode 0) or
    // base + the running sum of the table entries up to i
    size_t running = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t entry = 0;
        std::memcpy(&entry, base + 0xc + 2u * i, 2);
        size_t p;
        if (mode == 0) {
            p = entry;
        } else {
            running += entry;
            p = running;
        }
        if (p + 8 > n) return false;
        AltxChild c;
        uint16_t nb = 0;
        std::memcpy(&c.id, base + p, 4);
        std::memcpy(&nb, base + p + 4, 2);
        c.flags = base[p + 6];
        if (p + 8 + 8u * nb > n) return false;
        for (uint32_t b = 0; b < nb; ++b) {
            AltxBounds r;
            std::memcpy(&r.x, base + p + 8 + 8u * b, 2);
            std::memcpy(&r.y, base + p + 8 + 8u * b + 2, 2);
            std::memcpy(&r.w, base + p + 8 + 8u * b + 4, 2);
            std::memcpy(&r.h, base + p + 8 + 8u * b + 6, 2);
            c.bounds.push_back(r);
        }
        if (c.flags & 2) {                       // SetCenterBoundsCopy: the points sit after the bounds, at +(count + 1) * 8
            const size_t q = p + (static_cast<size_t>(nb) + 1) * 8;
            if (q + 4u * nb > n) return false;
            for (uint32_t b = 0; b < nb; ++b) {
                AltxCenter pt;
                std::memcpy(&pt.x, base + q + 4u * b, 2);
                std::memcpy(&pt.y, base + q + 4u * b + 2, 2);
                c.centers.push_back(pt);
            }
        }
        out.children.push_back(std::move(c));
    }
    // the image: ALImageImp::CreateTry on the stream at base + imageOffset (the ALIG BGRA stream)
    if (imageOffset + 0x20 > n || std::memcmp(base + imageOffset, "ALIG", 4) != 0) return false;
    uint32_t fourcc = 0, w = 0, h = 0, pixelOffset = 0;
    std::memcpy(&fourcc, base + imageOffset + 8, 4);
    std::memcpy(&w, base + imageOffset + 0x10, 4);
    std::memcpy(&h, base + imageOffset + 0x14, 4);
    std::memcpy(&pixelOffset, base + imageOffset + 0x1c, 4);
    constexpr uint32_t kBgra = 0x41524742;       // "BGRA"
    if (fourcc != kBgra || w == 0 || h == 0 || w > 8192 || h > 8192) return false;
    const size_t bytes = static_cast<size_t>(w) * h * 4;
    if (imageOffset + static_cast<size_t>(pixelOffset) + bytes > n) return false;
    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.rgba.resize(bytes);
    const uint8_t* src = base + imageOffset + pixelOffset;
    for (size_t k = 0; k < bytes; k += 4) {
        out.rgba[k + 0] = src[k + 2];
        out.rgba[k + 1] = src[k + 1];
        out.rgba[k + 2] = src[k + 0];
        out.rgba[k + 3] = src[k + 3];
    }
    return true;
}

// Load a .atx file (an optional ALLZ wrapper, then the ALTX container).
inline bool loadAltxAtlasFile(const std::string& path, AltxAtlas& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    try {
        if (raw.size() >= 4 && std::memcmp(raw.data(), "ALLZ", 4) == 0) {
            const std::vector<uint8_t> body = allzDecompress(raw.data(), raw.size());
            return parseAltxAtlas(body.data(), body.size(), out);
        }
    } catch (...) {
        return false;
    }
    return parseAltxAtlas(raw.data(), raw.size(), out);
}

}  // namespace dgf
