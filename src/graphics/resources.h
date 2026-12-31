// src/graphics/resources.h — L2 resource layer of the byte-exact graphics port.
//
// Engine-side model of the original ARM binary ('dgf', image base 0x8000):
// the classes that wrap decoded assets into GPU resources and drive the
// draw-packet PRODUCER side:
//
//   ALTexture       (ALTextureImp 0x29a2xx + ALTextureImpGLES 0x3896xx-0x38a2xx)
//   ALMaterial      (ALMaterialImp 0x2a5xx-0x2a7xx + ALMaterialImpGLES 0x3863xx-0x3869xx)
//   ALVertexList    (ALVertexListImp 0x2f5cxx-0x2f7fxx +
//                    ALVertexListImpShaderIndexGLES 0x38abxx-0x38f9xx)
//   ALShaderProgram (ALDefaultShaderImpGLES / ALShaderImpGLES)
//
// Reused clean-room content (NOT re-derived):
//   src/render/draw_packet.h — dgf::DrawPacketOpcode / DrawPacketWriter /
//     DrawPacketSizes: THE shared packet/opcode type. L3's executor
//     (src/graphics/drawlist.h) consumes these records; this header EMITS
//     them (the seam: every emission method takes a dgf::DrawPacketWriter&).
//   src/render/gl_shader.h   — recovered GL enums + uniform/attribute names.
//   src/render/renderer.h    — SetBoneMatrix (0x2f5f60) palette composition
//     formula (re-confirmed from the DrawBind 0x38d7f0 vmla pattern).
//   src/assets/texture_mesh.h— TXM decode (DATA side feeding SetImage*).
//
// Every ported op carries its original address + a confirmed / CONFIRM-PENDING
// note. Multiply-accumulate semantics per src/graphics/vmla.h (vmla.f32 -> dgf::vmlaf, chained: two roundings).

#pragma once

#include <cstdint>
#include <cstring>
#include <mutex>

#include "math.h"
#include "../render/draw_packet.h"
#include "../render/dgf_default_shader.h"  // L1 DGFDefaultShaderGLES + DGFShaderGL
#include "drawlist.h"  // dgfx::PacketSize — ARM-exact record sizes for emission

namespace dgf {
namespace gfx {

// ── GL enums the resource layer emits (clean-room values) ──────────────────
#ifndef GL_TEXTURE_2D
#define GL_TEXTURE_2D 0x0DE1
#endif
#ifndef GL_ETC1_RGB8_OES
#define GL_ETC1_RGB8_OES 0x8D64
#define GL_COMPRESSED_RGB8_ETC2 0x9274
#endif
#ifndef GL_RGBA
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_BYTE 0x1400
#define GL_SHORT 0x1402
#define GL_FLOAT 0x1406
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_RED
#define GL_RED 0x1903
#endif
#ifndef GL_NEAREST
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#endif
#ifndef GL_TEXTURE_MIN_FILTER
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_DEPTH_TEST
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_BLEND 0x0BE2
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800B
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ONE 1
#define GL_ZERO 0
#define GL_CONSTANT_ALPHA 0x8003
#define GL_EQUAL 0x0202
#define GL_ALWAYS 0x0207
#define GL_KEEP 0x1E00
#define GL_INVERT 0x150A
#define GL_CULL_FACE 0x0B44
#define GL_FRONT_AND_BACK 0x0405
#define GL_BACK 0x0404
#define GL_TEXTURE0 0x84C0
#endif

// Image FourCC tags dispatched by ALTextureImpGLES::SetImageMain (0x38a1c4).
// The decompile literals are packed little-endian FourCC words.
enum class ImageFourCC : uint32_t {
    kRGBA  = 0x41424752,  // "RGBA": RGBA / UNSIGNED_BYTE (0x1401)
    kABG4  = 0x34474241,  // "ABG4": RGBA / UNSIGNED_SHORT_4_4_4_4 (0x8033)
    kABG5  = 0x35474241,  // "ABG5": RGBA / UNSIGNED_SHORT_5_5_5_1 (0x8034)
    // Any other tag (the ALIG "BGRA" class) is SetImageMain's else-branch:
    // ConvTextureUse16 ? ABG4-class 4444 : RGBA/UNSIGNED_BYTE (LectPage::bgraFallback).
    kETC1  = 0x31435445,  // ETC1 compressed
    kEC1A  = 0x41314345,  // "ETC1 + alpha": format class 2; the second alpha
                          // texture is uploaded at data+size/2 with size/2 and
                          // bound to unit+1 (Use 0x389d94).
    kPAL8  = 0x384c4150,  // GPU palette lookup (internal 0x8B96), gated by the
                          // Pal8CorrectFlag static.
};

// Wrap table (WRAP_TABLE in the decompiles): ALTEXTURE_WRAP -> GL wrap mode.
// Pinned values: 0 = REPEAT, 1 = CLAMP_TO_EDGE (both live in the engine).
// CONFIRM-PENDING: the remaining entries default to REPEAT here.
inline uint32_t WrapToGL(int wrap) {
    return (wrap == 1) ? GL_CLAMP_TO_EDGE : GL_REPEAT;
}

// ── ALTexture (ALTextureImp + ALTextureImpGLES) ─────────────────────────────
// Confirmed original field map (decompile offsets): +0x28 state byte (bit 2 =
// resident, bit 6 = palette use); +0x29 min filter; +0x2a mag filter; +0x2b
// wrap byte (U = low nibble, V = high nibble); +0x2c width (s16); +0x2e
// height (s16); +0x30 draw-frame stamp; +0x50 GL texture name; +0x54
// secondary (EC1A alpha) name; +0x58 internal format; +0x5c pixel type;
// +0x60 format class (ctor default 1; SetImageMain sets 2 for EC1A).
class ALTexture {
public:
    ALTexture() = default;  // ALTextureImpGLES ctor 0x38a19c: class 1, name 0.

    // SetResident 0x38980c — bit 2 of the state byte. Leaving resident
    // releases the texture object. ARM-exact DeleteTextures (0x24): the
    // dispatch hardcodes the count to 1 and deletes the name at op-0, so the
    // record carries the texture NAME (not a count). Confirmed.
    void SetResident(bool resident, Recorder* w = nullptr) {
        if (resident == (resident_ != 0)) return;
        resident_ = resident ? 1 : 0;
        if (!resident && w != nullptr) {
            w->addDeleteTextures(name_);
        }
    }
    bool IsResident() const { return resident_ != 0; }

    // Loader/test seam: the GL texture name is assigned after glGenTextures
    // (the loader owns the name; Upload also sets it; Name() at the getter
    // block reads it). Direct set for the resource loader + producer tests.
    void SetName(uint32_t n) { name_ = n; }

