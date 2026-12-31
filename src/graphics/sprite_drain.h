// sprite_drain.h — sortSprite (0x1b1350): the game-side sprite ring drain.
//
// Byte-exact port from the Ghidra disassembly of 0x1b1350. Per frame the
// drain walks the _sortsprite pool (spBuff..spBuffEnd, the 0x78-byte stride
// — cross-confirmed by the `add.w r8,r9,#0x78` / `add.w r10,r10,#0x78`
// pointer walk), and for every record passing the gates builds a
// DALSpriteCommand (0x44 bytes) and pushes it with DALSpriteAdd (0x19b5ac).
// After the walk: DALSpriteDrawStart(spBuff != 0) (0x19b414) flushes the
// engine batch. Each consumed record also gets CRsuspend2DMan (0x1af540).
//
// The DALSpriteCommand layout is AUTHORITATIVE: every member offset is the
// stack-store offset inside 0x1b1350 minus the command base (sp+0x20):
//   0x1b141c str -> +0x00 winMaterialID   0x1b1452 str -> +0x04 texHandle
//   0x1b151e strh-> +0x08 field08         0x1b1522 strh-> +0x0a field0a
//   0x1b1526 strh-> +0x0c width           0x1b152a strh-> +0x0e height
//   0x1b1542 vstr -> +0x10 posX           0x1b153e vstr -> +0x14 posY
//   0x1b154a vstr -> +0x18 cropW          0x1b1546 vstr -> +0x1c cropH
//   0x1b151a vstr -> +0x20 colorR         0x1b152e vstr -> +0x24 colorG
//   0x1b1532 vstr -> +0x28 colorB         0x1b1536 vstr -> +0x2c colorA
//   0x1b153a vstr -> +0x30 depth          0x1b1514 stm -> +0x34/+0x38 scale
//   0x1b154e str -> +0x3c rotation        0x1b1550 str -> +0x40 flagMask
// (68 bytes, zero gaps, 19 fields — matches the funcs.json DALSpriteAdd note.)
//
// The pool record is modeled as the RAW 32-bit image (DrainRecord, packed
// 0x78): win/tex are 32-bit HANDLE words exactly as the original stores
// them, never host pointers — the host rehydration (handle -> pointer) is
// the engine-batch unit's sidecar, not the drain's business. The game_loop.h
// SortSprite struct is the WIDENED host view (8-byte pointers) and must NOT
// be assumed to alias the raw 0x78 image.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace dgf::gfx::spritedrain {

// ── DALSpriteCommand (0x44 bytes) ────────────────────────────────────────────
struct SpriteCommand {
    uint32_t winMaterialID;  // 0x00 (handle[win+0x334])
    uint32_t texHandle;      // 0x04 (GetALTexture(tex handle))
    uint16_t field08;        // 0x08 ((u16)rec[0x28])
    uint16_t field0a;        // 0x0a ((u16)rec[0x2c])
    uint16_t width;          // 0x0c ((u16)rec[0x20])
    uint16_t height;         // 0x0e ((u16)rec[0x24])
    float    posX;           // 0x10 ((f32)rec[0x18])
    float    posY;           // 0x14 ((f32)rec[0x1c])
    float    cropW;          // 0x18 ((f32)rec[0x54])
    float    cropH;          // 0x1c ((f32)rec[0x58])
    float    colorR;         // 0x20 (byte0 of rec[0x30] * 2/255, clamp 1.0)
    float    colorG;         // 0x24 (byte1 * 2/255, clamp 1.0)
    float    colorB;         // 0x28 (byte2 * 2/255, clamp 1.0)
    float    colorA;         // 0x2c (byte3 * 2/255, clamp 1.0 via flags)
    float    depth;          // 0x30 ((f32)rec[0x08] * 2^-8)
    float    scaleX;         // 0x34 (rec 0x5c: 0x1000 -> 1.0 else * 2^-12)
    float    scaleY;         // 0x38 (rec 0x60: 0x1000 -> 1.0 else * 2^-12)
    int32_t  rotation;       // 0x3c (rec[0x64] << 4)
    uint32_t flagMask;       // 0x40 (rec[0x0c] bit 30)
};
static_assert(sizeof(SpriteCommand) == 0x44, "DALSpriteCommand is 68 bytes");
static_assert(offsetof(SpriteCommand, texHandle) == 0x04, "texHandle @ 0x04");
static_assert(offsetof(SpriteCommand, width)     == 0x0c, "width @ 0x0c");
static_assert(offsetof(SpriteCommand, colorA)    == 0x2c, "colorA @ 0x2c");
static_assert(offsetof(SpriteCommand, depth)     == 0x30, "depth @ 0x30");
static_assert(offsetof(SpriteCommand, flagMask)  == 0x40, "flagMask @ 0x40");

