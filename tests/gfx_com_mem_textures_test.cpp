// tests/gfx_com_mem_textures_test.cpp — the com_mem renderer bridge:
// the loader (the real data) -> comMemRegisterTextures (decodeTxmToRgba
// per blob) -> the upload seam -> the registry; the dims locked on the
// real entry 0 (the 264x26 prompt strip).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/com_mem_textures.h"
#include "data_dir.h"

#include <array>
#include <cstring>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf;
using namespace dgf::gfx;

static std::vector<std::tuple<int, int, size_t>> g_uploads;  // w, h, bytes
static std::vector<std::vector<uint8_t>> g_payload40;   // the 40x40 uploads: entry 15 (PSM_T8, the 'Cr' coin page) and entry 18 (PSM_T4, the coin)
static uintptr_t FakeUpload(const uint8_t* rgba, int w, int h) {
    if (w == 40 && h == 40) g_payload40.emplace_back(rgba, rgba + (size_t)w * h * 4);
    g_uploads.push_back({w, h, (size_t)w * h * 4});
    return 0x5000 + g_uploads.size();  // the fake handle
}

int main() {
    static GameState gs;
    nativeGameSession() = &gs;
    setComMemRoot(dgf_test::dataDir());
    readCommonTexture();
    Check(gs.comMem != nullptr && !g_comMem.blobs.empty(),
          "the loader: the package loaded (the Data root)");

    s_comMemUpload = FakeUpload;   // the direct path: the bound BEFORE
    const size_t registered = comMemRegisterTextures();
    Check(registered == 106, "the direct path: all 106 uploaded at the registration");
    Check(registered > 0, "the bridge: textures registered");
    Check(registered == 106,
          "the bridge: ALL 106 blobs registered (no silent skips)");
    Check(comMemTexRegistry().size() == 106,
          "the bridge: the registry size = 106");

    // RGBA 4444 class: every com_mem page the original uploads is 4444, the PSM_T8 entry 15 as well (mseq_texcmp.py against the original's upload a878cfcb: the decode with every channel cut to 4 bits
    // and expanded x 17 equals it texel for texel): all channels of the 40x40 pages are multiples of 17.
    {
        Check(g_payload40.size() >= 2, "the 40x40 pages (entries 15 and 18) were uploaded");
        for (const auto& pl : g_payload40) {
            bool all17 = true;
            for (uint8_t v : pl) if (v % 17 != 0) { all17 = false; break; }
            Check(all17, "a 40x40 com_mem page is RGBA 4444 (every channel a multiple of 17), the T8 entry included");
        }
    }
    // The entry 0: the 264x26 prompt strip (the decodeTxmToRgba decode).
    const uint8_t* blob0 = static_cast<const uint8_t*>(g_comMem.blobs[0]);
    auto [w0, h0, rgba0] = decodeTxmToRgba(blob0, 0xdc0);
    Check(w0 == 264 && h0 == 26, "the entry 0: the 264x26 dims");
    Check(rgba0.size() == (size_t)264 * 26 * 4, "the entry 0: the RGBA size");
    // The CLUT addressing lock: the decoded pixels' colors must appear in
    // the blob's own CLUT (the palette expansion correctness), with at
    // least 4 distinct colors used (the addressing live, not vacuous).
    {
        // The CLUT: 16 entries at blob+16 (the 4-byte RGBA).
        std::vector<std::array<uint8_t, 4>> clut(16);
        for (int i = 0; i < 16; ++i)
            std::memcpy(clut[i].data(), blob0 + 16 + i * 4, 4);
        std::vector<std::array<uint8_t, 3>> used;
        for (size_t i = 0; i + 4 <= rgba0.size(); i += 4) {
            if (rgba0[i + 3] == 0) continue;   // the transparent
            std::array<uint8_t, 3> c{rgba0[i], rgba0[i + 1], rgba0[i + 2]};
            bool inClut = false;
            for (const auto& e : clut)
                if (e[0] == c[0] && e[1] == c[1] && e[2] == c[2]) { inClut = true; break; }
            Check(inClut, "the entry 0: every pixel color from the CLUT");
            bool seen = false;
            for (const auto& u : used)
                if (u == c) { seen = true; break; }
            if (!seen) used.push_back(c);
        }
        Check(used.size() >= 4,
              "the entry 0: at least 4 distinct CLUT colors used");
    }
    uint32_t nonZero = 0;
    for (size_t i = 0; i + 4 <= rgba0.size(); i += 4)
        if (rgba0[i] | rgba0[i + 1] | rgba0[i + 2]) ++nonZero;
    Check(nonZero > 100,
          "the entry 0: the substantial non-transparent content");
    // The uploads correspond: the first upload = the entry 0's dims.
    bool entry0Uploaded = false;
    for (const auto& u : g_uploads)
        if (std::get<0>(u) == 264 && std::get<1>(u) == 26) entry0Uploaded = true;
    Check(entry0Uploaded,
          "the bridge: the entry 0's dims uploaded (the map-order safe)");

    // The registry keys = the blob pointers.
    Check(comMemTexRegistry().count(g_comMem.blobs[0]) == 1,
          "the bridge: the registry keyed by the blob pointer");

    // ---- The linear fixture vectors: the explicit bytes locked. The GS
    // verification stays EMPIRICAL/UNRESOLVED — the energy comparison
    // (the linear 37.5 coherent vs the GS-T4 de-swizzle 132.3 scramble)
    // favors linear, but the complete PSMT4 page transform is not
    // implemented for an in-test discriminator (see conductor_decode.md).
    {
        const uint8_t* img = blob0 + 80;
        // The row-0 fixture: all indices 0 (the transparent run).
        int row0Bad = 0;
        for (int x = 0; x < 16; ++x) {
            const uint8_t byte = img[x / 2];
            const int idx = (x % 2 == 0) ? (byte & 0xF) : (byte >> 4);
            if (idx != 0) ++row0Bad;
        }
        Check(row0Bad == 0, "the linear fixture: the row-0 indices all 0");
        // The row-1 fixture: the isolated index 1 at x=12.
        const int x = 12, y = 1;
        const uint8_t byte = img[(y * 264 + x) / 2];
        const int idx = (x % 2 == 0) ? (byte & 0xF) : (byte >> 4);
        Check(idx == 1, "the linear fixture: the row-1 index 1 at x=12");
    }

    // ---- The PSMT4 GS page-transform: the PCSX2 table-driven addressing.
    // The pixel (x,y) in a PSM_T4 page (128x128 px = 16384 nibbles
    // = 8192 bytes):
    //   pageX = x / 128, subpageX = x % 128
    //   nibbleAddr = pageX*16384
    //              + blockTable4[y/16][subpageX/32]*512
    //              + columnTable4[y%16][subpageX%32]
    //   byteAddr = nibbleAddr >> 1, nibbleShift = nibbleAddr & 1
    {
        // The PCSX2 blockTable4 (GSTables.cpp line 61).
        static constexpr uint8_t bT[8][4] = {
            {  0,  2,  8, 10 }, {  1,  3,  9, 11 },
            {  4,  6, 12, 14 }, {  5,  7, 13, 15 },
            { 16, 18, 24, 26 }, { 17, 19, 25, 27 },
            { 20, 22, 28, 30 }, { 21, 23, 29, 31 }
        };
        // The PCSX2 columnTable4 (GSTables.cpp line 147).
        // 16 rows (y%16) x 32 cols (subpageX%32), non-linear intra-column.
        static constexpr uint16_t cT[16][32] = {
            {   0,   8,  32,  40,  64,  72,  96, 104,
                2,  10,  34,  42,  66,  74,  98, 106,
                4,  12,  36,  44,  68,  76, 100, 108,
                6,  14,  38,  46,  70,  78, 102, 110 },
            {  16,  24,  48,  56,  80,  88, 112, 120,
               18,  26,  50,  58,  82,  90, 114, 122,
               20,  28,  52,  60,  84,  92, 116, 124,
               22,  30,  54,  62,  86,  94, 118, 126 },
            {  65,  73,  97, 105,   1,   9,  33,  41,
               67,  75,  99, 107,   3,  11,  35,  43,
               69,  77, 101, 109,   5,  13,  37,  45,
               71,  79, 103, 111,   7,  15,  39,  47 },
            {  81,  89, 113, 121,  17,  25,  49,  57,
               83,  91, 115, 123,  19,  27,  51,  59,
               85,  93, 117, 125,  21,  29,  53,  61,
               87,  95, 119, 127,  23,  31,  55,  63 },
            { 192, 200, 224, 232, 128, 136, 160, 168,
              194, 202, 226, 234, 130, 138, 162, 170,
              196, 204, 228, 236, 132, 140, 164, 172,
              198, 206, 230, 238, 134, 142, 166, 174 },
            { 208, 216, 240, 248, 144, 152, 176, 184,
              210, 218, 242, 250, 146, 154, 178, 186,
              212, 220, 244, 252, 148, 156, 180, 188,
              214, 222, 246, 254, 150, 158, 182, 190 },
            { 129, 137, 161, 169, 193, 201, 225, 233,
              131, 139, 163, 171, 195, 203, 227, 235,
              133, 141, 165, 173, 197, 205, 229, 237,
              135, 143, 167, 175, 199, 207, 231, 239 },
            { 145, 153, 177, 185, 209, 217, 241, 249,
              147, 155, 179, 187, 211, 219, 243, 251,
              149, 157, 181, 189, 213, 221, 245, 253,
              151, 159, 183, 191, 215, 223, 247, 255 },
            { 256, 264, 288, 296, 320, 328, 352, 360,
              258, 266, 290, 298, 322, 330, 354, 362,
              260, 268, 292, 300, 324, 332, 356, 364,
              262, 270, 294, 302, 326, 334, 358, 366 },
            { 272, 280, 304, 312, 336, 344, 368, 376,
              274, 282, 306, 314, 338, 346, 370, 378,
              276, 284, 308, 316, 340, 348, 372, 380,
              278, 286, 310, 318, 342, 350, 374, 382 },
            { 321, 329, 353, 361, 257, 265, 289, 297,
              323, 331, 355, 363, 259, 267, 291, 299,
              325, 333, 357, 365, 261, 269, 293, 301,
              327, 335, 359, 367, 263, 271, 295, 303 },
            { 337, 345, 369, 377, 273, 281, 305, 313,
              339, 347, 371, 379, 275, 283, 307, 315,
              341, 349, 373, 381, 277, 285, 309, 317,
              343, 351, 375, 383, 279, 287, 311, 319 },
            { 448, 456, 480, 488, 384, 392, 416, 424,
              450, 458, 482, 490, 386, 394, 418, 426,
              452, 460, 484, 492, 388, 396, 420, 428,
              454, 462, 486, 494, 390, 398, 422, 430 },
            { 464, 472, 496, 504, 400, 408, 432, 440,
              466, 474, 498, 506, 402, 410, 434, 442,
              468, 476, 500, 508, 404, 412, 436, 444,
              470, 478, 502, 510, 406, 414, 438, 446 },
            { 385, 393, 417, 425, 449, 457, 481, 489,
              387, 395, 419, 427, 451, 459, 483, 491,
              389, 397, 421, 429, 453, 461, 485, 493,
              391, 399, 423, 431, 455, 463, 487, 495 },
            { 401, 409, 433, 441, 465, 473, 497, 505,
              403, 411, 435, 443, 467, 475, 499, 507,
              405, 413, 437, 445, 469, 477, 501, 509,
              407, 415, 439, 447, 471, 479, 503, 511 },
        };
        // The PSMT4 nibble-address function.
        auto psmt4Addr = [](int x, int y) {
            const int pageX = x / 128;
            const int subpageX = x % 128;
            const int blockID = bT[y / 16][subpageX / 32];
            const int sublock = cT[y % 16][subpageX % 32];
            return pageX * 16384 + blockID * 512 + sublock;
        };
        // The PSMT4 decode: read the 4-bit index at (x, y).
        auto psmt4Read = [&](const uint8_t* buf, int x, int y) -> int {
            const int nib = psmt4Addr(x, y);
            const int byteAddr = nib >> 1;
            const int shift = (nib & 1) * 4;
            return (buf[byteAddr] >> shift) & 0xF;
        };
        // ---- Golden vectors: the fixed expected nibble addresses.
        // Derived directly from the PCSX2 tables above.
        struct GV { int x, y, expNib; };
        const GV gvs[] = {
            {   0,   0,     0  },  // origin: bT[0][0]=0, cT[0][0]=0
            {  31,   0,   110  },  // column boundary: cT[0][31]=110
            {  32,   0,  1024  },  // next block: bT[0][1]=2 -> 2*512
            {   0,  16,   512  },  // row boundary: bT[1][0]=1 -> 1*512
            { 127, 127, 16383  },  // last pixel: bT[7][3]=31, cT[15][31]=511
            { 128,   0, 16384  },  // next page: pageX=1
        };
        for (const auto& g : gvs) {
            const int nib = psmt4Addr(g.x, g.y);
            Check(nib == g.expNib, "PSMT4: golden vector address");
        }

        // ---- Full 128x128 bijection sweep: verify the PSMT4 addressing
        // is a bijection — every nibble address in [0, 16383] is hit
        // exactly once by the 16384 pixel coordinates. A collision
        // (two pixels mapping to the same nibble) would silently corrupt
        // the decode, so we track each address independently of the
        // round-trip pattern.
        {
            static uint8_t seen[16384];
            std::memset(seen, 0, sizeof(seen));
            int sweepOOB = 0;
            int sweepDup = 0;
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) {
                    const int nib = psmt4Addr(x, y);
                    if (nib < 0 || nib > 16383) { ++sweepOOB; continue; }
                    if (seen[nib]) ++sweepDup;
                    seen[nib] = 1;
                }
            }
            int sweepMissed = 0;
            for (int i = 0; i < 16384; ++i)
                if (!seen[i]) ++sweepMissed;
            Check(sweepOOB == 0,
                  "PSMT4 bijection: no OOB addresses");
            Check(sweepDup == 0,
                  "PSMT4 bijection: no address collisions");
            Check(sweepMissed == 0,
                  "PSMT4 bijection: all 16384 nibble addresses covered");
        }

        // ---- Self-consistent cross-check: the PCSX2 pxOffset formula
        // (copied verbatim from GSTables.cpp) is re-derived as a
        // separate code path and compared against psmt4Addr at 4096
        // sampled coordinates. NOTE: this reads the SAME bT/cT tables
        // and uses the SAME decomposition — it is a formula
        // self-consistency check, NOT an independent authority
        // verification. A true independent check would require
        // compiling/calling the PCSX2 code from /tmp/pcsx2 or
        // comparing against emulator-rendered pixel data (Layer 2,
        // still OPEN — see conductor_decode.md).
        {
            // The PCSX2 pxOffset formula (GSTables.cpp, verbatim).
            // For PSM_T4: BlocksHigh=8, BlocksWide=4, ColHeight=16,
            // ColWidth=32. The nibble address for pixel (x, y).
            auto pcsx2PxOffset = [](int x, int y) {
                constexpr int BlocksHigh = 8, BlocksWide = 4;
                constexpr int ColHeight = 16, ColWidth = 32;
                const int blockSize = ColHeight * ColWidth;
                const int pageSize = blockSize * BlocksHigh * BlocksWide;
                const int pageWidth = BlocksWide * ColWidth;
                const int pageX = x / pageWidth;
                const int subpageX = x % pageWidth;
                const int blockID = bT[y / ColHeight][subpageX / ColWidth];
                const int sublockOffset = (int)cT[y % ColHeight][subpageX % ColWidth];
                return pageX * pageSize + blockID * blockSize + sublockOffset;
            };
            // Compare my psmt4Addr against the PCSX2 formula at 4096
            // sampled coordinates (every 2nd pixel in both axes).
            int refMismatch = 0;
            for (int y = 0; y < 128; y += 2) {
                for (int x = 0; x < 128; x += 2) {
                    const int mine = psmt4Addr(x, y);
                    const int ref = pcsx2PxOffset(x, y);
                    if (mine != ref) ++refMismatch;
                }
            }
            Check(refMismatch == 0,
                  "PSMT4 cross-check: psmt4Addr matches the PCSX2 "
                  "pxOffset formula at 4096 sampled coordinates "
                  "(self-consistent, not independent)");
        }
        // ---- Full-page decode sweep: write a known pattern to every
        // pixel via the PSMT4 addressing, then read back every pixel
        // and verify the round-trip matches. This verifies the decode
        // is a bijection (no two pixels map to the same nibble).
        {
            static uint8_t page[8192];
            std::memset(page, 0, sizeof(page));
            // Write: set each pixel to its (x*7+y) & 0xF pattern.
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) {
                    const int nib = psmt4Addr(x, y);
                    const int byteAddr = nib >> 1;
                    const int shift = (nib & 1) * 4;
                    const int idx = (x * 7 + y) & 0xF;
                    const uint8_t mask = 0xF << shift;
                    page[byteAddr] = (page[byteAddr] & ~mask) | (idx << shift);
                }
            }
            // Read back and verify.
            int sweepMismatch = 0;
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) {
                    const int idx = psmt4Read(page, x, y);
                    const int exp = (x * 7 + y) & 0xF;
                    if (idx != exp) ++sweepMismatch;
                }
            }
            Check(sweepMismatch == 0,
                  "PSMT4 sweep: all 16384 pixels round-trip correctly");
        }
        // ---- Independent decode verification: set known bytes in a
        // padded 8192-byte page buffer, read pixels, and verify the
        // decoded indices against the known byte contents (not the
        // address computation).
        {
            static uint8_t page[8192];
            std::memset(page, 0, sizeof(page));
            page[0]    = 0x12;  // (0,0):  nib=0,   byte=0,    shift=0 -> low
            page[55]   = 0x34;  // (31,0): nib=110, byte=55,   shift=0 -> low
            page[512]  = 0x56;  // (32,0): nib=1024, byte=512,  shift=0 -> low
            page[256]  = 0x78;  // (0,16): nib=512,  byte=256,  shift=0 -> low
            page[8191] = 0x9A;  // (127,127): nib=16383, byte=8191, shift=1 -> high
            Check(psmt4Read(page,   0,   0) == 0x2,
                  "PSMT4 decode: pixel(0,0) = low nibble of 0x12");
            Check(psmt4Read(page,  31,   0) == 0x4,
                  "PSMT4 decode: pixel(31,0) = low nibble of 0x34");
            Check(psmt4Read(page,  32,   0) == 0x6,
                  "PSMT4 decode: pixel(32,0) = low nibble of 0x56");
            Check(psmt4Read(page,   0,  16) == 0x8,
                  "PSMT4 decode: pixel(0,16) = low nibble of 0x78");
            Check(psmt4Read(page, 127, 127) == 0x9,
                  "PSMT4 decode: pixel(127,127) = high nibble of 0x9A");
        }
    }

    s_comMemUpload = nullptr;
    nativeGameSession() = nullptr;

    std::printf("gfx_com_mem_textures_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