    // SetImageMain 0x38a1c4 (format selection). Confirmed branches:
    //   ETC1: ETC1 -> GL_ETC1_RGB8_OES (0x8d64); HasEtc2 -> 0x9274 (ETC2).
    //   EC1A: format class +0x60 = 2; same ETC1/ETC2 pair; the secondary
    //         format mirrors the primary (decompile local_38 = local_3c).
    //   PAL8 (Pal8CorrectFlag): indexed-class internal 0x8B96.
    //         CONFIRM-PENDING: the 0x8B96 enum = GPU palette-lookup class.
    //   ABG4 (0x34474241): RGBA/UNSIGNED_SHORT_4_4_4_4 (0x8033).
    //   ABG5 (0x35474241): RGBA/UNSIGNED_SHORT_5_5_5_1 (0x8034).
    //   else (BGRA): ConvTextureUse16 ? RGBA/UNSIGNED_SHORT_4_4_4_4 : RGBA/UNSIGNED_BYTE.
    //         Verified against Ghidra and BinaryNinja decompiles of 0x38a1c4.
    // CONFIRM-PENDING: ETC1 compressed byte size (the decompile locals read
    // as Ghidra bit-rotated 0x745c/0x796c; semantically w*h/2, 4bpp blocks).
    void SetImage(uint16_t w, uint16_t h, ImageFourCC tag, bool hasEtc2) {
        width_ = w;
        height_ = h;
        class_ = 1;
        compressedSize_ = 0;
        alphaFormat_ = 0;
        switch (tag) {
            case ImageFourCC::kRGBA:
                internalFormat_ = GL_RGBA;
                pixelType_ = GL_UNSIGNED_BYTE;
                break;
            case ImageFourCC::kABG4:
                internalFormat_ = GL_RGBA;
                pixelType_ = GL_UNSIGNED_SHORT_4_4_4_4;
                break;
            case ImageFourCC::kABG5:
                internalFormat_ = GL_RGBA;
                pixelType_ = GL_UNSIGNED_SHORT_5_5_5_1;
                break;
            case ImageFourCC::kETC1:
                compressedSize_ = static_cast<uint32_t>(w) * h / 2;
                internalFormat_ = hasEtc2 ? GL_COMPRESSED_RGB8_ETC2 : GL_ETC1_RGB8_OES;
                pixelType_ = GL_UNSIGNED_BYTE;
                break;
            case ImageFourCC::kEC1A:
                class_ = 2;
                compressedSize_ = static_cast<uint32_t>(w) * h / 2;
                internalFormat_ = hasEtc2 ? GL_COMPRESSED_RGB8_ETC2 : GL_ETC1_RGB8_OES;
                alphaFormat_ = internalFormat_;  // mirrors primary
                pixelType_ = GL_UNSIGNED_BYTE;
                break;
            case ImageFourCC::kPAL8:
                internalFormat_ = 0x8B96;  // indexed-class marker
                pixelType_ = GL_UNSIGNED_BYTE;
                compressedSize_ = static_cast<uint32_t>(w) * h * 4;  // CONFIRM-PENDING
                break;
        }
    }

    // SetImageMain (upload half). CONFIRMED record order from the decompile:
    //   bind -> min -> mag -> wrapS -> wrapT
    //   -> (CompressedTexImage2D | TexImage2D)
    //   -> bind -> min -> mag -> wrapS -> wrapT
    //   -> [EC1A: secondary CompressedTexImage2D at data+size/2, size/2]
    // The filter/wrap block is emitted TWICE (before and after the image),
    // exactly as the original does. Compressed upload record (0x16 payload):
    // target,level,intf,w,h,border,size,ptr (clean-room DrawPacketWriter
    // layout; the pointer is pinned into the writer arena).
    void Upload(uint32_t texName, const void* data, Recorder& w) {
        name_ = texName;
        emitBind(w);
        emitFilterWrap(w);
        const bool isCompressed =
            (internalFormat_ == GL_ETC1_RGB8_OES) ||
            (internalFormat_ == GL_COMPRESSED_RGB8_ETC2);
        if (isCompressed && compressedSize_ > 0) {
            emitCompressed(w, data, internalFormat_, compressedSize_);
        } else {
            w.addTexImage2D(GL_TEXTURE_2D, 0, internalFormat_, width_, height_,
                            0, internalFormat_, pixelType_, data);
        }
        emitBind(w);
        emitFilterWrap(w);
        if (class_ == 2 && data != nullptr && isCompressed) {
            // EC1A secondary alpha image: same dims, half size, offset half
            // into the source (decompile: ptr + size/2, size/2). Bound to
            // unit+1 via Use().
            const uint8_t* half =
                static_cast<const uint8_t*>(data) + compressedSize_ / 2;
            emitCompressed(w, half, alphaFormat_, compressedSize_ / 2);
        }
    }

    // SetMinFilter 0x389974 / SetMagFilter 0x3899e8 — store; when the texture
    // is bound emit bind + TexParameteri (0x2801/0x2800) with NEAREST (0x2600)
    // for value 0, LINEAR (0x2601) otherwise. Confirmed.
    void SetMinFilter(int f, Recorder* w = nullptr) {
        if (f == minFilter_) return;
        minFilter_ = f;
        if (w != nullptr && name_ != 0) {
            emitBind(*w);
            w->addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                                static_cast<int32_t>(f == 0 ? GL_NEAREST : GL_LINEAR));
        }
    }
    void SetMagFilter(int f, Recorder* w = nullptr) {
        if (f == magFilter_) return;
        magFilter_ = f;
        if (w != nullptr && name_ != 0) {
            emitBind(*w);
            w->addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                                static_cast<int32_t>(f == 0 ? GL_NEAREST : GL_LINEAR));
        }
    }
    // SetWrapModeU 0x389a5c / SetWrapModeV 0x389b6c — store the nibble; when
    // bound: bind the ZERO slot (unbind), rebind, then TexParameteri(0x2802 /
    // 0x2803, WRAP_TABLE[n]). U = low nibble, V = high nibble. Confirmed.
    // CONFIRM-PENDING: V additionally refreshes the secondary slot for EC1A
    // textures (observed in the decompile, not modeled here).
    void SetWrapModeU(int wrap, Recorder* w = nullptr) {
        if (wrap == GetWrapU()) return;
        wrap_ = (wrap_ & 0xf0) | (wrap & 0xf);
        if (w != nullptr && name_ != 0) {
            uint32_t zero = 0;
            emitBindTex(*w, zero);  // unbind (zero slot)
            emitBind(*w);
            w->addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                                static_cast<int32_t>(WrapToGL(wrap)));
        }
    }
    void SetWrapModeV(int wrap, Recorder* w = nullptr) {
        if (wrap == GetWrapV()) return;
        wrap_ = (wrap_ & 0x0f) | ((wrap << 4) & 0xf0);
        if (w != nullptr && name_ != 0) {
            uint32_t zero = 0;
            emitBindTex(*w, zero);
            emitBind(*w);
            w->addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                                static_cast<int32_t>(WrapToGL(wrap)));
        }
    }
    int GetWrapU() const { return wrap_ & 0xf; }
    int GetWrapV() const { return wrap_ >> 4; }
    int GetMinFilter() const { return minFilter_; }
    int GetMagFilter() const { return magFilter_; }
    uint32_t Name() const { return name_; }
    uint32_t SecondaryName() const { return secondaryName_; }
    void SetSecondaryName(uint32_t n) { secondaryName_ = n; }
    int FormatClass() const { return class_; }
    void SetPaletteName(uint32_t n) { paletteName_ = n; }
    uint32_t PaletteName() const { return paletteName_; }
    int GetWidth() const { return width_; }
    int GetHeight() const { return height_; }

    // Use 0x389d94 — ActiveTexture(unit) + BindTexture(name); EC1A textures
    // (class 2) additionally bind the secondary handle to unit+1. Confirmed.
    void Use(uint32_t unit, Recorder& w) const {
        w.addActiveTexture(unit);
        emitBindTex(w, name_);
        if (class_ == 2) {
            w.addActiveTexture(unit + 1);
            emitBindTex(w, secondaryName_);
        }
    }
    // UseWithPalette 0x389c7c — the palette is a second small texture (NOT
    // CPU-expanded): bind the palette name to unit+1, then the index texture
    // to unit. Confirmed.
    void UseWithPalette(uint32_t unit, Recorder& w) const {
        w.addActiveTexture(unit + 1);
        emitBindTex(w, paletteName_);
        w.addActiveTexture(unit);
        emitBindTex(w, name_);
    }

    // ── Bounds / center (ALTextureImp) ──
    // SetBounds 0x29a2c0 stores the s16 {x,y,w,h} pattern object; GetBounds
    // 0x29a5cc returns the rect (zero rect when no pattern); GetCenterX
    // 0x29a594 / GetCenterY 0x29a5a4 read the s16 center pair (X = first
    // word, Y = word at +2). SetCenterBounds 0x29a3e8 sets both. Confirmed.
    struct RectS16 { int16_t x, y, w, h; };
    struct PointS16 { int16_t x, y; };

    void SetBounds(int16_t x, int16_t y, int16_t w, int16_t h) {
        bounds_ = {x, y, w, h};
        hasBounds_ = true;
    }
    void SetCenterBounds(int16_t x, int16_t y, int16_t w, int16_t h,
                         int16_t cx, int16_t cy) {
        bounds_ = {x, y, w, h};
        center_ = {cx, cy};
        hasBounds_ = true;
    }
    RectS16 GetBounds() const { return hasBounds_ ? bounds_ : RectS16{0, 0, 0, 0}; }
    int GetCenterX() const { return center_.x; }
    int GetCenterY() const { return center_.y; }

