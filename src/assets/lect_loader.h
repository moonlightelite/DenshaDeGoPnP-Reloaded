// lect_loader.h — G11: the shipped 2D lecture-screen archive.
// Source: Data/cddata/2d/lect_mem.dat — ALLZ -> DAT with 20 objects.
//
// Each object is a texclut-family 2D plane (same {B,G,R,0x80-alpha}
// convention as the siganim CLUTs):
//
//   bytes  0-15   fixed 16-byte tag header:
//                    u16 type     0x1313 (indexed screen page) / 0x1414
//                    u16 width    nominal plane width in pixels
//                    u16 height   nominal plane height in pixels
//                    u16 texFmt   0x3920 observed (texclut format family)
//                    u16 clutCnt  0x0100 = 256 entries
//                    u16 clutRow2 0x0010 observed
//                    u16 word6    0x0010 observed
//                    u16 word7    0x3900 observed
//   16..16+4*cnt  CLUT rows {u8 B, G, R, 0x80-alpha} (BGR set reversed
//                  into RGBA by the decoder)
//   remainder     the 8-bit index plane, width-strided, height rows, a
//                 trailing pad of up to 16 bytes tolerated
//
// The archive: 8 x 0x1313 pages (184 x 155 px, the how-to screen) + 11
// 0x1414 pieces (2 x 52-stride, 9 x 96-stride) + 1 tiny 32-stride page
// whose 752-byte object carries no full 256-entry CLUT (data-truncated
// single) — the decoder rejects objects that cannot satisfy the
// index-plane by stride, so the corpus yields 19 drawable pages.
//
// This is clean-room code written against the shipped files.

#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>
#include "allz.h"
#include "dat_loader.h"

namespace dgf {

struct LectPage {
    uint16_t type = 0;    // 0x1313 / 0x1414 tag
    int      width = 0;   // nominal stride in pixels (header)
    int      height = 0;  // nominal height in pixels (header)
    std::vector<uint32_t> rgba;  // clut-expanded plane, width x rows
    int rows = 0;         // actual rows decoded (plane bytes / stride)
    // Source is an ALIG "BGRA" image (SetImageMain's fallback class). The
    // GL upload then depends on ALTextureImp::ConvTextureUse16 at upload
    // time: set -> RGBA/UNSIGNED_SHORT_4_4_4_4, clear -> RGBA/UNSIGNED_BYTE.
    bool bgraFallback = false;
    uint64_t setId = 0;   // one id per pixel set (nextLectSetId); 0 = never set
};

// The upload identity of a pixel set. Every writer of `rgba` takes a new id, so a repeated set is a new upload. This
// follows the original's rule: ALTextureImpGLES::SetImageMain (0x38a1c4) runs GenTextures, Bind, 4x TexParameteri and
// TexImage2D on each call, and a draw only binds the texture (ALTextureImpGLES::Use 0x389d94).
inline uint64_t nextLectSetId() {
    static std::atomic<uint64_t> next{0};
    return ++next;
}

// Decode one lect object (already sliced out of the DAT container).
// Returns false for header/CLUT/size violations; pads < 16 trailing
// bytes of the index plane are tolerated (archive arithmetics).
inline bool decodeLectPage(const uint8_t* data, size_t size, LectPage& out) {
    if (size < 16 + 4) return false;
    uint16_t type, width, height;
    std::memcpy(&type, data, 2);
    std::memcpy(&width, data + 2, 2);
    std::memcpy(&height, data + 4, 2);
    if (type != 0x1313 && type != 0x1414) return false;
    if (width == 0) return false;
    // CLUT width is type-specific, pinned to the shipped archive:
    // 0x1313 full-color pages carry 256 x 4B; 0x1414 small pieces 16 x 4B.
    const size_t clutBytes = (type == 0x1313) ? 1024 : 64;
    if (16 + clutBytes > size) return false;
    // CLUT rows {R, G, B, 0x80-alpha} (the ORIG's texclut planes: verified
    // against the shipped art — the lecture girl's blue uniform / brown hair
    // and the title logo's red decode only as R,G,B; the siganim CLUT
    // family's {B,G,R} order does not apply here).
    const size_t clutCnt = clutBytes / 4;
    const uint8_t* clut = data + 16;
    std::vector<uint32_t> pal(clutCnt);
    for (size_t i = 0; i < clutCnt; ++i) {
        const uint32_t a = clut[i * 4 + 3];
        const uint32_t r = clut[i * 4 + 0];
        const uint32_t g = clut[i * 4 + 1];
        const uint32_t b = clut[i * 4 + 2];
        pal[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
    const uint8_t* plane = data + 16 + clutBytes;
    const size_t planeBytes = size - 16 - clutBytes;
    // The 0x1414 pieces are 4-bit (T4): 16 CLUT entries, two texels per
    // byte, the low nibble = the even texel (the PS2 T4 order). The plane
    // byte stride = width/2; the texel stride = width. The 0x1313 pages are
    // 8-bit (256 entries, one texel per byte). (The 8-bit read of a T4
    // plane interleaved two texels into one scrambled pixel — the "two
    // poses" the girl sheets rendered as; the real art is one 192x232
    // close-up.)
    const bool t4 = (type == 0x1414);
    const size_t byteStride = t4 ? width / 2 : width;
    if (planeBytes < byteStride) return false;
    size_t rows = planeBytes / byteStride;     // floor; the pad ignored
    if (rows == 0) return false;
    out.type = type;
    out.width = width;
    out.height = height;
    out.rgba.resize(width * rows);
    for (size_t r = 0; r < rows; ++r) {
        for (size_t c = 0; c < width; ++c) {
            const uint8_t idx = t4
                ? static_cast<uint8_t>((plane[r * byteStride + c / 2] >>
                                        ((c % 2) * 4)) & 0xf)
                : plane[r * byteStride + c];
            out.rgba[r * width + c] = pal[idx % clutCnt];
        }
    }
    out.rows = static_cast<int>(rows);
    out.setId = nextLectSetId();
    return true;
}

// Decode the whole lect_mem archive (raw ALLZ bytes) into its pages.
// Objects that fail the shape gate are skipped (none among the shipped 20).
inline size_t decodeLectMem(const uint8_t* raw, size_t rawSize,
                            std::vector<LectPage>& out) {
    out.clear();
    auto body = allzDecompress(raw, rawSize);
    auto dt = parseDat(body.data(), body.size());
    for (uint32_t i = 0; i < dt.entryCount; ++i) {
        auto d = dt.getEntryData(i);
        LectPage p;
        if (decodeLectPage(d.data(), d.size(), p)) {
            out.push_back(std::move(p));
        }
    }
    return out.size();
}

}  // namespace dgf