// ── The RAW pool record (the 32-bit 0x78 image, packed) ─────────────────────
// Handles (win/tex) are 32-bit words, as in the original. The offsets are the
// disassembly's loads; the packed stride assert pins the record image.
struct DrainRecord {
    uint32_t gap0;      // 0x00
    int32_t  active;    // 0x04 (0 = free slot)
    int32_t  depthIn;   // 0x08 (-> depth * 2^-8)
    uint32_t flags;     // 0x0c (>= 0 gate; bit 30 -> flagMask)
    uint32_t win;       // 0x10 (32-bit handle)
    uint32_t gap14;     // 0x14
    int32_t  posX;      // 0x18 (-> cmd.posX; the attach fixup target)
    int32_t  posY;      // 0x1c (-> cmd.posY; the attach fixup target)
    uint32_t width;     // 0x20 (gate; low u16 -> cmd.width)
    uint32_t height;    // 0x24 (gate; low u16 -> cmd.height)
    uint32_t corners[10]; // 0x28 (0x28/0x2c low halves -> field08/field0a;
                          //  0x30 = the packed RGBA u32)
    uint32_t tex;       // 0x50 (32-bit handle)
    uint32_t cropW;     // 0x54 (-> cmd.cropW)
    uint32_t cropH;     // 0x58 (-> cmd.cropH)
    int32_t  scaleX;    // 0x5c (fixed 4096)
    int32_t  scaleY;    // 0x60 (fixed 4096)
    int32_t  rotation;  // 0x64 (<< 4)
    uint32_t attA;      // 0x68 (the attach fixup gate value)
    uint32_t attB;      // 0x6c (the fixup addend)
    uint32_t attC;      // 0x70
    uint32_t pad74;     // 0x74
} __attribute__((packed));
static_assert(sizeof(DrainRecord) == 0x78, "the raw record is 0x78 bytes");
static_assert(offsetof(DrainRecord, active)  == 0x04, "active @ 0x04");
static_assert(offsetof(DrainRecord, depthIn) == 0x08, "depthIn @ 0x08");
static_assert(offsetof(DrainRecord, flags)   == 0x0c, "flags @ 0x0c");
static_assert(offsetof(DrainRecord, win)     == 0x10, "win handle @ 0x10");
static_assert(offsetof(DrainRecord, posX)    == 0x18, "posX @ 0x18");
static_assert(offsetof(DrainRecord, width)   == 0x20, "width @ 0x20");
static_assert(offsetof(DrainRecord, corners) == 0x28, "corners @ 0x28");
static_assert(offsetof(DrainRecord, tex)     == 0x50, "tex handle @ 0x50");
static_assert(offsetof(DrainRecord, cropW)   == 0x54, "cropW @ 0x54");
static_assert(offsetof(DrainRecord, scaleX)  == 0x5c, "scaleX @ 0x5c");
static_assert(offsetof(DrainRecord, rotation)== 0x64, "rotation @ 0x64");
static_assert(offsetof(DrainRecord, attB)    == 0x6c, "attB @ 0x6c");
static_assert(offsetof(DrainRecord, attC)    == 0x70, "attC @ 0x70");