private:
    // ARM-exact BindTexture: target by value @0, texture NAME by pointer
    // (P2V) @4 — the original stores a pointer to the name (4-byte on ARM,
    // K-byte on the host). Pin the name in the writer arena, store the ptr.
    static void emitBindTex(Recorder& w, uint32_t texName) {
        const dgf::DrawPacketOpcode op = dgf::DrawPacketOpcode::BindTexture;
        uint8_t* p = w.begin(op, 0,
                             static_cast<uint16_t>(PacketSize::record(op) - 4));
        w.putU32(p, GL_TEXTURE_2D);
        w.putPtr(p + 4, w.pinData(&texName, 4));
    }
    void emitBind(Recorder& w) const {
        emitBindTex(w, name_);
    }
    void emitFilterWrap(Recorder& w) const {
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                           static_cast<int32_t>(minFilter_ == 0 ? GL_NEAREST : GL_LINEAR));
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                           static_cast<int32_t>(magFilter_ == 0 ? GL_NEAREST : GL_LINEAR));
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                           static_cast<int32_t>(WrapToGL(GetWrapU())));
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                           static_cast<int32_t>(WrapToGL(GetWrapV())));
    }
    void emitCompressed(Recorder& w, const void* src,
                        uint32_t internalFormat, uint32_t size) const {
        uint8_t* p = w.reserve(dgf::DrawPacketOpcode::CompressedTexImage2D);
        w.putU32(p, GL_TEXTURE_2D);
        w.putI32(p + 4, 0);
        w.putU32(p + 8, internalFormat);
        w.putI32(p + 12, width_);
        w.putI32(p + 16, height_);
        w.putI32(p + 20, 0);
        w.putU32(p + 24, size);
        w.putPtr(p + 28, w.pinData(src, size));
    }

    int16_t width_ = 0, height_ = 0;
    int minFilter_ = 0, magFilter_ = 0;  // 0 = NEAREST, non-zero = LINEAR
    int wrap_ = 0;                       // U low nibble, V high nibble
    int resident_ = 0;
    int class_ = 1;                      // +0x60 (1 plain, 2 EC1A)
    uint32_t name_ = 0;                  // +0x50
    uint32_t secondaryName_ = 0;         // +0x54 (EC1A alpha)
    uint32_t paletteName_ = 0;           // palette-lookup texture
    uint32_t internalFormat_ = 0;        // +0x58
    uint32_t pixelType_ = 0;             // +0x5c
    uint32_t alphaFormat_ = 0;           // EC1A secondary internal format
    uint32_t compressedSize_ = 0;
    RectS16 bounds_{};
    PointS16 center_{};
    bool hasBounds_ = false;
};

// ── ALMaterialParam (the object at ALMaterialImp +0x08) ─────────────────────
// GetShaderIndex (0x38fffc) reads three of its fields (original offsets):
//   +0x08 entriesPtr : a pointer to the array of light-entry pointers — the
//                      encoder tests *(entriesPtr) == null
//   +0x10 count      : int, the number of lights in the table
//   +0x24 uvOff      : a float2 UV offset (read when the +0x34 bit-2 test passes)
struct ALMaterialParam {
    const void* entriesPtr = nullptr;  // +0x08: light-entry pointer array base
    int  stride       = 0;             // +0x0c: byte stride between entries
    int  lightCount   = 0;             // +0x10: number of lights in the table
    // +0x14..0x23: (unknown fields)
    float uvOff[2] = {0.0f, 0.0f};     // +0x24: UV offset
    // +0x28..0x37: (unknown fields)
    float specularFactor = 0.0f;       // +0x38: if != 0, enable the specular colour

    // The entry at index i (0-based): *(entriesPtr + stride*i). GetShaderIndex
    // (0x38fffc) tests the FIRST entry (index 0) to decide the no-light case;
    // ApplyLight (0x3863e4) walks entries 1..3. Both read this same object.
    const void* entryAt(int i) const {
        return entriesPtr != nullptr
            ? *reinterpret_cast<const void* const*>(
                  reinterpret_cast<const unsigned char*>(entriesPtr) + stride * i)
            : nullptr;
    }
};

// ── ALMaterial (ALMaterialImp + ALMaterialImpGLES) ──────────────────────────
// The material resource: the 32-bit draw-state word (+0x0c), the texture
// array (+0x10), and the color (+0x20). The GLES subclass drives the
// draw-packet PRODUCER side. UseAll (0x386680) emits, in order:
//   ApplyTexture -> ApplyLight (static-state, NO packet — light arrays feed
//   the ALVertexList Draw path 0x38df00 as 0x11/0x1c/0x1b uniforms) ->
//   0x3f SetTest -> 0x40 SetBlend -> ApplyEtc.
//
// CONFIRMED byte-exact (decompiled; research/R-l2-4.md): the draw-packet
// emitters UseAll/ApplyTexture/ApplyTest/ApplyColor/ApplyEtc — their opcode,
// aux, payload, and order. The state-word setters below are the confirmed
// bit-mask writers.
//
// State word (initial 0xe000 = bits 13|14|15; base ctor 0x2a68b8):
//   bit8  alpha_test       SetAlphaTestEnable    0x2a7bec  (confirmed)
//   bit9  stencil_test     SetStencilTestEnable  0x2a7bcc  (confirmed)
//   bit13 color_write      SetColorWriteEnable   0x2a5bdc  (confirmed)
//   bit14 depth_write      SetZWriteEnable       0x2a5bfc  (confirmed)
//   bit15 depth_test       SetZTestEnable        0x2a5bec  (confirmed)
//   19-20 cull_mode        SetCullMode           0x2a5c0c  (confirmed; modes
//         0/1/2 used — mode 3 falls through to BACK per ApplyEtc's else)
//   bit21 fog              SetFogEnable          0x2a7c08  (confirmed)
//   bit22 stencil_write    SetStencilWriteEnable 0x2a7bdc  (confirmed)
//   24-27 tex_count        SetTexture            0x2a5aec  (confirmed)
//   28-31 blend_mode       0x40 emits state>>28 (confirmed EMIT); the native
//         WRITER of bits 28-31 is not yet traced — SetBlendMode is a clean-
//         room seam for the value the 0x40 packet carries. CONFIRM-PENDING.
class ALMaterial {
public:
    // base ctor 0x2a68b8: state 0xe000, all texture slots = DummyTexImp.
    ALMaterial() = default;

