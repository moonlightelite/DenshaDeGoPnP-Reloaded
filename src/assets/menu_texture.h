#pragma once

#include "lect_loader.h"
#include "texture_mesh.h"
#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace dgf {
// Menu TXMs share the renderer's packed-page storage, not lecture decoding.
inline bool decodeMenuTexture(const uint8_t* data, size_t size, LectPage& out) {
    if (!data || size < 16) return false;
    const auto header = parseTxmHeader(data, size);
    // Direct-color (0x0000) menu photo: raw 32bpp {R,G,B,A} plane from +16,
    // no CLUT (clutMemoryFormat 0xff, clutWidth/clutHeight zero). These are
    // the line/train photos the MMenu row thumbnails + line-menu backdrops
    // reference (US-pack slots 361-368, 634-638, 655-670, 703-705).
    if (header.imageMemoryFormat == 0x00 && header.textureFormat == 0x00) {
        const int w = header.imageWidth;
        const int h = header.imageHeight;
        if (w <= 0 || h <= 0 || header.clutWidth != 0 ||
            header.clutHeight != 0 ||
            size != 16ull + static_cast<size_t>(w) * h * 4ull) return false;
        LectPage decoded;
        decoded.type = 0x3030;
        decoded.width = w;
        decoded.height = decoded.rows = h;
        decoded.rgba.resize(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < decoded.rgba.size(); ++i) {
            const uint8_t* p = data + 16 + i * 4;
            // The alpha plane is a uniform 0x80 placeholder, not a mask:
            // the original renders these photos opaque.
            decoded.rgba[i] = 0xFF000000u | (uint32_t(p[0]) << 16) |
                              (uint32_t(p[1]) << 8) | p[2];
        }
        decoded.setId = nextLectSetId();
        out = std::move(decoded);
        return true;
    }
    const bool indexed4 = header.imageMemoryFormat == 0x14 && header.textureFormat == 0x14;
    const bool indexed8 = header.imageMemoryFormat == 0x13 && header.textureFormat == 0x13;
    if ((!indexed4 && !indexed8) || header.clutMemoryFormat != 0) return false;
    const size_t colors = indexed4 ? 16 : 256;
    if (header.clutWidth <= 0 || header.clutHeight <= 0 ||
        static_cast<size_t>(header.clutWidth) * header.clutHeight != colors ||
        size < 16 + colors * 4) return false;
    // CreateALTexture (0x197a2c), ordinary indexed menu path (RF_FLAG=0,
    // no special transparent-index-2 override): palette
    // channels are RGBA, alpha is min(2*a,255), and T8 swaps CLUT bits 3/4.
    // Keep the source archive untouched; the shared decoder takes linear RGBA.
    std::vector<uint8_t> linear(data, data + size);
    for (size_t i = 0; i < colors; ++i) {
        const size_t dest = indexed8
            ? ((i & ~size_t(0x18)) | ((i & 8) << 1) | ((i & 16) >> 1)) : i;
        std::memcpy(linear.data() + 16 + dest * 4, data + 16 + i * 4, 3);
        linear[16 + dest * 4 + 3] = static_cast<uint8_t>(
            std::min(255u, unsigned(data[16 + i * 4 + 3]) * 2u));
    }
    try {
        auto [width, height, rgba] = decodeTxmToRgba(linear.data(), linear.size());
        LectPage decoded;
        decoded.type = indexed4 ? 0x1414 : 0x1313;
        decoded.width = width;
        decoded.height = decoded.rows = height;
        decoded.rgba.resize(static_cast<size_t>(width) * height);
        for (size_t i = 0; i < decoded.rgba.size(); ++i) {
            decoded.rgba[i] = (uint32_t(rgba[i * 4 + 3]) << 24) |
                             (uint32_t(rgba[i * 4]) << 16) |
                             (uint32_t(rgba[i * 4 + 1]) << 8) | rgba[i * 4 + 2];
        }
        decoded.setId = nextLectSetId();
        out = std::move(decoded);
        return true;
    } catch (const std::runtime_error&) {
        return false;
    }
}

// Keep DAT slots intact: menu layouts address archive entries by index.
// Both menu packs use TXM pixels; invalid image slots remain empty for aliases.
inline std::vector<LectPage> decodeMenuTextureArchive(const uint8_t* data, size_t size) {
    auto body = allzDecompress(data, size);
    auto archive = parseDat(body.data(), body.size());
    std::vector<LectPage> pages(archive.entryCount);
    for (uint32_t i = 0; i < archive.entryCount; ++i) {
        const auto bytes = archive.getEntryData(i);
        decodeMenuTexture(bytes.data(), bytes.size(), pages[i]);
    }
    return pages;
}
}