// Defined-behavior field readers (memcpy on std::byte — the record pool is
// raw storage; the packed struct keeps the offsets auditable).
inline uint32_t recLoad(const void* base, uint32_t off) {
    uint32_t v = 0;
    std::memcpy(&v, static_cast<const std::byte*>(base) + off, sizeof(v));
    return v;
}
inline void recStore(void* base, uint32_t off, uint32_t v) {
    std::memcpy(static_cast<std::byte*>(base) + off, &v, sizeof(v));
}

// A box record of the poly pool that the 2D prim path draws itself (sortPoly -> DALPrimAdd -> writePrimPackets, under the sprite batch): the HUD box drain
// (hudsp::polyDrain) skips it so the box is not blended twice (the sun flare's veil, SunPoly).
inline const void*& polyDrainSkip() {
    static const void* p = nullptr;
    return p;
}

// ── The seams (the engine batch) ───────────────────────────────────────────
// DALSpriteAdd (0x19b5ac): push the command (the vector end advances 0x44).
// DALSpriteDrawStart (0x19b414): flush (arg = spBuff != 0).
// CRsuspend2DMan (0x1af540): the per-record 2D-manager suspend.
// getALTexture: the tex handle -> the engine texture handle.
// getWinMaterial: [win+0x334] through the rehydrated win pointer (the
// sidecar's job; the drain only passes the 32-bit handle).
struct DrainSeams {
    void (*add)(const SpriteCommand&)          = nullptr;
    void (*drawStart)(uint32_t any)            = nullptr;
    void (*suspend2DMan)(uint32_t win, void* rec) = nullptr;
    uint32_t (*getALTexture)(uint32_t texHandle)  = nullptr;
    uint32_t (*getWinMaterial)(uint32_t winHandle) = nullptr;
};
// ── sortSprite (0x1b1350) — the drain ───────────────────────────────────────
// [base, end) = the spBuff..spBuffEnd pool records (0x78 stride each).
inline void sortSpriteImpl(const void* base, const void* end,
                           const DrainSeams& seams) {
    if (base == nullptr) return;
    const float kColorFactor = 0.007843138f;   // 2/255 — the pc literal s19
    const float kDepthFactor = 0.00390625f;    // 2^-8  — the pc literal s20
    const float kScaleFactor = 0.00024414062f; // 2^-12 — the d8 pair halves
    const float kOne         = 1.0f;           // 0x3f800000 — s18

    const auto* p = static_cast<const std::byte*>(base);
    const auto* e = static_cast<const std::byte*>(end);
    if (p < e) {
        for (; p < e; p += 0x78) {
            // The gates: active != 0, flags >= 0, width != 0, height != 0.
            if (static_cast<int32_t>(recLoad(p, 0x04)) == 0) continue;
            if (static_cast<int32_t>(recLoad(p, 0x0c))  <  0) continue;
            if (recLoad(p, 0x20) == 0) continue;
            if (recLoad(p, 0x24) == 0) continue;
            if (std::getenv("DGF_MENU_GEOM")) {
                std::fprintf(stderr, "[drain] p=%tx act=%d w=0x%x h=0x%x cw=0x%x ch=0x%x sx=0x%x sy=0x%x px=%d py=%d\n",
                    (long)(p - (const std::byte*)base), (int)recLoad(p,0x04),
                    recLoad(p,0x20), recLoad(p,0x24), recLoad(p,0x54), recLoad(p,0x58),
                    recLoad(p,0x5c), recLoad(p,0x60), (int)recLoad(p,0x18), (int)recLoad(p,0x1c));
                std::fflush(stderr);
            }
            // The attach fixup: rec[0x68] != 0 ->
            //   rec[0x18] = rec[0x68] + rec[0x6c];
            //   rec[0x1c] = rec[0x6c] + rec[0x70].
            if (recLoad(p, 0x68) != 0) {
                const uint32_t a = recLoad(p, 0x68);
                const uint32_t b = recLoad(p, 0x6c);
                const uint32_t c = recLoad(p, 0x70);
                recStore(const_cast<void*>(static_cast<const void*>(p)),
                         0x18, a + b);
                recStore(const_cast<void*>(static_cast<const void*>(p)),
                         0x1c, b + c);
            }
            // The texture + the alpha-byte gate.
            const uint32_t colorU32 = recLoad(p, 0x30);
            const uint32_t texHandle = recLoad(p, 0x50);
            const uint32_t alphaByte = (colorU32 >> 0x18) & 0xff;
            if (texHandle != 0 && alphaByte != 0) {
                SpriteCommand cmd{};
                const uint32_t winHandle = recLoad(p, 0x10);
                cmd.winMaterialID = seams.getWinMaterial
                    ? seams.getWinMaterial(winHandle) : 0;
                // NOTE: the original loads [win+0x334] through the host
                // pointer; the handle->pointer rehydration is the engine
                // sidecar. The drain only passes the 32-bit handle.
                // The scale: both 0x1000 -> the One vector; else * 2^-12.
                const int32_t sx = static_cast<int32_t>(recLoad(p, 0x5c));
                const int32_t sy = static_cast<int32_t>(recLoad(p, 0x60));
                if (sx == 0x1000 && sy == 0x1000) {
                    cmd.scaleX = kOne;
                    cmd.scaleY = kOne;
                } else {
                    cmd.scaleX = static_cast<float>(sx) * kScaleFactor;
                    cmd.scaleY = static_cast<float>(sy) * kScaleFactor;
                }
                cmd.texHandle = seams.getALTexture
                    ? seams.getALTexture(texHandle) : 0;
                auto loadI = [&](uint32_t off) {
                    return static_cast<int32_t>(recLoad(p, off));
                };
                cmd.posX  = static_cast<float>(loadI(0x18));
                cmd.posY  = static_cast<float>(loadI(0x1c));
                cmd.cropW = static_cast<float>(loadI(0x54));
                cmd.cropH = static_cast<float>(loadI(0x58));
                // The packed color: the 4 bytes × 2/255, each clamped to
                // 1.0 (R/G/B via the `it hi` clamp; A via the fpscr flag
                // branch — net: the > 1.0 clamp).
                const float c[4] = {
                    static_cast<float>( colorU32        & 0xff) * kColorFactor,
                    static_cast<float>((colorU32 >>  8) & 0xff) * kColorFactor,
                    static_cast<float>((colorU32 >> 16) & 0xff) * kColorFactor,
                    static_cast<float>((colorU32 >> 24) & 0xff) * kColorFactor,
                };
                cmd.colorR = (c[0] > kOne) ? kOne : c[0];
                cmd.colorG = (c[1] > kOne) ? kOne : c[1];
                cmd.colorB = (c[2] > kOne) ? kOne : c[2];
                cmd.colorA = (c[3] > kOne) ? kOne : c[3];
                cmd.width  = static_cast<uint16_t>(recLoad(p, 0x20));
                cmd.height = static_cast<uint16_t>(recLoad(p, 0x24));
                cmd.field08 = static_cast<uint16_t>(recLoad(p, 0x28));
                cmd.field0a = static_cast<uint16_t>(recLoad(p, 0x2c));
                cmd.rotation = loadI(0x64) << 4;
                cmd.depth =
                    static_cast<float>(loadI(0x08)) * kDepthFactor;
                cmd.flagMask = (recLoad(p, 0x0c) >> 0x1e) & 1u;
                if (std::getenv("DGF_MENU_GEOM")) {
                    std::fprintf(stderr, "[addcmd] w=%u h=%u cw=%.0f ch=%.0f sx=%.3f sy=%.3f px=%.0f py=%.0f\n",
                        cmd.width, cmd.height, cmd.cropW, cmd.cropH, cmd.scaleX, cmd.scaleY, cmd.posX, cmd.posY);
                    std::fflush(stderr);
                }
                if (seams.add) seams.add(cmd);
            }
            if (seams.suspend2DMan) {
                seams.suspend2DMan(
                    recLoad(p, 0x10),
                    const_cast<void*>(static_cast<const void*>(p)));
            }
        }
    }
    if (seams.drawStart) seams.drawStart(1);  // spBuff != 0
}

}  // namespace dgf::gfx::spritedrain