    // ── state-word setters (ALMaterialImp; bit-mask writes to +0x0c) ────────
    void SetZTestEnable(bool e)       { state_ = (state_ & ~0x8000u)    | (uint32_t)(e != 0) << 15; }
    void SetZWriteEnable(bool e)      { state_ = (state_ & ~0x4000u)    | (uint32_t)(e != 0) << 14; }
    void SetColorWriteEnable(bool e)  { state_ = (state_ & ~0x2000u)    | (uint32_t)(e != 0) << 13; }
    void SetStencilTestEnable(bool e) { state_ = (state_ & ~0x200u)     | (uint32_t)(e != 0) << 9; }
    void SetStencilWriteEnable(bool e){ state_ = (state_ & ~0x400000u)  | (uint32_t)(e != 0) << 22; }
    void SetAlphaTestEnable(bool e)   { state_ = (state_ & ~0x100u)     | (uint32_t)(e != 0) << 8; }
    void SetFogEnable(bool e)         { state_ = (state_ & ~0x200000u)  | (uint32_t)(e != 0) << 21; }
    // cull_mode (bits 19-20). The game uses 0/1/2; mode 3 is not observed but
    // falls through to BACK per ApplyEtc's else branch (confirmed logic).
    void SetCullMode(int mode)        { state_ = (state_ & ~0x180000u)  | (uint32_t)(mode & 3) << 19; }
    // blend_mode (bits 28-31). CLEAN-ROOM SEAM: the native writer of bits
    // 28-31 is not yet traced; the 0x40 packet EMITS state>>28 (confirmed).
    // This setter exists so the loader/tests can place the emitted value.
    // CONFIRM-PENDING: locate the original blend-mode writer.
    void SetBlendMode(int mode)       { state_ = (state_ & ~0xF0000000u)| (uint32_t)(mode & 0xF) << 28; }

    uint32_t StateWord() const { return state_; }
    // Restore the full +0x0c state word (the loader path: the word is a
    // single 32-bit field in the material record). The per-bit setters above
    // cover the traced writers; this covers the untraced bits (17-18 force
    // colorMode=2 in the shader-index encoder) and whole-word restore.
    void SetStateWord(uint32_t s) { state_ = s; }
    int CullMode() const { return (int)((state_ >> 19) & 3); }
    int BlendMode() const { return (int)((state_ >> 28) & 0xF); }
    // ── GetShaderIndex (0x38fffc) input fields (original offsets) ───────────
    // +0x20 material colour {r,g,b,a}; initialised to white.
    ALVector4 Color() const { return color_; }
    void SetColor(const ALVector4& c) { color_ = c; }
    // +0x1d color-mode override byte; 0xff = no override.
    uint8_t ColorModeOverride() const { return colorModeOverride_; }
    void SetColorModeOverride(uint8_t v) { colorModeOverride_ = v; }
    // +0x34 16-bit uv-off flag field; the encoder tests its bit 2.
    uint16_t UvOffFlag() const { return uvOffFlag_; }
    void SetUvOffFlag(uint16_t v) { uvOffFlag_ = v; }
    // +0x08 the param / light-table object.
    const ALMaterialParam* ParamTable() const { return param_; }
    void SetParamTable(const ALMaterialParam* p) { param_ = p; }

    // ── texture array (slots at +0x10+i*4; texCount = state bits 24-27) ─────
    // CONFIRMED: slots 0/1 (+0x10/+0x14) and the per-slot Use emission. Set-
    // Texture (0x2a5aec) indexes this+param*4+0x10 and its trailing-compact
    // logic reaches slots 2/3, so a 4-slot array is implied — but +0x18/+0x1c
    // ALIAS the caption/flags fields in the 0x38-byte layout. In practice
    // texCount <= 2. CONFIRM-PENDING: max texture index the loader uses.
    // A null slot is the DummyTexImp (bound as GL name 0). texCount invariant:
    // highest non-dummy slot + 1 (raise-on-fill / compact-on-clear, 0x2a5aec).
    int TexCount() const { return (int)((state_ >> 24) & 0xF); }
    ALTexture* Texture(int i) const { return (i >= 0 && i < 4) ? textures_[i] : nullptr; }
    void SetTexture(int index, ALTexture* tex) {
        if (index < 0 || index >= 4) return;
        textures_[index] = tex;
        int tc = 0;
        for (int i = 0; i < 4; ++i) if (textures_[i] != nullptr) tc = i + 1;
        state_ = (state_ & ~0x0F000000u) | (uint32_t)tc << 24;
    }

    // ── draw-packet emitters (ALMaterialImpGLES producer side) ──────────────
    // UseAll (0x386680): the per-material draw-state emission. The native
    // order is ApplyTexture -> ApplyLight -> 0x3f -> 0x40 -> ApplyEtc; the
    // four calls below are the PACKET emitters. ApplyLight (0x3863e4) is
    // static-state (no draw-packet work) — it updates the global light arrays
    // that the ALVertexList Draw path (0x38df00) emits as 0x11/0x1c/0x1b
    // uniform packets. So ApplyLight is a DEFERRED seam: it does not change
    // this packet stream, and it is modeled in the ALVertexList port.
    void UseAll(Recorder& w) const {
        ApplyTexture(w);
        ApplyTest(w);
        ApplyColor(w);
        ApplyEtc(w);
    }

    // ApplyTexture (0x386368): texCount = state bits 24-27. If 0: bind the
    // dummy (ActiveTexture GL_TEXTURE0 + BindTexture GL_TEXTURE_2D, name 0).
    // Else per slot i: texture[i]->Use(GL unit 0x84c0+i) (the ALTexture::Use
    // emits ActiveTexture + BindTexture; a null slot binds the dummy name).
    void ApplyTexture(Recorder& w) const {
        const int tc = TexCount();
        if (tc == 0) {
            w.addActiveTexture(GL_TEXTURE0);
            w.addBindTexture(GL_TEXTURE_2D, 0);
            return;
        }
        for (int i = 0; i < tc; ++i) {
            const ALTexture* t = (i < 4) ? textures_[i] : nullptr;
            if (t != nullptr) {
                t->Use(GL_TEXTURE0 + (uint32_t)i, w);
            } else {
                w.addActiveTexture(GL_TEXTURE0 + (uint32_t)i);
                w.addBindTexture(GL_TEXTURE_2D, 0);
            }
        }
    }

    // ApplyTest (0x3865dc): opcode 0x3f, aux = the 4-bit key packed from the
    // state word (bit0=depth_test15, bit1=depth_write14, bit2=stencil9,
    // bit3=stencil_write22). Confirmed from both UseAll and ApplyTest.
    void ApplyTest(Recorder& w) const {
        const uint32_t s = state_;
        const uint16_t key = (uint16_t)(((s >> 15) & 1)
            | (((s >> 14) & 1) << 1)
            | (((s >> 9) & 1) << 2)
            | (((s >> 22) & 1) << 3));
        w.addSetTest(key);
    }

    // ApplyColor (0x3867dc): opcode 0x40, aux = state>>28 (blend_mode 0..4).
    void ApplyColor(Recorder& w) const {
        w.addSetBlend((uint16_t)(state_ >> 28));
    }

    // ApplyEtc (0x386620): cull from state bits 19-20. mode 0 -> Disable
    // (GL_CULL_FACE); else Enable (GL_CULL_FACE) + CullFace(mode 2 ? FRONT_AND_
    // BACK 0x405 : BACK 0x404).
    void ApplyEtc(Recorder& w) const {
        const int cull = CullMode();
        if (cull == 0) {
            w.addDisable(GL_CULL_FACE);
        } else {
            w.addEnable(GL_CULL_FACE);
            w.addCullFace(cull == 2 ? GL_FRONT_AND_BACK : GL_BACK);
        }
    }

private:
    uint32_t state_ = 0xe000;      // +0x0c (init: color_write|depth_write|depth_test)
    ALTexture* textures_[4] = {nullptr, nullptr, nullptr, nullptr};  // +0x10
    ALVector4 color_ = {1.0f, 1.0f, 1.0f, 1.0f};  // +0x20 (init: white)
    uint8_t  colorModeOverride_ = 0xff;           // +0x1d (init: none)
    uint16_t uvOffFlag_ = 0;                      // +0x34
    const ALMaterialParam* param_ = nullptr;      // +0x08
};

// ── ALVertexListState (r9: Draw's THIRD argument, the state) ──────────────
// The state object Draw (0x38df00) passes as its third argument (r9).
// Distinct from ALVertexList (r6, the full vertex list) — a compact value
// struct cannot be both. R-l2-5 records at least two fields: +0x04 (a byte,
// set to 0 at Draw entry) and +0x3c (the alpha value). Modelled with a byte
// buffer + offset accessors (the original is 32-bit ARM; a native 64-bit
// struct would shift +0x3c). The GetShaderIndex inputs that used to live
// here now live on ALVertexList (r6) + ALVertexListQueries (the adapter).
struct ALVertexListState {
    static constexpr size_t kSize = 0x40;  // covers +0x04..+0x3c
    uint8_t raw_[kSize] = {};

    uint8_t field_0x04() const { return raw_[0x04]; }  // +0x04 (byte, =0 at entry)
    void setField_0x04(uint8_t v) { raw_[0x04] = v; }

    float alpha() const {                                     // +0x3c (alpha value)
        static_assert(0x3c + 4 <= kSize, "");
        float v;
        std::memcpy(&v, raw_ + 0x3c, 4);
        return v;
    }
    // +0x0c (3x4 world matrix, 12 floats) — the return of GetWorldMatrix
    // (vtable[0x78/4] @ 0x38f81c: `add r0, r1, #0xc; bx lr`). The Draw path
    // passes this pointer as the B operand to Mul44_34 (0x289e68). Spans
    // +0x0c..+0x3b (48 B), immediately before the alpha at +0x3c.
    const float* worldMatrix() const {
        static_assert(0xc + 12 * 4 <= kSize, "");
        return reinterpret_cast<const float*>(raw_ + 0xc);
    }
    void setWorldMatrix(const float m[12]) {
        static_assert(0xc + 12 * 4 <= kSize, "");
        std::memcpy(raw_ + 0xc, m, 12 * 4);
    }
    void setAlpha(float v) {
        static_assert(0x3c + 4 <= kSize, "");
        std::memcpy(raw_ + 0x3c, &v, 4);
    }
};

// ── ALVertexList (r6: the full vertex list, ALVertexListImpShaderIndexGLES) ──
// The raw fields the Draw path (0x38df00) and GetShaderIndex (0x38fffc) read
// from `this` (r6), at the original 32-bit offsets (R-l2-5). Modelled with
// fixed-width words — 32-bit address handles for the original's 4-byte
// pointers, uint8_t for byte fields — so the layout is host-width agnostic
// (a native 64-bit pointer layout would shift +0x40/+0x64/+0xd0). The vtable
// methods the paths call (view-matrix getter +0x78/4, +0x94/4, preLighting
// +0x14c/4, uvPresence +0x144/4) are opaque 32-bit handles the host resolves.
//
// GetShaderIndex's second arg is `this` (this object, r6), NOT the Draw state
// (r9). The GetShaderIndex inputs (+0x2f/+0xd0/+0xe4/+0xe5 + the two vtable
// queries) live HERE. ALVertexListState below is Draw's THIRD argument (r9),
// a distinct object (+0x04/+0x3c); it is not this.
// Byte-buffer model: the original is 32-bit ARM, so the data fields sit at
// fixed 32-bit offsets. A native C++ struct on a 64-bit host would shift
// +0x40/+0x64/+0xd0 (pointer width) and the byte fields (no padding to
// +0x2c/+0x34). So we store the raw bytes in a fixed-size buffer and expose
// offset accessors. The vtable slots (+0x78/+0x94/+0x144/+0x14c) are method
// pointers, NOT data — they are not stored here. The virtual-query results
// (preLighting, uvPresence) live in ALVertexListQueries (the explicit
// adapter), NOT in this buffer, so sizeof/offset guarantees hold.
struct ALVertexList {
    static constexpr size_t kSize = 0xf0;  // covers +0x0c..+0xe5
    uint8_t raw_[kSize] = {};

    // -- data-field accessors (original 32-bit offsets) --
    uint32_t drawMode() const { return rd32(0x0c); }            // +0x0c
    uint32_t indexBuffer() const { return rd32(0x10); }         // +0x10
    uint32_t indexCount() const { return rd32(0x14); }          // +0x14
    uint8_t  indexType() const { return raw_[0x2c]; }           // +0x2c
    uint8_t  normalType() const { return raw_[0x2d]; }          // +0x2d
    uint8_t  colorType() const { return raw_[0x2e]; }           // +0x2e
    uint8_t  uvType() const { return raw_[0x2f]; }              // +0x2f
    uint8_t  posOffset() const { return raw_[0x34]; }           // +0x34
    uint8_t  colorOffset() const { return raw_[0x35]; }         // +0x35
    uint8_t  uvOffset() const { return raw_[0x36]; }            // +0x36
    uint8_t  posStride() const { return raw_[0x37]; }           // +0x37
    uint8_t  normalStride() const { return raw_[0x38]; }        // +0x38
    uint8_t  colorStride() const { return raw_[0x39]; }         // +0x39
    uint8_t  uvStride() const { return raw_[0x3a]; }            // +0x3a
    uint32_t vertexData() const { return rd32(0x40); }          // +0x40
    uint32_t normalData() const { return rd32(0x44); }          // +0x44
    uint32_t colorData() const { return rd32(0x50); }           // +0x50
    uint32_t uvData() const { return rd32(0x54); }              // +0x54
    uint32_t drawIndexCount() const { return rd32(0x5c); }      // +0x5c
    ALMatrix44 modelMatrix() const {                         // +0x64..+0xa3 (16 floats)
        static_assert(0x64 + 64 <= kSize, "");
        ALMatrix44 m{};
        std::memcpy(&m, raw_ + 0x64, 64);
        return m;
    }
    uint32_t vertexData2() const { return rd32(0xb0); }         // +0xb0
    uint32_t field_0xd0() const { return rd32(0xd0); }          // +0xd0
    int16_t  stride_0xd4() const {                              // +0xd4 (int16)
        int16_t v;
        std::memcpy(&v, raw_ + 0xd4, 2);
        return v;
    }
    uint8_t  drawBindGate() const { return raw_[0xd9]; }        // +0xd9
    uint8_t  field_0xe4() const { return raw_[0xe4]; }          // +0xe4
    uint8_t  field_0xe5() const { return raw_[0xe5]; }          // +0xe5

    // -- writers (for the host to populate from live state) --
    void setDrawMode(uint32_t v) { wr32(0x0c, v); }
    void setIndexBuffer(uint32_t v) { wr32(0x10, v); }
    void setIndexCount(uint32_t v) { wr32(0x14, v); }
    void setIndexType(uint8_t v) { raw_[0x2c] = v; }
    void setNormalType(uint8_t v) { raw_[0x2d] = v; }
    void setColorType(uint8_t v) { raw_[0x2e] = v; }
    void setUvType(uint8_t v) { raw_[0x2f] = v; }
    void setPosOffset(uint8_t v) { raw_[0x34] = v; }
    void setColorOffset(uint8_t v) { raw_[0x35] = v; }
    void setUvOffset(uint8_t v) { raw_[0x36] = v; }
    void setPosStride(uint8_t v) { raw_[0x37] = v; }
    void setNormalStride(uint8_t v) { raw_[0x38] = v; }
    void setColorStride(uint8_t v) { raw_[0x39] = v; }
    void setUvStride(uint8_t v) { raw_[0x3a] = v; }
    void setVertexData(uint32_t v) { wr32(0x40, v); }
    void setNormalData(uint32_t v) { wr32(0x44, v); }
    void setColorData(uint32_t v) { wr32(0x50, v); }
    void setUvData(uint32_t v) { wr32(0x54, v); }
    void setDrawIndexCount(uint32_t v) { wr32(0x5c, v); }
    void setModelMatrix(const ALMatrix44& m) {
        static_assert(0x64 + 64 <= kSize, "");
        std::memcpy(raw_ + 0x64, &m, 64);
    }
    void setVertexData2(uint32_t v) { wr32(0xb0, v); }
    void setField_0xd0(uint32_t v) { wr32(0xd0, v); }
    void setStride_0xd4(int16_t v) { std::memcpy(raw_ + 0xd4, &v, 2); }
    void setDrawBindGate(uint8_t v) { raw_[0xd9] = v; }
    void setField_0xe4(uint8_t v) { raw_[0xe4] = v; }
    void setField_0xe5(uint8_t v) { raw_[0xe5] = v; }

private:
    uint32_t rd32(size_t off) const {
        uint32_t v;
        std::memcpy(&v, raw_ + off, 4);
        return v;
    }
    void wr32(size_t off, uint32_t v) {
        std::memcpy(raw_ + off, &v, 4);
    }
};

// ── ALVertexListQueries: explicit adapter for the vtable query results ──
// The two vtable queries GetShaderIndex reads from `this` (r6) are NOT data
// fields — they are method calls on the live object. The host resolves them
// and stores them here, keeping them OUTSIDE the byte-layout buffer so
// ALVertexList's sizeof/offset guarantees are not defeated.
struct ALVertexListQueries {
    bool preLighting = false;  // vtable[0x14c/4]() != 0
    int  uvPresence  = 0;      // vtable[0x144/4](0)
};

// ALMaterialImpGLES::LightCount (original 0x75005e04, .bss): the active-light
// count set by ApplyLight (0x3863e4); read by GetShaderIndex. Modelled as a
// namespace-scope global the ApplyLight port writes.
inline int g_alLightCount = 0;

// ALColorUM::White (original 0x730011f0) / ALVector2UM::Zero (0x73003638):
// the reference white colour and zero vector the encoder compares against.
// Both live in .bss (zero in the image); White is the reference white
// (1,1,1,1), Zero the (0,0) vector.
inline const ALVector4 kALWhite   = {1.0f, 1.0f, 1.0f, 1.0f};
inline const float     kALZero[2] = {0.0f, 0.0f};

// ALMaterialImpGLES light arrays (original .bss): the three 48-byte per-light
// arrays ApplyLight (0x3863e4) fills and the ALVertexList Draw path (0x38df00)
// reads as 0x11/0x1c/0x1b uniforms. Each is 3 elements of 16 bytes (4 floats);
// ApplyLight writes 3 floats (dir), 4 (colour), 4 (specular) into element i,
// leaving the dir element's 4th slot at the cleared 0.
inline ALVector4 g_alLightDirArray[3]      = {};
inline ALVector4 g_alLightColorArray[3]    = {};
inline ALVector4 g_alLightSpecularArray[3] = {};

// ── ApplyLight (0x3863e4) input structures ─────────────────────────────────
// Offsets verified against the Ghidra decompile (2026-08-22). The colour path
// is a three-level chain: LightEntry+0x70 -> ColorObj; ColorObj+0x14 ->
// ColorDesc; ColorDesc+0x1c bit2 selects the colour block (ColorDesc+0x20+0x10)
// over ALColorUM::White.

// The colour descriptor (at ColorObj+0x14).
struct ALLightColorDesc {
    // +0x00..0x1b: (unknown)
    uint8_t flag = 0;                    // +0x1c: bit2 (0x04) = custom colour block
    // +0x1d..0x1f: (padding)
    const uint8_t* colorBlock = nullptr; // +0x20: 16-byte block (colour at +0x10)
};

// The colour object (at LightEntry+0x70).
struct ALLightColorObj {
    // +0x00..0x13: (unknown)
    const ALLightColorDesc* colorDesc = nullptr;  // +0x14
};

// The per-light entry (pointed to by the table's entries).
struct ALLightEntry {
    // +0x00..0x53: (unknown)
    const ALMatrix* matrix = nullptr;     // +0x54: light matrix (virtual getter in orig)
    // +0x58..0x6f: (unknown)
    const ALLightColorObj* colorObj = nullptr;  // +0x70
    ALVector dir = {};                    // +0x78: the light direction
    // +0x84..0x87: (unknown)
    ALVector4 specular = {};              // +0x88: the light specular (16 bytes)
};

// ALMaterialImpGLES::ApplyLight (0x3863e4, size 0x2b0): transform up to three
// light directions into the global light arrays and record the active light
// count. Does NOT queue draw-packet work (the arrays feed the ALVertexList
// Draw path 0x38df00 as 0x11/0x1c/0x1b uniforms).
//
// The table (ALMaterialImp +0x08) keeps entryAt(0) as a header; the loop walks
// uVar5 = 1..3 (while uVar5 < lightCount), processing entryAt(uVar5) if
// non-null:
//   dir  = -normalize(transform(dir, matrix-with-translation-cleared))
//   colour = (desc->flag bit2) ? *(desc->colorBlock + 0x10) : White
//   specular = (specularFactor != 0) ? entry->specular : (cleared 0)
inline void ApplyLight(const ALMaterialParam* table) {
    for (int i = 0; i < 3; ++i) g_alLightDirArray[i]      = ALVector4{};
    for (int i = 0; i < 3; ++i) g_alLightColorArray[i]    = ALVector4{};
    for (int i = 0; i < 3; ++i) g_alLightSpecularArray[i] = ALVector4{};

    int outIdx = 0;
    for (uint32_t uVar5 = 1; uVar5 <= 3; ++uVar5) {
        if (uVar5 < (uint32_t)table->lightCount) {
            const ALLightEntry* light =
                reinterpret_cast<const ALLightEntry*>(table->entryAt((int)uVar5));
            if (light != nullptr) {
                // dir = -normalize(transform(dir, M no-translation))
                ALVector4 v{};
                vector4Assign(v, light->dir);            // v = {dir.x, dir.y, dir.z, 1}
                ALMatrix m;
                sceVu0CopyMatrix(m, *light->matrix);     // m = the light matrix
                clearTranslation(m);                     // zero the translation column
                vector4Transform34(v, m);                // v = m * v (3x4, v.w kept)
                v.v[3] = 0.0f;                           // v.w = 0
                vector4Normalize(v, v);                  // normalize (4-float)
                vector4Scaling2(v, -1.0f);               // v = -v
                vectorAssign4(*reinterpret_cast<ALVector*>(&g_alLightDirArray[outIdx]), v);

                // colour (16 bytes = 4 floats)
                const ALLightColorDesc* desc = light->colorObj->colorDesc;
                const uint8_t* src = (desc->flag & 0x04u)
                    ? (desc->colorBlock + 0x10)
                    : reinterpret_cast<const uint8_t*>(&kALWhite);
                uint8_t* cd = reinterpret_cast<uint8_t*>(g_alLightColorArray[outIdx].v);
                for (int k = 0; k < 16; ++k) cd[k] = src[k];

                // specular (only when the table's specular factor is non-zero)
                if (table->specularFactor != 0.0f) {
                    g_alLightSpecularArray[outIdx] = light->specular;
                }
                ++outIdx;
            }
        }
    }
    g_alLightCount = outIdx;
}

// ALDefaultShaderImpGLES::GetShaderIndex (0x38fffc) — the 576-domain (vert,
// frag) variant index the ALVertexList Draw path (0x38df00) selects.
//
// Derives the seven compact shader axes from material + vertex-list state and
// folds them through the original's exact arithmetic (verified byte-exact
// against the ARM assembly at 0x3900ec-0x390106). The fold is the SAME nested
// product as the 0x391c18 7-axis helper (DGFDefaultShaderGLES::GetShaderIndex,
// dgf_default_shader.h:136); this 3-arg form just derives the axes inline
// instead of taking them as explicit parameters. The state-word mapping
// (a3 = bit8, a4 = bit21) is specific to this form.
//
//   a1 texture : 0 (dummy) / 1 (plain) / 4 (EC1A, format class 2)
//                [dead branch: vertex+0xe5 != 0 -> 7 or 10]
//   a2 color   : 1 (lit/pre-lit or non-white rgb) / 0 (white, opaque) /
//                2 (state bits 17-18 set, or +0x1d override != 0xff)
//   a3 bit8    : (state >> 8)  & 1   (alpha_test)
//   a4 bit21   : (state >> 21) & 1   (fog)
//   a5 f0xd0   : vertex-list +0xd0
//   a6 lighting: 0 (no light path) / 1 (light path active)
//   a7 uv      : 0 / 1 / 2 (uv-offset mode)
inline uint32_t GetShaderIndex(const ALMaterial& mat, const ALVertexList& vl,
                               const ALVertexListQueries& q,
                               int lightCount = g_alLightCount) {
    const uint32_t state = mat.StateWord();
    const uint32_t a5 = vl.field_0xd0();

    // Texture slot 0 (a null slot is the original's DummyTexImp).
    const ALTexture* tex = mat.Texture(0);

    // Lighting decision -> a6 (lighting) + bVar9 (the lit/pre-lit flag).
    //   no-light when: uvPresence == 0  OR  (LightCount == 0 AND
    //                 (tableCount == 0 OR firstLightEntry == null))
    const ALMaterialParam* p = mat.ParamTable();
    const bool hasLights = (lightCount != 0) ||
        (p != nullptr && (p->lightCount != 0 && p->entryAt(0) != nullptr));
    bool bVar9;
    uint32_t lighting;
    if (q.uvPresence == 0 || !hasLights) {
        bVar9 = q.preLighting;
        lighting = 0;
    } else {
        lighting = 1;
        bVar9 = true;
    }

    // Texture mode (a1).
    uint32_t texMode, texDead;
    if (tex == nullptr) {
        texMode = 0; texDead = 0;
    } else if (tex->FormatClass() == 2) {
        texMode = 4; texDead = 10;
    } else {
        texMode = 1; texDead = 7;
    }
    if (vl.field_0xe5() != 0) texMode = texDead;

    // Color mode (a2).
    const ALVector4& c = mat.Color();
    uint32_t colorMode;
    if (bVar9 || c.v[0] != kALWhite.v[0] || c.v[1] != kALWhite.v[1] ||
        c.v[2] != kALWhite.v[2]) {
        colorMode = 1;
    } else {
        colorMode = (c.v[3] != kALWhite.v[3]) ? 1u : 0u;
    }
    if ((state & 0x30000) == 0) {
        if (mat.ColorModeOverride() != 0xff) colorMode = 2;
    } else {
        colorMode = 2;
    }

    // UV mode (a7).
    uint32_t uvMode;
    if (vl.field_0xe4() == 0) {
        // Original: ldrh r0,[mat,#0x34]; lsls r0,r0,#29; test N — i.e. bit 2
        // of the 16-bit field at +0x34 selects whether to read the uvOff from
        // the param table (else the zero vector).
        const float* uvOff = kALZero;
        if ((int32_t)((uint32_t)mat.UvOffFlag() << 29) < 0) {
            if (p != nullptr) uvOff = p->uvOff;
        }
        if (uvOff[0] == kALZero[0] && uvOff[1] == kALZero[1]) {
            uvMode = ((vl.uvType() & 0xf) == 4) ? 0u : 2u;
        } else {
            uvMode = 1;
        }
    } else {
        uvMode = 1;
    }

    // Fold the seven axes through the original 0x38fffc's exact arithmetic
    // (byte-exact, verified against the ARM assembly at 0x3900ec-0x390106):
    //   a6 + (bit21 + (bit8 + (a2 + (a1 + a7) * 3) * 2) * 2) * 3 + a5) * 2
    // bit8 = (state >> 8) & 1 (alpha test); bit21 = (state >> 21) & 1 (fog).
    // bit21 (a4) sits INSIDE the *3 group (coefficient 6) — the SAME fold as
    // the 0x391c18 helper, whose a4 is likewise inside the *3 group
    // (coefficient 6; see dgf_default_shader.h:136). The two are identical.
    const uint32_t bit8 = (state >> 8) & 1;
    const uint32_t bit21 = (state >> 21) & 1;
    return lighting +
        ((bit21 + (bit8 + (colorMode + (texMode + uvMode) * 3) * 2) * 2) * 3 +
         a5) * 2;
}

// ── ALShaderProgram (ALShaderImpGLES 0x390da8 / ALDefaultShaderImpGLES) ──────
// The L2 shader-program manager. Owns the L1 ported default-shader subsystem
// (DGFDefaultShaderGLES, src/render/dgf_default_shader.h) plus the per-variant
// program cache the original's SetupShader (0x3e) consults.
//
// ALShaderImpGLES::SetupShader (0x390da8, the 0x3e draw-packet opcode):
//   1. Fast path: if programs[index] != 0 (already compiled), return with NO
//      GL calls (the decompile's early-out on the non-zero cache slot).
//   2. Otherwise Lock, double-check the cache, call the derived
//      DoSetupShader(index) (ALDefaultShaderImpGLES 0x391ce8 -> the MakeShader
//      compile+link GL sequence), store the new program in the cache, Unlock.
//   No UseProgram (that is a separate draw-packet opcode).
//
// The ONLY change from the original (per the task): the GL entry points are
// injected (DGFShaderGL) so the compile pipeline runs headless (the ctest) and
// on the desktop GL backend. The cache semantics (compile once per variant,
// reuse) and the lock are preserved.
class ALShaderProgram {
public:
    static constexpr uint32_t kVariantSlots = 576;  // the 576-domain slot count

    ALShaderProgram() { programs_.assign(kVariantSlots, 0); }

    // The L1 ported default-shader subsystem (GLSL source + variant selection).
    const DGFDefaultShaderGLES& shaders() const { return shaders_; }
    DGFDefaultShaderGLES& shaders() { return shaders_; }

    // Bind the GL entry points for the compile pipeline (DGFShaderGL). Resets
    // the program cache (a new GL context = fresh programs, matching the
    // original's per-context program table).
    void bindGL(const DGFShaderGL& gl) {
        gl_ = gl;
        programs_.assign(kVariantSlots, 0);
    }

    // ALShaderImpGLES::SetupShader (0x3e): the cached fast path returns the
    // existing program with NO GL calls; otherwise the MakeShader GL sequence
    // (glCreateProgram -> vertex(0x8B31) -> fragment(0x8B30) -> link) is
    // issued via the injected GL, the program is cached, and the lock is
    // released. Returns the program handle (0 when the slot is out of range or
    // the compile produced no program — the cache slot stays 0 so it retries).
    uint32_t setupShader(uint32_t index) {
        if (index >= programs_.size()) return 0;
        if (programs_[index] != 0) return programs_[index];  // cached: no GL
        std::lock_guard<std::mutex> lk(lock_);
        if (programs_[index] != 0) return programs_[index];  // double-check
        programs_[index] = shaders_.DoSetupShader(index, gl_);
        return programs_[index];
    }

    uint32_t program(uint32_t index) const {
        return index < programs_.size() ? programs_[index] : 0;
    }
    bool hasProgram(uint32_t index) const { return program(index) != 0; }
    uint32_t variantSlots() const { return kVariantSlots; }

    // True once bindGL has been called with a live (or recording) GL backend.
    // The on-screen sink checks this before driving SetupShader so a
    // no-GL-context path is a clean no-op.
    bool isBound() const { return gl_.glCreateProgram != nullptr; }

private:
    DGFDefaultShaderGLES shaders_;
    DGFShaderGL gl_;
    std::vector<uint32_t> programs_;
    std::mutex lock_;
};

// ── ShaderProgramBackend: the draw-path wiring for the ported shaders ───────
// The GLBackend the draw path (Executor, src/graphics/drawlist.h) dispatches
// to with the ported default shaders wired in. It owns an ALShaderProgram and
// drives it on SetupShader (0x3e), exactly as the original's draw-packet
// executor calls ALShaderImpGLES::SetupShader. Inherits TraceBackend so the
// surrounding draw calls are recorded for byte-exact verification; the
// MakeShader compile+link GL calls are recorded through the ALShaderProgram's
// injected DGFShaderGL (the ctest binds a recording stub; the desktop backend
// binds the real GL entry points).
class ShaderProgramBackend : public TraceBackend {
public:
    ALShaderProgram& shaders() { return shaders_; }
    const ALShaderProgram& shaders() const { return shaders_; }

    // ALShaderImpGLES::SetupShader (0x3e): drive the ported shaders (the cached
    // fast path, or the MakeShader GL sequence through the injected GL). No
    // UseProgram (separate opcode). No "SetupShader" record — the original
    // emits only the MakeShader GL calls, which go through the DGFShaderGL.
    void SetupShader(uint32_t s) override { shaders_.setupShader(s); }

private:
    ALShaderProgram shaders_;
};

// ── ShaderWorkEntry (model-table entry, the struct pointed to by
//    *(DrawBind+0xec + DrawBind+0xf0 * r10)) ──────────────────────────────
// The Draw path reads flag words and uniform-loc pointers from this entry.
// All gates are RAW-BIT tests on the integer flag words (NOT float sign):
//   tested_bit = 31 - lsls_shift.
// Modelled with a byte buffer + offset accessors (32-bit ARM offsets).
struct ShaderWorkEntry {
    static constexpr size_t kSize = 0x90;  // covers +0x4..+0x88
    uint8_t raw_[kSize] = {};

    // +0x84: flag word. bit7=0x30 gate, bit1=0x13 gate, bit11=0x38 gate,
    // bit19=0x0f alpha gate, bit24=texture-0x37 gate.
    uint32_t flags_0x84() const { return rd32(0x84); }
    void setFlags_0x84(uint32_t v) { wr32(0x84, v); }

    // +0x88: attr flag word. bit1=normal-attr 0x31, bit2=uv-default 0x34,
    // bit3=colour-attr 0x31.
    uint32_t attrFlags_0x88() const { return rd32(0x88); }
    void setAttrFlags_0x88(uint32_t v) { wr32(0x88, v); }

    // Uniform-loc pointer fields (P2V in the original; stored as raw u32 here).
    uint32_t loc_0x04() const { return rd32(0x4); }    // first 0x37 loc
    uint32_t loc_0x30() const { return rd32(0x30); }   // 0x38 normal-matrix loc
    uint32_t loc_0x54() const { return rd32(0x54); }   // fog 0x11 loc
    uint32_t loc_0x58() const { return rd32(0x58); }   // fog 0x1c loc
    uint32_t loc_0x60() const { return rd32(0x60); }   // 0x1b eye-pos loc
    uint32_t loc_0x64() const { return rd32(0x64); }   // second 0x37 loc
    uint32_t loc_0x68() const { return rd32(0x68); }   // 0x31 pos-attr loc
    uint32_t loc_0x6c() const { return rd32(0x6c); }   // 0x31 normal-attr loc
    uint32_t loc_0x70() const { return rd32(0x70); }   // 0x31 uv-attr loc
    uint32_t loc_0x74() const { return rd32(0x74); }   // 0x31 colour-attr loc

    void setLoc_0x04(uint32_t v) { wr32(0x4, v); }
    void setLoc_0x30(uint32_t v) { wr32(0x30, v); }
    void setLoc_0x54(uint32_t v) { wr32(0x54, v); }
    void setLoc_0x58(uint32_t v) { wr32(0x58, v); }
    void setLoc_0x60(uint32_t v) { wr32(0x60, v); }
    void setLoc_0x64(uint32_t v) { wr32(0x64, v); }
    void setLoc_0x68(uint32_t v) { wr32(0x68, v); }
    void setLoc_0x6c(uint32_t v) { wr32(0x6c, v); }
    void setLoc_0x70(uint32_t v) { wr32(0x70, v); }
    void setLoc_0x74(uint32_t v) { wr32(0x74, v); }

private:
    uint32_t rd32(size_t off) const {
        uint32_t v; std::memcpy(&v, raw_ + off, 4); return v;
    }
    void wr32(size_t off, uint32_t v) {
        std::memcpy(raw_ + off, &v, 4);
    }
};

// ── DrawMaterialInfo (ALMaterialImp fields the Draw path reads) ───────────
// The Draw path reads these from the material (r8). Modelled with a byte
// buffer + offset accessors (32-bit ARM offsets).
struct DrawMaterialInfo {
    static constexpr size_t kSize = 0x34;  // covers +0x0..+0x30
    uint8_t raw_[kSize] = {};

    // +0x0: vtable pointer (opaque handle)
    uint32_t vtable() const { return rd32(0x0); }
    void setVtable(uint32_t v) { wr32(0x0, v); }

    // +0x8: sub-object pointer (fog colour source base)
    uint32_t subObject_0x08() const { return rd32(0x8); }
    void setSubObject_0x08(uint32_t v) { wr32(0x8, v); }

    // +0xc: flag word. bit21 = fog path gate.
    uint32_t flags_0x0c() const { return rd32(0xc); }
    void setFlags_0x0c(uint32_t v) { wr32(0xc, v); }

    // +0x10: skip-gate pointer (0 → main path; non-zero → vtable calls)
    uint32_t skipGate_0x10() const { return rd32(0x10); }
    void setSkipGate_0x10(uint32_t v) { wr32(0x10, v); }

    // +0x20: fog colour pointer (4 floats: r, g, b, a)
    uint32_t fogColourPtr_0x20() const { return rd32(0x20); }
    void setFogColourPtr_0x20(uint32_t v) { wr32(0x20, v); }

    // +0x30: DrawBind pointer (0 → default-shader path)
    uint32_t drawBind_0x30() const { return rd32(0x30); }
    void setDrawBind_0x30(uint32_t v) { wr32(0x30, v); }

private:
    uint32_t rd32(size_t off) const {
        uint32_t v; std::memcpy(&v, raw_ + off, 4); return v;
    }
    void wr32(size_t off, uint32_t v) {
        std::memcpy(raw_ + off, &v, 4);
    }
};
}  // namespace gfx
}  // namespace dgf
