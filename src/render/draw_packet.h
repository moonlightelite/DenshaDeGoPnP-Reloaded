// draw_packet.h — Deferred draw-packet system (clean-room implementation of
// the ALDrawPacketGLES architecture recovered in BLOCK_J_RENDERING.md J17/J18).
// Spec: BLOCK_J_RENDERING.md J17 (full opcode table 0x00-0x41, live-confirmed),
//       J18 (job-pool producers + single render-thread consumer), PORTING_SPEC §4.2.
//
// This is NEW code written against the spec, not decompiled C.
//
// Architecture implemented (matches the live gdb trace):
//
//   producers (game logic + ALJobPool worker threads)
//     └─ DrawPacketWriter: AddWriteWork(opcode, payload) ──► packet buffer
//          └─ submission order tagged via opcode 0x3D (LastPacketOrder)
//               └─ DrawPacketExecutor::execPackets(...)   ← single consumer
//                    └─ DrawCommandSink (GL backend)      ← the only GL touch
//
// The binary's own renderer (ALDrawPacketGLES::ExecPacketMain, 0x393c74) replays
// a flat byte stream of {opcode, payload} records on the dedicated render thread;
// every record maps 1:1 to a GLES2 call (table below). The clean-room mirrors
// the wire format and the opcode table exactly, and routes the re-implementation's
// rendering through the same producer → buffer → single-consumer structure.
//
// Wire format (clean-room, self-describing payload sizes):
//   record = [u8 opcode][u16 payloadSize][payload bytes]
//   total record size = 4 + payloadSize; the J17 "Packet size" column in the
//   doc counts the full record INCLUDING the 4-byte header (e.g. 0x00 glEnable
//   = 8 total = 4 header + 4 payload), so payloadSizes below are
//   (documented_total − 4).

#pragma once

// GL enum values the packet layer uses (the tests are header-only consumers
// without the GL headers).
#ifndef GL_TEXTURE_2D
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_RGB 0x1907
#ifndef GL_RED
#define GL_RED 0x1903
#endif
#define GL_UNSIGNED_BYTE 0x1401
#define GL_ARRAY_BUFFER 0x8892
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_TRIANGLES 0x0004
#define GL_FRAMEBUFFER 0x8D40
#endif

#include <chrono>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <map>
#include <vector>

// Pointer payloads are stored at native width. The original 32-bit binary used
// 4-byte pointer fields (matches the documented J17 record sizes); the
// clean-room records the same opcodes but writes sizeof(void*)-wide pointers so
// the same packet stream works on 64-bit hosts. Records whose payload is
// pointer-free keep the exact J17 sizes; pointer-carrying records grow by
// (sizeof(void*) - 4) bytes and are handled with kPtrSize below.
static constexpr size_t kPtrSize = sizeof(void*);

namespace dgf {

// ── Opcode table (BLOCK_J_RENDERING.md J17, recovered from the ALDrawPacketGLES
//    ExecPacketMain 0x393c74 switch). Wire record = [u8 opcode][u16 payloadSize]
//    [payload]; payloadSize here counts the bytes after the 4-byte header,
//    i.e. documented record − 4. Pointer-carrying records use kPtrSize.
enum class DrawPacketOpcode : uint8_t {
    Enable                = 0x00,  // glEnable                 [live]
    Disable               = 0x01,  // glDisable                [live]
    EnableVertexAttribArray = 0x02, // glEnableVertexAttribArray
    DisableVertexAttribArray = 0x03, // glDisableVertexAttribArray
    BindTexture           = 0x04,  // glBindTexture            [live]
    ActiveTexture         = 0x05,  // glActiveTexture
    CullFace              = 0x06,  // glCullFace
    BlendEquation         = 0x07,  // glBlendEquation
    BlendEquationSeparate = 0x08,  // glBlendEquationSeparate
    BlendFunc             = 0x09,  // glBlendFunc
    BlendFuncSeparate     = 0x0A,  // glBlendFuncSeparate
    DeleteTextures        = 0x0B,  // glDeleteTextures        [live]
    GenTextures           = 0x0C,  // glGenTextures           [live]
    TexParameteri         = 0x0D,  // glTexParameteri         [live]
    TexParameterf         = 0x50,  // glTexParameterf         [live]
    TexImage2D            = 0x0E,  // glTexImage2D            [live]
    Uniform1f             = 0x0F,  // glUniform1f             [live]
    Uniform1i             = 0x10,  // glUniform1i
    Uniform2f             = 0x11,  // glUniform2f             [live]
    Uniform3f             = 0x12,  // glUniform3f
    Uniform4f             = 0x13,  // glUniform4f
    DeleteProgram         = 0x14,  // glDeleteProgram
    DeleteShader          = 0x15,  // glDeleteShader
    CompressedTexImage2D  = 0x16,  // glCompressedTexImage2D
    TexSubImage2D         = 0x17,  // glTexSubImage2D
    UseProgram            = 0x18,  // glUseProgram (cached)
    Uniform1iv            = 0x19,  // glUniform1iv
    Uniform2fv            = 0x1A,  // glUniform2fv
    Uniform3fv            = 0x1B,  // glUniform3fv            [live]
    Uniform4fv            = 0x1C,  // glUniform4fv            [live]
    GetIntegerv           = 0x1D,  // glGetIntegerv
    GenFramebuffers       = 0x1E,  // glGenFramebuffers       [live, FBO init]
    BindFramebuffer       = 0x1F,  // glBindFramebuffer       [live, FBO init]
    FramebufferTexture2D  = 0x20,  // glFramebufferTexture2D  [live, FBO init]
    GenRenderbuffers      = 0x21,  // glGenRenderbuffers      [live, FBO init]
    BindRenderbuffer      = 0x22,  // glBindRenderbuffer      [live, FBO init]
    RenderbufferStorage   = 0x23,  // glRenderbufferStorage   [live, FBO init]
    FramebufferRenderbuffer = 0x24, // glFramebufferRenderbuffer [live, FBO init]
    Viewport              = 0x25,  // glViewport              [live]
    ClearColor            = 0x26,  // glClearColor            [live]
    ClearStencil          = 0x27,  // glClearStencil
    Clear                 = 0x28,  // glClear                 [live]
    Scissor               = 0x29,  // glScissor
    GenBuffers            = 0x2A,  // glGenBuffers
    DeleteBuffers         = 0x2B,  // glDeleteBuffers
    BindBuffer            = 0x2C,  // glBindBuffer
    BufferData            = 0x2D,  // glBufferData
    UniformMatrix4fv      = 0x2E,  // glUniformMatrix4fv      [live]
    UniformMatrix3fv      = 0x2F,  // glUniformMatrix3fv
    UniformMatrix2fv      = 0x30,  // glUniformMatrix2fv
    VertexAttribPointer   = 0x31,  // glVertexAttribPointer   [live]
    VertexAttrib4f        = 0x32,  // glVertexAttrib4f
    VertexAttrib3f        = 0x33,  // glVertexAttrib3f
    VertexAttrib2f        = 0x34,  // glVertexAttrib2f
    DrawElements          = 0x35,  // glDrawElements          [live]
    DrawArrays            = 0x36,  // glDrawArrays
    UniformMatrix4fvSingle = 0x37, // glUniformMatrix4fv (1, transpose=0)  [live]
    UniformMatrix3fvSingle = 0x38, // glUniformMatrix3fv (1, transpose=0)  [live]
    UniformMatrix2fvSingle = 0x39, // glUniformMatrix2fv (1, transpose=0)
    SwapBuffers           = 0x3A,  // eglSwapBuffers + reset caches        [live]
    EndOfFrame            = 0x3B,  // end-of-frame marker, no GL call      [live]
    CurrentOrder          = 0x3C,  // CurrentOrder = 1 (queue advance)     [live]
    LastPacketOrder       = 0x3D,  // LastPacketOrder = param              [live, jobs]
    SetupShader           = 0x3E,  // ALShaderImpGLES::SetupShader
    SetTest               = 0x3F,  // ALMaterialImpGLES::SetTest (cached)  [live]
    SetBlend              = 0x40,  // ALMaterialImpGLES::SetBlend (cached)
    SetDrawBindIndexData  = 0x41,  // ALScreenImpGLES::SetDrawBindIndexData
    DepthMask             = 0x42,  // glDepthMask (clean-room addition: the depth-write half of ALMaterialImpGLES::SetTest, which the original's trace shows as glDepthMask)
};

// Payload sizes (bytes) per opcode = wire payload (record − 4-byte header).
// Pointer fields are stored at native width (kPtrSize): on 64-bit hosts the
// pointer-carrying records below exceed the documented J17 sizes (which were
// measured on the 32-bit ARM binary) by (kPtrSize − 4) bytes. Sizes follow the
// J17 opcode table exactly; only the byte width of pointer payloads differs.
struct DrawPacketSizes {
    static constexpr uint16_t payload(DrawPacketOpcode op) {
        switch (op) {
            case DrawPacketOpcode::Enable:                 return 4;  // cap
            case DrawPacketOpcode::Disable:                return 4;  // cap
            case DrawPacketOpcode::EnableVertexAttribArray: return 4; // index
            case DrawPacketOpcode::DisableVertexAttribArray: return 4; // index
            case DrawPacketOpcode::ActiveTexture:          return 4;  // unit
            case DrawPacketOpcode::CullFace:               return 4;  // mode
            case DrawPacketOpcode::DepthMask:              return 4;  // flag
            case DrawPacketOpcode::BlendEquation:          return 4;  // mode
            case DrawPacketOpcode::DeleteTextures:         return 4;  // n only (doc record 8: no ptr field)
            case DrawPacketOpcode::Uniform1f:              return 8;  // loc, f
            case DrawPacketOpcode::Uniform1i:              return 8;  // loc, i
            case DrawPacketOpcode::DeleteProgram:          return 4;  // program
            case DrawPacketOpcode::DeleteShader:           return 4;  // shader
            case DrawPacketOpcode::UseProgram:             return 4;  // program
            case DrawPacketOpcode::GetIntegerv:            return 4 + static_cast<uint16_t>(kPtrSize);  // pname, ptr(addr)
            case DrawPacketOpcode::DeleteBuffers:          return 4;  // n only (doc record 8: no ptr field)
            case DrawPacketOpcode::ClearStencil:           return 4;  // s
            case DrawPacketOpcode::Clear:                  return 4;  // mask
            case DrawPacketOpcode::UniformMatrix4fv:       return 8 + static_cast<uint16_t>(kPtrSize);  // loc, count, ptr(addr)
            case DrawPacketOpcode::UniformMatrix3fv:       return 8 + static_cast<uint16_t>(kPtrSize);  // loc, count, ptr(addr)
            case DrawPacketOpcode::UniformMatrix2fv:       return 8 + static_cast<uint16_t>(kPtrSize);  // loc, count, ptr(addr)
            case DrawPacketOpcode::Uniform1iv:             return 4 + static_cast<uint16_t>(kPtrSize);  // loc, ptr(addr)
            case DrawPacketOpcode::Uniform2fv:             return 4 + static_cast<uint16_t>(kPtrSize);  // loc, ptr(addr)
            case DrawPacketOpcode::Uniform3fv:             return 4 + static_cast<uint16_t>(kPtrSize);  // loc, ptr(addr)
            case DrawPacketOpcode::Uniform4fv:             return 4 + static_cast<uint16_t>(kPtrSize);  // loc, ptr(addr)

            // 12-byte records
            case DrawPacketOpcode::BindTexture:            return 8;  // target, texture
            case DrawPacketOpcode::BlendEquationSeparate:  return 8;  // modeRGB, modeAlpha
            case DrawPacketOpcode::BlendFunc:              return 8;  // sfactor, dfactor
            case DrawPacketOpcode::GenTextures:            return 4 + static_cast<uint16_t>(kPtrSize);  // n, ptr(addr)
            case DrawPacketOpcode::GenFramebuffers:        return 4 + static_cast<uint16_t>(kPtrSize);  // n, ptr(addr)
            case DrawPacketOpcode::BindFramebuffer:        return 8;  // target, framebuffer
            case DrawPacketOpcode::GenRenderbuffers:       return 4 + static_cast<uint16_t>(kPtrSize);  // n, ptr(addr)
            case DrawPacketOpcode::BindRenderbuffer:       return 8;  // target, renderbuffer
            case DrawPacketOpcode::GenBuffers:             return 4 + static_cast<uint16_t>(kPtrSize);  // n, ptr(addr)
            case DrawPacketOpcode::BindBuffer:             return 8;  // target, buffer
            case DrawPacketOpcode::SetupShader:            return 8;  // program, shaderIndex

            // 16-byte records
            case DrawPacketOpcode::TexParameteri:          return 12; // target, pname, param
            case DrawPacketOpcode::TexParameterf:          return 12; // target, pname, param(f32-bits)
            case DrawPacketOpcode::Uniform2f:              return 12; // loc, f0, f1
            case DrawPacketOpcode::DrawArrays:             return 12; // mode, first, count
            case DrawPacketOpcode::VertexAttrib4f:         return 20; // loc, x, y, z, w

            // 20-byte records
            case DrawPacketOpcode::BlendFuncSeparate:      return 16; // sfactorRGB, dfactorRGB, sfactorA, dfactorA
            case DrawPacketOpcode::Uniform3f:              return 16; // loc, f0, f1, f2
            case DrawPacketOpcode::UniformMatrix2fvSingle: return 20; // loc, m[4]
            case DrawPacketOpcode::RenderbufferStorage:    return 16; // target, internalformat, width, height
            case DrawPacketOpcode::Viewport:               return 16; // x, y, w, h
            case DrawPacketOpcode::ClearColor:             return 16; // r, g, b, a
            case DrawPacketOpcode::Scissor:                return 16; // x, y, w, h
            case DrawPacketOpcode::BufferData:             return 8 + static_cast<uint16_t>(kPtrSize) + 4;  // target, size, ptr(addr), usage
            case DrawPacketOpcode::VertexAttribPointer:    return 20; // index,size,type,stride,byteoffset
            case DrawPacketOpcode::VertexAttrib3f:         return 16; // loc, x, y, z
            case DrawPacketOpcode::VertexAttrib2f:         return 12; // loc, x, y

            // 24-byte records
            case DrawPacketOpcode::Uniform4f:              return 20; // loc, r, g, b, a
            case DrawPacketOpcode::FramebufferTexture2D:   return 20; // target, attachment, textarget, texture, level
            case DrawPacketOpcode::FramebufferRenderbuffer: return 16; // target, attachment, renderbuffertarget, renderbuffer

            // 36-byte records
            case DrawPacketOpcode::CompressedTexImage2D:   return 28 + static_cast<uint16_t>(kPtrSize); // target,level,intf,w,h,border,size,ptr
            case DrawPacketOpcode::TexImage2D:             return 32 + static_cast<uint16_t>(kPtrSize); // target,level,intf,w,h,border,format,type,ptr
            case DrawPacketOpcode::TexSubImage2D:          return 32 + static_cast<uint16_t>(kPtrSize); // target,level,x,y,w,h,format,type,ptr

            // 44-byte record (0x38: loc + 3x3 inline = 4 + 36)
            case DrawPacketOpcode::UniformMatrix3fvSingle: return 40; // loc, m[9]

            // 72-byte record (0x37: loc + 4x4 inline = 4 + 64)
            case DrawPacketOpcode::UniformMatrix4fvSingle: return 68; // loc, m[16]

            // 4-byte (header-only) records
            case DrawPacketOpcode::SwapBuffers:            return 0;
            case DrawPacketOpcode::EndOfFrame:             return 0;
            case DrawPacketOpcode::CurrentOrder:           return 0;
            case DrawPacketOpcode::SetTest:                return 0;  // reads cached state only
            case DrawPacketOpcode::SetBlend:               return 0;  // reads cached state only
            case DrawPacketOpcode::SetDrawBindIndexData:   return 24; // 6 packet fields (±0x10/0x0c/0x14/0x04/0x08/0x18)

            // DrawElements: mode, count, type, offsets(ptr) = 4+4+4+4
            case DrawPacketOpcode::DrawElements:           return 16;

            // LastPacketOrder: job order value
            case DrawPacketOpcode::LastPacketOrder:        return 4;
        }
        return 0;  // unknown opcode — replay stops (defensive)
    }
    static constexpr uint16_t record(DrawPacketOpcode op) { return payload(op) + 4; }
};

// ── Legacy packet layout (ANALYSIS ONLY — NOT for production use) ──────────
// The original Draw path (0x38df00, ALVertexListImpShaderIndexGLES::Draw)
// emits packets in a different wire format than the clean-room DrawPacketWriter
// above. The original format is [u16 opcode][u16 count][payload], where the
// payload size is determined by the opcode (not stored in the record).
//
// This is NOT wire-compatible with the clean-room format
// [u8 opcode][u16 payloadSize][payload]. Do NOT use this type in production
// code until the unresolved byte fields (see research/R-l2-5.md "STILL OPEN")
// are verified against the original binary.
//
// Verified byte layout (from the disassembly, 2026-08-23):
//
//   0x31 VertexAttribPointer (0x14 bytes total):
//     [0x00..0x01] opcode   = 0x31              (WRITTEN)
//     [0x02..0x03] count    = component count   (WRITTEN: 3 pos, 2 uv, 4 colour)
//     [0x04..0x05] GL type  = from 0x4856b0 tbl (WRITTEN)
//     [0x06..0x07] reserved = 0                 (WRITTEN)
//     [0x08..0x09] stride   = [this+0x14]       (WRITTEN)
//     [0x0a..0x0b] ???      = UNTOUCHED         (UNRESOLVED)
//     [0x0c..0x0f] attr loc = sw+0x68/6c/70/74  (WRITTEN)
//     [0x10..0x13] data ptr = [this+0x40/44/50/54] (WRITTEN)
//
//   0x02 EnableVertexAttribArray (8 bytes total):
//     [0x00..0x01] opcode   = per-shader value  (UNRESOLVED, expected 2)
//     [0x02..0x03] count    = UNTOUCHED         (UNRESOLVED)
//     [0x04..0x07] attr loc = sw+0x68/6c/70/74  (WRITTEN)
//
//   0x37 UniformMatrix4fvSingle (0x48 bytes total):
//     [0x00..0x01] opcode   = 0x37              (WRITTEN)
//     [0x02..0x03] count    = UNTOUCHED         (not written)
//     [0x04..0x43] matrix   = 4x4 floats        (WRITTEN, 64 B)
//     [0x44..0x47] loc      = sw+4 or sw+0x64   (WRITTEN, at record offset 0x44)
//
//   0x38 UniformMatrix3fvSingle (0x2c bytes total):
//     [0x00..0x01] opcode   = 0x38              (WRITTEN)
//     [0x02..0x27] ???      = UNTOUCHED         (UNRESOLVED)
//     [0x28..0x2b] loc      = sw+0x30           (WRITTEN, at offset 0x28 NOT 0x04)
//
struct LegacyDrawPacketLayout {
    // Header: [u16 opcode][u16 count] — 4 bytes.
    static constexpr uint16_t kHeaderSize = 4;

    // Payload sizes by opcode (bytes after the 4-byte header).
    static constexpr uint16_t kVertexAttribPointerPayload = 0x14 - kHeaderSize;  // 0x10
    static constexpr uint16_t kEnableVertexAttribPayload  = 8 - kHeaderSize;     // 4
    static constexpr uint16_t kUniformMatrix4fvSinglePayload = 0x48 - kHeaderSize; // 0x44
    static constexpr uint16_t kUniformMatrix3fvSinglePayload = 0x2c - kHeaderSize; // 0x28

    // The 0x31 VertexAttribPointer payload layout (0x10 bytes):
    //   [0x00..0x01] GL type (u16)
    //   [0x02..0x03] reserved = 0 (u16)
    //   [0x04..0x05] stride (u16)
    //   [0x06..0x07] UNTOUCHED (u16, UNRESOLVED)
    //   [0x08..0x0b] attr loc (u32)
    //   [0x0c..0x0f] data ptr (u32)
    static constexpr uint16_t kVAPOffsetGLType   = 0;
    static constexpr uint16_t kVAPOffsetReserved = 2;
    static constexpr uint16_t kVAPOffsetStride   = 4;
    static constexpr uint16_t kVAPOffsetUntouched = 6;  // UNRESOLVED
    static constexpr uint16_t kVAPOffsetAttrLoc  = 8;
    static constexpr uint16_t kVAPOffsetDataPtr  = 0xc;

    // The 0x02 EnableVertexAttribArray payload layout (4 bytes):
    //   [0x00..0x03] attr loc (u32)
    static constexpr uint16_t kEVAOffsetAttrLoc  = 0;

    // The 0x37 UniformMatrix4fvSingle payload layout (0x44 bytes):
    //   [0x00..0x3f] matrix 4x4 floats (64 bytes, record offset 0x04)
    //   [0x40..0x43] loc (u32, at payload offset 0x40 = record offset 0x44)
    static constexpr uint16_t kM44OffsetMatrix   = 4;    // record offset
    static constexpr uint16_t kM44OffsetLoc      = 0x44; // record offset

    // The 0x38 UniformMatrix3fvSingle payload layout (0x28 bytes):
    //   [0x00..0x23] UNTOUCHED (UNRESOLVED)
    //   [0x24..0x27] loc (u32, at payload offset 0x24 = record offset 0x28)
    static constexpr uint16_t kM33OffsetLoc      = 0x24;  // record offset 0x28
};

// ── Legacy Draw ring writer (ALDrawPacketGLES::Draw path, 0x38df00) ─────────
// Working implementation of the original Draw packet buffer, distinct from the
// clean-room DrawPacketWriter above. Mirrors the original's WRITE side (the part
// that determines the record bytes and their cursor positions) exactly:
//
//   * 1 MiB buffer, allocated with malloc (NOT zero-initialized) so that the
//     record bytes the original leaves untouched retain their prior contents
//     across laps — matching the original's "untouched = whatever was last
//     written at this cursor position" semantics. Never zero-init here.
//   * write cursor [+0x14] starts at 0 and advances by the total record size
//     (4-byte [u16 opcode][u16 count] header + opcode-specific payload).
//   * wrap guard mirrors the allocator EXACTLY (0x3948d0-da): the cursor is
//     wrapped to 0 when (cursor + 0x48) > [this+0x4], where [this+0x4] is the
//     1 MiB buffer size (set in the ctor 0x39315a/7e) and 0x48 (72 B) is the
//     largest record size. This reserves a 0x48-byte tail so no record ever
//     crosses the 1 MiB boundary.
//
//   * [this+0xc] is the READ/consumer cursor. The original's AddWriteWork
//     (0x394896, 0x3948e0-e4) compares the write cursor against it and spins
//     until they diverge — producer/consumer synchronization, NOT a capacity
//     field. It is set to 0 in the ctor (0x39316a) but is also advanced by the
//     consumer (ExecPacket path). Its full protocol is UNRESOLVED; this writer
//     does NOT model it. The write-side byte layout and cursor positions do not
//     depend on it (the wrap guard uses [this+0x4], not [this+0xc]), so a
//     single-threaded reimplementation can drive it directly without the
//     spin-wait. A byte-exact multi-threaded port must add the consumer cursor
//     and the 0x3948e0-e4 spin.
//
// Record layout (matches the disassembly, verified 2026-08-23):
//   [0x00] u16 opcode   [0x02] u16 count   [0x04..] payload (opcode-sized)
//
// Sizes verified against the disassembly (AddWriteWork r1 = total record size):
//   0x30 fog-enable          0x10 (16 B)
//   0x11 uFog                0x10 (16 B)   [0xc] is a 4-byte field, NOT 16 B
//   0x13 colour (custom)     0x10 (16 B)
//   0x1c uFogColor/colour    0x0c (12 B)
//   0x1b uEyePos             0x0c (12 B)
//   0xf  alpha               0x0c (12 B)
//   0x37 UniformMatrix4fv    0x48 (72 B)   field at [0x44]
//   0x38 UniformMatrix3fv    0x28 (40 B)   field at [0x28]
//   0x31 VertexAttribPointer 0x14 (20 B)   field at [0x10]
//   0x32 default colour      0x18 (24 B)
//   0x33 default normal      0x14 (20 B)
//   0x34 default uv          0x10 (16 B)
//   0x35 glDrawElements      0x14 (20 B)
//   0x36 glDrawArrays        0x14 (20 B)
//   0x02 EnableVertexAttrib  8 (8 B)
//
// Pointer payloads are stored as 32-bit (the original is a 32-bit binary); on
// 64-bit hosts the value is truncated to the lower 32 bits. This matches the
// original wire bytes; the render-thread consumer must read them as u32.
class LegacyDrawPacketWriter {
public:
    static constexpr size_t kBufferSize   = 0x100000;  // 1 MiB ([this+0x4])
    static constexpr uint16_t kTailReserve = 0x48;      // max record size (wrap guard)
    static constexpr uint16_t kHeaderSize = 4;          // [u16 opcode][u16 count]

    LegacyDrawPacketWriter() {
        // malloc, NOT zero-initialized (matches the original allocator 0x2b396c).
        buf_ = static_cast<uint8_t*>(std::malloc(kBufferSize));
        cursor_ = 0;
    }
    ~LegacyDrawPacketWriter() { if (buf_) std::free(buf_); }
    LegacyDrawPacketWriter(const LegacyDrawPacketWriter&) = delete;
    LegacyDrawPacketWriter& operator=(const LegacyDrawPacketWriter&) = delete;

    // Total record size by opcode. VERIFIED against the disassembly (the
    // AddWriteWork r1 = total record size, cursor advances by exactly this):
    //   0x30=0x10, 0x11=0x10, 0x13=0x18, 0x1c=0x0c, 0x1b=0x0c, 0xf=0x0c,
    //   0x37=0x48, 0x38=0x2c, 0x31=0x14, 0x02=8, 0x32=0x18, 0x33=0x14,
    //   0x34=0x10, 0x35=0x14, 0x36=0x10
    //   (all verified 2026-08-23 at the AddWriteWork call sites in the Draw
    //   disassembly 0x38df00; the prior draft's 0x36=0x14 was wrong — the
    //   0x36 emit sites at 0x38eba4 / 0x38ebd0 use size 0x10).
    static uint16_t recordSize(uint16_t opcode) {
        switch (opcode) {
            case 0x30: case 0x11:                      return 0x10;
            case 0x13:                                  return 0x18;
            case 0x1c: case 0x1b: case 0x0f:            return 0x0c;
            case 0x37:                                  return 0x48;
            case 0x38:                                  return 0x2c;
            case 0x31:                                  return 0x14;
            case 0x02:                                  return 8;
            case 0x32:                                  return 0x18;
            case 0x33:                                  return 0x14;
            case 0x34:                                  return 0x10;
            case 0x35:                                  return 0x14;
            case 0x36:                                  return 0x10;
            default: return 0;  // unknown opcode — caller must not use
        }
    }

    // Reserve a record of `total` bytes at the write cursor. Mirrors
    // AddWriteWork's write side (0x3948c8-dc) EXACTLY: advance the cursor by
    // `total`, then apply the wrap guard (cursor + kTailReserve > kBufferSize →
    // wrap to 0). Returns a pointer to the record start. The record bytes are
    // NOT initialized: only the fields the caller writes are defined; the rest
    // retain their prior (malloc or previous-lap) contents, matching the
    // original. The read/consumer cursor ([this+0xc]) and the 0x3948e0-e4 spin
    // are NOT modeled here (see header note).
    //
    // `total` MUST be ≤ kTailReserve (0x48): the original's wrap guard reserves
    // a 0x48-byte tail, so a record larger than that could cross the 1 MiB
    // boundary and the guard would not protect it. This method rejects such
    // sizes (returns nullptr, cursor unchanged) rather than relying on a caller
    // precondition; all verified record sizes satisfy total ≤ kTailReserve.
    uint8_t* reserve(uint16_t total) {
        if (total == 0 || total > kTailReserve) return nullptr;  // oversize/empty
        const uint32_t at = cursor_;
        cursor_ = at + total;
        if (cursor_ + kTailReserve > kBufferSize) cursor_ = 0;  // 0x3948d0-da
        return buf_ + at;
    }

    // Write the 4-byte record header: [0x00] u16 opcode, [0x02] u16 count.
    static void writeHeader(uint8_t* rec, uint16_t opcode, uint16_t count) {
        rec[0] = static_cast<uint8_t>(opcode & 0xFF);
        rec[1] = static_cast<uint8_t>(opcode >> 8);
        rec[2] = static_cast<uint8_t>(count & 0xFF);
        rec[3] = static_cast<uint8_t>(count >> 8);
    }
    // Write ONLY the u16 opcode at [0x00..0x01], leaving [0x02..0x03] untouched
    // (the original leaves the count field unwritten for some records, e.g.
    // 0x02; the byte is then the malloc/prior-lap value, preserved).
    static void writeOpcodeOnly(uint8_t* rec, uint16_t opcode) {
        rec[0] = static_cast<uint8_t>(opcode & 0xFF);
        rec[1] = static_cast<uint8_t>(opcode >> 8);
    }

    // Field writers (little-endian, 32-bit pointer truncation).
    static void putU16(uint8_t* p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v & 0xFF);
        p[1] = static_cast<uint8_t>(v >> 8);
    }
    static void putU32(uint8_t* p, uint32_t v) {
        p[0] = static_cast<uint8_t>(v & 0xFF);
        p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    }
    static void putF32(uint8_t* p, float f) {
        uint32_t u; std::memcpy(&u, &f, 4); putU32(p, u);
    }
    // P2V (pointer-to-value): the original stores the ADDRESS of the uniform/
    // attribute location field (e.g. sw+0x68), NOT the location value.
    // ExecPacketMain dereferences these fields — case 0x31 reads the index via
    // **([0xc]), case 2 via **([4]), case 0x37 via **([0x44]). The caller must
    // pass a pointer to the location in STABLE storage (the shader-work entry
    // equivalent); the writer writes that pointer truncated to u32.
    static void putPtr(uint8_t* p, const void* v) {
        putU32(p, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(v)));
    }

    // 0x31 VertexAttribPointer (0x14 = 20 B total; AddWriteWork size verified).
    //   [0]=0x31  [2]=components  [4]=GL type  [6]=0  [8]=stride
    //   [0xc]=attr-loc P2V  [0x10]=data ptr (u32)
    //   [0x0a..0x0b] left UNTOUCHED (the consumer never reads them — verified
    //   in ExecPacketMain case 0x31, which reads [0xc],[2],[4],[6],[8],[0x10]).
    uint8_t* addVertexAttribPointer(uint16_t components, uint16_t glType,
                                    uint16_t stride, const uint32_t* attrLoc,
                                    const void* dataPtr) {
        uint8_t* rec = reserve(0x14);
        if (!rec) return nullptr;
        writeHeader(rec, 0x31, components);
        putU16(rec + 0x4, glType);
        putU16(rec + 0x6, 0);              // reserved, written as 0
        putU16(rec + 0x8, stride);
        putPtr(rec + 0xc, attrLoc);        // P2V: pointer to the location
        putPtr(rec + 0x10, dataPtr);       // data pointer (raw)
        return rec;
    }

    // 0x31 variant (main path 0x38e1de): [4]=stride (table), [8]=uvType (this+0x37).
    //   Same record size and layout as addVertexAttribPointer, but [4]/[8] roles differ.
    //   The consumer (ExecPacketMain case 0x31) reads [4] as stride and [8] as type
    //   for this variant — the original's table lookup at 0x38e22c stores the stride
    //   in [4] and this+0x37 in [8].
    uint8_t* addVertexAttribPointerStride(uint16_t components, uint16_t stride,
                                          uint16_t uvType, uint16_t flag6,
                                          const uint32_t* attrLoc,
                                          const void* dataPtr) {
        uint8_t* rec = reserve(0x14);
        if (!rec) return nullptr;
        writeHeader(rec, 0x31, components);
        putU16(rec + 0x4, stride);           // [4]=stride (table lookup)
        putU16(rec + 0x6, flag6);            // [6]=flag ((this+0x2d|0x2e & 0xf)!=4)
        putU16(rec + 0x8, uvType);           // [8]=uvType (this+0x37/0x38/0x39)
        putPtr(rec + 0xc, attrLoc);          // [0xc]=location P2V
        putPtr(rec + 0x10, dataPtr);         // [0x10]=data pointer (raw)
        return rec;
    }

    // 0x31 fallback variant (this+0x1b==0 path, 0x14 = 20 B total).
    //   [0]=0x31  [2]=components  [4]=GL type (0x1406/0x1401)  [6]=flag
    //   [8]=this+0xd4 (u16)  [0xc]=attr-loc P2V  [0x10]=data ptr (u32)
    // Emit sites: pos 0x38e520 ([6]=sp8, [10]=this+0xb0), normal 0x38e5ca
    // ([6]=sp8, [10]=(this+0x34&0xfc)+this+0xb0), uv 0x38e634 ([6]=0,
    // [10]=(this+0x36&0xfc)+this+0xb0), colour 0x38e6c4 ([6]=1,
    // [10]=(this+0x35&0xfc)+this+0xb0). Verified 2026-08-23.
    uint8_t* addVertexAttribPointerFallback(uint16_t components,
                                            uint16_t glType,
                                            uint16_t flag6,
                                            uint16_t thisPlus0xd4,
                                            const uint32_t* attrLoc,
                                            const void* dataPtr) {
        uint8_t* rec = reserve(0x14);
        if (!rec) return nullptr;
        writeHeader(rec, 0x31, components);
        putU16(rec + 0x4, glType);
        putU16(rec + 0x6, flag6);
        putU16(rec + 0x8, thisPlus0xd4);
        putPtr(rec + 0xc, attrLoc);        // P2V: pointer to the location
        putPtr(rec + 0x10, dataPtr);       // data pointer (raw)
        return rec;
    }

    // 0x02 EnableVertexAttribArray (8 B total). [0]=2 (constant, verified at
    // 0x38e280 `movs r7,#0x2`). [2..3] (count) left UNTOUCHED (the consumer
    // never reads it — verified in ExecPacketMain case 2). [4]=attr-loc P2V.
    uint8_t* addEnableVertexAttribArray(const uint32_t* attrLoc) {
        uint8_t* rec = reserve(8);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x02);        // [0..1] only; [2..3] untouched
        putPtr(rec + 0x4, attrLoc);        // P2V: pointer to the location
        return rec;
    }

    // 0x37 UniformMatrix4fv (0x48 = 72 B total; verified).
    //   [0]=0x37  [2] untouched  [0x4..0x43]=mat44 (64 B)  [0x44]=loc P2V
    //   The consumer (ExecPacketMain case 0x37): glUniformMatrix4fv(**([0x44]),
    //   1, 0, [4..0x43]). [2..3] left UNTOUCHED (writeOpcodeOnly).
    uint8_t* addUniformMatrix4fv(const float* mat44, const uint32_t* loc) {
        uint8_t* rec = reserve(0x48);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x37);
        std::memcpy(rec + 0x4, mat44, 64);
        putPtr(rec + 0x44, loc);           // P2V: pointer to the location
        return rec;
    }

    // 0x38 UniformMatrix3fv (0x2c = 44 B total; verified).
    //   [0]=0x38  [2] untouched  [0x4..0x27]=mat33 (36 B, 9 floats = 3x3)
    //   [0x28]=loc P2V. The 3x3 matrix layout at [0x4..0x27] is ~UNVERIFIED.
    //   [2..3] left UNTOUCHED.
    uint8_t* addUniformMatrix3fv(const float* mat33, const uint32_t* loc) {
        uint8_t* rec = reserve(0x2c);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x38);
        std::memcpy(rec + 0x4, mat33, 36);  // 9 floats (3x3); was 48 (3x4 overflow)
        putPtr(rec + 0x28, loc);            // P2V: pointer to the location
        return rec;
    }

    // 0x30 (0x10 = 16 B total; size verified).
    //   [0]=0x30  [2]=1  [4]=0 (u32)  [8]=loc P2V  [0xc]=4-byte field
    //   FIX (2026-08-23): the prior draft did `memcpy(rec+0xc, white16, 16)`,
    //   overrunning the 0x10-byte record by 12 bytes (a real buffer overwrite
    //   into the next ring record). The disassembly at 0x38e016 does a single
    //   4-byte `str r7,[rec+0xc]`, so [0xc] is 4 bytes. The consumer
    //   (ExecPacketMain case 0x30) interprets 0x30 as glUniformMatrix2fv; the
    //   prior "fog-enable (White)" label and the [0xc] field role are
    //   UNVERIFIED (see STILL OPEN).
    uint8_t* addFogEnable(const uint32_t* loc, uint32_t c) {
        uint8_t* rec = reserve(0x10);
        if (!rec) return nullptr;
        writeHeader(rec, 0x30, 1);
        putU32(rec + 0x4, 0);            // [4]=0 (verified)
        putPtr(rec + 0x8, loc);          // P2V: pointer to the location
        putU32(rec + 0xc, c);            // [0xc]=4-byte field (single store, verified)
        return rec;
    }

    // 0x11 uFog (0x10 = 16 B total; verified).
    //   [0]=0x11  [2] untouched  [4]=a (raw)  [8]=b (raw)  [0xc]=loc P2V.
    //   The original writes only the opcode + [4]/[8]/[0xc] at EVERY 0x11
    //   emit site (0x38e044, 0x38e972, the 0x38eb52 path) - NO [2] store
    //   (only 0x30 0x38e01a, 0x1c 0x38e9b0, 0x1b 0x38e9f6 write [2]). The
    //   field values vary per site (white branch: a=0, b=0, loc=sw+0x20).
    //   The consumer (ExecPacketMain case 0x11): glUniform2f([4],[8],**([0xc])).
    uint8_t* addUFog(uint32_t a, uint32_t b, const uint32_t* loc) {
        uint8_t* rec = reserve(0x10);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x11);   // [2..3] untouched (original never writes it)
        putU32(rec + 0x4, a);
        putU32(rec + 0x8, b);
        putPtr(rec + 0xc, loc);       // P2V: pointer to the location
        return rec;
    }
    // White-branch 0x11: [2] left UNTOUCHED (original does not write it).
    uint8_t* addUFogWhite(const uint32_t* loc) {
        uint8_t* rec = reserve(0x10);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x11);   // [0..1] only; [2..3] untouched
        putU32(rec + 0x4, 0);
        putU32(rec + 0x8, 0);
        putPtr(rec + 0xc, loc);       // P2V: pointer to the location
        return rec;
    }

    // 0x13 colour custom (0x18 = 24 B total; verified).
    //   [0]=0x13  [2] untouched  [0x4..0xf]=rgba (16 B)  [0x14]=loc P2V
    //   The consumer (ExecPacketMain case 0x13): glUniform4f([4],[8],[0xc],
    //   [0x10],**([0x14])).
    uint8_t* addColourCustom(const uint8_t* rgba16, const uint32_t* loc) {
        uint8_t* rec = reserve(0x18);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x13);   // [2..3] untouched (original leaves it)
        std::memcpy(rec + 0x4, rgba16, 16);
        putPtr(rec + 0x14, loc);       // P2V: pointer to the location
        return rec;
    }

    // 0x1c (uFogColor / colour-White) (0x0c = 12 B total; verified).
    //   [0]=0x1c  [2]=1  [4]=loc P2V  [8]=data ptr (raw)
    //   The consumer (ExecPacketMain case 0x1c): glUniform4fv(**([4]),[2],[8]).
    uint8_t* add1c(const uint32_t* loc, const void* data) {
        uint8_t* rec = reserve(0x0c);
        if (!rec) return nullptr;
        writeHeader(rec, 0x1c, 1);
        putPtr(rec + 0x4, loc);        // P2V: pointer to the location
        putPtr(rec + 0x8, data);       // data pointer (raw)
        return rec;
    }

    // 0x1b uEyePos (0x0c = 12 B total; verified).
    //   [0]=0x1b  [2]=1  [4]=loc P2V  [8]=eyePos ptr (raw)
    //   The consumer (ExecPacketMain case 0x1b): glUniform3fv(**([4]),[2],[8]).
    uint8_t* addUEyePos(const uint32_t* loc, const void* eyePos) {
        uint8_t* rec = reserve(0x0c);
        if (!rec) return nullptr;
        writeHeader(rec, 0x1b, 1);
        putPtr(rec + 0x4, loc);        // P2V: pointer to the location
        putPtr(rec + 0x8, eyePos);     // eyePos pointer (raw)
        return rec;
    }

    // 0x38 (model data, bit11 path) (0x2c = 44 B total; 0x38e8d4 path).
    //   [0]=0x38  [0x28]=model+0x30 ptr (raw). Other fields set by vtable call.
    //   The consumer (ExecPacketMain case 0x38): TBD.
    uint8_t* add38(const void* modelPlus0x30) {
        uint8_t* rec = reserve(0x2c);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x38);
        putPtr(rec + 0x28, modelPlus0x30);
        return rec;
    }

    // 0x0f alpha (0x0c = 12 B total; verified).
    //   [0]=0xf  [2] untouched  [4]=alpha (raw float)  [8]=loc P2V
    //   The consumer (ExecPacketMain case 0xf): glUniform1f([4],**([8])).
    uint8_t* addAlpha(float alpha, const uint32_t* loc) {
        uint8_t* rec = reserve(0x0c);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x0f);   // [2..3] untouched
        putF32(rec + 0x4, alpha);
        putPtr(rec + 0x8, loc);       // P2V: pointer to the location
        return rec;
    }
    // 0x0f two-pointer variant (bit19 path at 0x38ea04):
    //   [0]=0x0f  [2] untouched  [4]=ptr0 (state2+0x3c)  [8]=ptr1 (model+0x50)
    uint8_t* add0fPtr(const uint32_t* ptr0, const uint32_t* ptr1) {
        uint8_t* rec = reserve(0x0c);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x0f);
        putPtr(rec + 0x4, ptr0);
        putPtr(rec + 0x8, ptr1);
        return rec;
    }


    // ── Draw-path records 0x32..0x36 ── byte-exact from the Draw
    // disassembly (0x38df00 ALVertexListImpShaderIndexGLES::Draw), verified
    // 2026-08-23. The [0x02..0x03] count field is left UNTOUCHED for all of
    // these (the original writes only the u16 opcode via a single strh).

    // 0x32 (0x18 = 24 B). [0]=0x32 [4]=1.0f [8]=1.0f [0xc]=1.0f [0x10]=1.0f
    // [0x14]=data ptr (u32). Emit sites 0x38ec9c/0x38ea92 → 0x38eaa6 (r2=1.0f
    // constant 0x3f800000, r4=data, r12=0x32, size 0x18).
    uint8_t* add32(const void* dataPtr) {
        uint8_t* rec = reserve(0x18);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x32);
        putF32(rec + 0x4, 1.0f);
        putF32(rec + 0x8, 1.0f);
        putF32(rec + 0xc, 1.0f);
        putF32(rec + 0x10, 1.0f);
        putPtr(rec + 0x14, dataPtr);
        return rec;
    }

    // 0x03 (0x8 = 8 B). [0]=3 [4]=data ptr (u32).
    // Companion record emitted immediately after a 0x33 or 0x34 record.
    // Emit sites: after 0x33 at 0x38ec30-0x38ec46 ([4]=r8 = model+0x6c) and
    // 0x38ec72-0x38ec7c ([4]=r9 = model+0x6c); after 0x34 at 0x38e850-0x38e868
    // ([4]=r7 = model+0x70) and 0x38e89c-0x38e8b4 ([4]=model+0x70).
    // The 0x34/0x33+0x03 pair reuses the AddWriteWork(8) of the following
    // 0x02-enable slot (0x38e3d6 main / 0x38e69c fallback) — verified 2026-08-23.
    uint8_t* add03(const void* dataPtr) {
        uint8_t* rec = reserve(8);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x03);
        putPtr(rec + 0x4, dataPtr);
        return rec;
    }

    // 0x33 (0x14 = 20 B). [0]=0x33 [4]=1.0f [8]=0 [0xc]=0 [0x10]=loc P2V.
    // Emit sites 0x38ec08 ([0x10]=r8 = model-table-entry+0x6c) and 0x38ec4a
    // ([0x10]=r9); [4]=1.0f (0x3f800000) constant, [8]=[0xc]=0 constant.
    // [0x10] is a P2V pointer (the consumer dereferences it) — putPtr.
    uint8_t* add33(const void* loc) {
        uint8_t* rec = reserve(0x14);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x33);
        putF32(rec + 0x4, 1.0f);
        putU32(rec + 0x8, 0);
        putU32(rec + 0xc, 0);
        putPtr(rec + 0x10, loc);
        return rec;
    }

    // 0x34 (0x10 = 16 B). [0]=0x34 [4]=0 [8]=0 [0xc]=data ptr (u32).
    // Emit sites 0x38e828/0x38e874 → (r2=0 constant, r7=data=r0+0x70,
    // r8=0x34, size 0x10).
    uint8_t* add34(const void* dataPtr) {
        uint8_t* rec = reserve(0x10);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x34);
        putU32(rec + 0x4, 0);
        putU32(rec + 0x8, 0);
        putPtr(rec + 0xc, dataPtr);
        return rec;
    }

    // 0x35 (0x14 = 20 B). [0]=0x35 [4]=a [8]=b [0xc]=c [0x10]=d.
    // Emit sites 0x38e768/0x38ebc2/0x38ec80/0x38ecb0 → 0x38e776 (size 0x14).
    // The original: [4]=r12 (varies 0/1/3/5 by branch), [8]=r3, [0xc]=r4,
    // [0x10]=r6=[this+0x5c]. Caller passes the live values.
    uint8_t* add35(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        uint8_t* rec = reserve(0x14);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x35);
        putU32(rec + 0x4, a);
        putU32(rec + 0x8, b);
        putU32(rec + 0xc, c);
        putU32(rec + 0x10, d);
        return rec;
    }

    // 0x36 (0x10 = 16 B). [0]=0x36 [4]=a [8]=b [0xc]=drawMode (raw).
    // Emit sites 0x38ec90/0x38ecc0 → 0x38eba4 and 0x38ebd2 → 0x38ebd0
    // (lr=a (0x4 or 0x5), r3/r2=b, r6=[this+0xc]=drawMode, size 0x10).
    // [0xc] is the RAW drawMode value (this+0xc), not a pointer — putU32.
    // NOTE: the prior spec draft assumed 0x36=0x14; the disassembly shows 0x10.
    uint8_t* add36(uint32_t a, uint32_t b, uint32_t mode) {
        uint8_t* rec = reserve(0x10);
        if (!rec) return nullptr;
        writeOpcodeOnly(rec, 0x36);
        putU32(rec + 0x4, a);
        putU32(rec + 0x8, b);
        putU32(rec + 0xc, mode);
        return rec;
    }

    // Accessors (for the render-thread consumer / tests).
    const uint8_t* buffer() const { return buf_; }
    size_t bufferSize() const { return kBufferSize; }
    uint32_t cursor() const { return cursor_; }
    void setCursor(uint32_t c) { cursor_ = c; }

private:
    uint8_t* buf_ = nullptr;
    uint32_t cursor_ = 0;
};


// ── Producer-side packet writer (ALDrawPacketGLES::AddWriteWork equivalent) ──
// Writes {opcode, payload} records into a growable byte buffer. Producers never
// touch GL; they only append records. The buffer is later consumed by a single
// DrawPacketExecutor (render thread).
class DrawPacketWriter {
public:
    DrawPacketWriter() { records_.reserve(4096); }

    void clear() { pq_.active = false; pq_.verts.clear(); records_.clear(); }
    const std::vector<uint8_t>& records() const { flushQuads(); return records_; }
    void restore(const uint8_t* data, size_t size) {
        pq_.active = false;
        pq_.verts.clear();
        records_.assign(data, data + size);
    }

    // ── Record-run splice (draw-order lane, oki_mask_order.h) ──
    // The wire records are position independent ({opcode, size, payload}; vertex / uniform payloads are
    // ARENA POINTERS, see pinData), so a run of whole records can be cut out of the stream and appended later:
    // the producer then emits one object's masked draw where it builds the object and the stream executes it
    // after the other draws (the original's EC1A batch comes after the colour-only plane batches).
    // recordMark() = the stream position after any pending flat-quad run was written; cutRecords(mark) removes
    // and returns the records written since; appendRecords() puts a cut run back at the end of the stream.
    size_t recordMark() {
        if (pq_.active) emitQuadRun();
        return records_.size();
    }
    std::vector<uint8_t> cutRecords(size_t mark) {
        if (pq_.active) emitQuadRun();
        if (mark > records_.size()) mark = records_.size();
        std::vector<uint8_t> run(records_.begin() + static_cast<std::ptrdiff_t>(mark), records_.end());
        records_.resize(mark);
        return run;
    }
    void appendRecords(const std::vector<uint8_t>& run) {
        if (pq_.active) emitQuadRun();
        records_.insert(records_.end(), run.begin(), run.end());
    }

    // ── Flat-quad run coalescing (perf lane) ──
    // The HUD/menu text is drawn one font pixel per quad: every quad was 10 records (bind buffer, buffer data,
    // program, 2x attribute enable + pointer, colour, draw) and one GL draw call. Consecutive quads that share the
    // same buffer, program, resolution state and colour are held back here and written as ONE buffer upload and ONE
    // glDrawArrays(TRIANGLES, 0, 6n): the triangles stay in submission order inside the draw, so blending, depth
    // test and culling give bit-identical pixels. Every other record flushes the pending run first (addWriteWork is
    // the single choke point), and the const accessors flush too, so the stream order never changes.
    // `needStateBlock` is the emitter's "program not yet bound" latch: the run's first quad then carries the
    // resolution uniform + blend state records exactly as the per-quad sequence did.
    void addFlatQuad(uint32_t vbo, uint32_t program, int32_t uResolution, int32_t uColor, int width, int height,
                     bool needStateBlock, const float verts12[12], float r, float g, float b, float a) {
        if (pq_.active) {
            if (!needStateBlock && pq_.vbo == vbo && pq_.program == program && pq_.uResolution == uResolution &&
                pq_.uColor == uColor && pq_.width == width && pq_.height == height &&
                pq_.r == r && pq_.g == g && pq_.b == b && pq_.a == a) {
                pq_.verts.insert(pq_.verts.end(), verts12, verts12 + 12);
                return;
            }
            flushQuads();
        }
        pq_.active = true;
        pq_.stateBlock = needStateBlock;
        pq_.vbo = vbo; pq_.program = program; pq_.uResolution = uResolution; pq_.uColor = uColor;
        pq_.width = width; pq_.height = height;
        pq_.r = r; pq_.g = g; pq_.b = b; pq_.a = a;
        pq_.verts.assign(verts12, verts12 + 12);
    }

    // Writes the pending flat-quad run (if any) into the record stream.
    void flushQuads() const { const_cast<DrawPacketWriter*>(this)->emitQuadRun(); }

    // Begin a work record: reserve 4-byte header + payload capacity.
    // Returns pointer to the payload area (payloadSize bytes).
    uint8_t* addWriteWork(DrawPacketOpcode op, uint16_t payloadSize) {
        if (pq_.active) emitQuadRun();
        const size_t at = records_.size();
        records_.resize(at + 4 + payloadSize);
        records_[at] = static_cast<uint8_t>(op);
        records_[at + 1] = static_cast<uint8_t>(payloadSize & 0xFF);
        records_[at + 2] = static_cast<uint8_t>((payloadSize >> 8) & 0xFF);
        records_[at + 3] = 0;  // reserved
        return records_.data() + at + 4;
    }

    // Full-record helpers — payload bytes are written verbatim after the header.
    uint8_t* addRecord(DrawPacketOpcode op) {
        return addWriteWork(op, DrawPacketSizes::payload(op));
    }

    void addEnable(uint32_t cap) { putU32(addRecord(DrawPacketOpcode::Enable), cap); }
    void addDisable(uint32_t cap) { putU32(addRecord(DrawPacketOpcode::Disable), cap); }
    void addBlendFunc(uint32_t sfactor, uint32_t dfactor) {
        uint8_t* p = addRecord(DrawPacketOpcode::BlendFunc);
        putU32(p, sfactor); putU32(p + 4, dfactor);
    }
    void addBindTexture(uint32_t target, uint32_t texture) {
        uint8_t* p = addRecord(DrawPacketOpcode::BindTexture);
        putU32(p, target); putU32(p + 4, texture);
    }
    void addActiveTexture(uint32_t unit) { putU32(addRecord(DrawPacketOpcode::ActiveTexture), unit); }
    void addCullFace(uint32_t mode) { putU32(addRecord(DrawPacketOpcode::CullFace), mode); }
    void addDepthMask(bool write) { putU32(addRecord(DrawPacketOpcode::DepthMask), write ? 1u : 0u); }
    void addViewport(int32_t x, int32_t y, int32_t w, int32_t h) {
        uint8_t* p = addRecord(DrawPacketOpcode::Viewport);
        putI32(p, x); putI32(p + 4, y); putI32(p + 8, w); putI32(p + 12, h);
    }
    void addClearColor(float r, float g, float b, float a) {
        uint8_t* p = addRecord(DrawPacketOpcode::ClearColor);
        putF32(p, r); putF32(p + 4, g); putF32(p + 8, b); putF32(p + 12, a);
    }
    void addClear(uint32_t mask) { putU32(addRecord(DrawPacketOpcode::Clear), mask); }
    void addUseProgram(uint32_t program) { putU32(addRecord(DrawPacketOpcode::UseProgram), program); }
    void addUniform1i(int32_t loc, int32_t i) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform1i);
        std::memcpy(p, &loc, 4);
        std::memcpy(p + 4, &i, 4);
    }

    void addUniform1f(int32_t loc, float f) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform1f);
        putI32(p, loc); putF32(p + 4, f);
    }
    void addUniform2f(int32_t loc, float f0, float f1) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform2f);
        putI32(p, loc); putF32(p + 4, f0); putF32(p + 8, f1);
    }
    void addUniform3f(int32_t loc, float f0, float f1, float f2) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform3f);
        putI32(p, loc); putF32(p + 4, f0); putF32(p + 8, f1); putF32(p + 12, f2);
    }
    void addUniform4f(int32_t loc, float r, float g, float b, float a) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform4f);
        putI32(p, loc); putF32(p + 4, r); putF32(p + 8, g); putF32(p + 12, b); putF32(p + 16, a);
    }
    // Pointer-based matrix uniforms (0x2E-0x30): loc, count, ptr. The scene
    // uses the inline single-matrix variant (0x37) since matrices are recorded
    // by value; these cover the array-pointer case from the recovered table.
    void addUniformMatrix4fvPtr(int32_t loc, int32_t count, const float* m) {
        uint8_t* p = addRecord(DrawPacketOpcode::UniformMatrix4fv);
        putI32(p, loc); putI32(p + 4, count);
        putPtr(p + 8, pinData(m, count > 0 ? static_cast<size_t>(count) * 16 * sizeof(float)
                                          : 16 * sizeof(float)));
    }
    void addUniformMatrix3fvPtr(int32_t loc, int32_t count, const float* m) {
        uint8_t* p = addRecord(DrawPacketOpcode::UniformMatrix3fv);
        putI32(p, loc); putI32(p + 4, count);
        putPtr(p + 8, pinData(m, count > 0 ? static_cast<size_t>(count) * 9 * sizeof(float)
                                          : 9 * sizeof(float)));
    }
    void addUniformMatrix2fvPtr(int32_t loc, int32_t count, const float* m) {
        uint8_t* p = addRecord(DrawPacketOpcode::UniformMatrix2fv);
        putI32(p, loc); putI32(p + 4, count);
        putPtr(p + 8, pinData(m, count > 0 ? static_cast<size_t>(count) * 4 * sizeof(float)
                                          : 4 * sizeof(float)));
    }

    void addUniformMatrix4fv(int32_t loc, const float m[16]) {
        uint8_t* p = addRecord(DrawPacketOpcode::UniformMatrix4fvSingle);
        putI32(p, loc);
        std::memcpy(p + 4, m, 16 * sizeof(float));
    }
    void addUniform4fv(int32_t loc, const float* v) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform4fv);
        putI32(p, loc); putPtr(p + 4, pinData(v, 4 * sizeof(float)));
    }
    void addUniform3fv(int32_t loc, const float* v) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform3fv);
        putI32(p, loc); putPtr(p + 4, pinData(v, 3 * sizeof(float)));
    }
    void addUniform2fv(int32_t loc, const float* v) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform2fv);
        putI32(p, loc); putPtr(p + 4, pinData(v, 2 * sizeof(float)));
    }
    void addUniform1iv(int32_t loc, const int* v) {
        uint8_t* p = addRecord(DrawPacketOpcode::Uniform1iv);
        putI32(p, loc); putPtr(p + 4, pinData(v, sizeof(int)));
    }
    void addBindBuffer(uint32_t target, uint32_t buffer) {
        uint8_t* p = addRecord(DrawPacketOpcode::BindBuffer);
        putU32(p, target); putU32(p + 4, buffer);
    }
    // Pin BYTES into the writer-owned arena and return a replay-stable
    // address: the wire records pointer ADDRESSES, and the executor replays
    // a frame after the producer's call stack is gone, so producer-lifetime
    // buffers (stack locals) must never be referenced. Each pinned chunk is
    // its own heap allocation — data() stays stable while the arena grows.
    const void* pinData(const void* data, size_t size) {
        std::vector<uint8_t> copy(static_cast<const uint8_t*>(data),
                                  static_cast<const uint8_t*>(data) + size);
        const void* stable = copy.data();
        dataArena_.push_back(std::move(copy));
        return stable;
    }
    void addBufferData(uint32_t target, size_t size, const void* data, uint32_t usage) {
        // Observed live pre-fix: every quad upload replayed as ZEROS (the
        // record pointed at the producer's stack array), yielding degenerate
        // triangles, silent blank frames and zero GL errors.
        const void* stable = pinData(data, size);
        uint8_t* p = addRecord(DrawPacketOpcode::BufferData);
        putU32(p, target); putU32(p + 4, static_cast<uint32_t>(size));
        putPtr(p + 8, stable); putU32(p + 8 + kPtrSize, usage);
    }
    void addVertexAttribPointer(uint32_t index, int32_t size, uint32_t type,
                                int32_t stride, int32_t offsetBytes = 0) {
        uint8_t* p = addRecord(DrawPacketOpcode::VertexAttribPointer);
        putU32(p, index); putI32(p + 4, size); putU32(p + 8, type);
        putI32(p + 12, stride); putI32(p + 16, offsetBytes);
    }
    void addEnableVertexAttribArray(uint32_t index) {
        putU32(addRecord(DrawPacketOpcode::EnableVertexAttribArray), index);
    }
    void addDisableVertexAttribArray(uint32_t index) {
        putU32(addRecord(DrawPacketOpcode::DisableVertexAttribArray), index);
    }
    // The number of draw records (DrawElements + DrawArrays) this writer has produced so far, a pending flat-quad run counted as the one draw it becomes
    // (diagnostics: DGF_DRAWLABEL gives every draw its object label by this running index, the recorder's per-frame draw index).
    uint32_t drawRecordCount() const { return drawRecords_ + (pq_.active ? 1u : 0u); }
    void addDrawElements(uint32_t mode, uint32_t count, uint32_t type, uint32_t offsetBytes) {
        ++drawRecords_;
        uint8_t* p = addRecord(DrawPacketOpcode::DrawElements);
        putU32(p, mode); putU32(p + 4, count); putU32(p + 8, type); putU32(p + 12, offsetBytes);
    }
    void addDrawArrays(uint32_t mode, int32_t first, uint32_t count) {
        ++drawRecords_;
        uint8_t* p = addRecord(DrawPacketOpcode::DrawArrays);
        putU32(p, mode); putI32(p + 4, first); putU32(p + 8, count);
    }
    void addVertexAttrib4f(int32_t loc, float x, float y, float z, float w) {
        uint8_t* p = addRecord(DrawPacketOpcode::VertexAttrib4f);
        putI32(p, loc); putF32(p + 4, x); putF32(p + 8, y); putF32(p + 12, z); putF32(p + 16, w);
    }
    void addVertexAttrib3f(int32_t loc, float x, float y, float z) {
        uint8_t* p = addRecord(DrawPacketOpcode::VertexAttrib3f);
        putI32(p, loc); putF32(p + 4, x); putF32(p + 8, y); putF32(p + 12, z);
    }
    void addVertexAttrib2f(int32_t loc, float x, float y) {
        uint8_t* p = addRecord(DrawPacketOpcode::VertexAttrib2f);
        putI32(p, loc); putF32(p + 4, x); putF32(p + 8, y);
    }
    void addGenTextures(uint32_t n, uint32_t* out) {
        uint8_t* p = addRecord(DrawPacketOpcode::GenTextures);
        putU32(p, n); putPtr(p + 4, out);
    }
    void addTexParameterf(uint32_t target, uint32_t pname, float param) {
        uint8_t* p = addRecord(DrawPacketOpcode::TexParameterf);
        putU32(p, target); putU32(p + 4, pname);
        float f = param; std::memcpy(p + 8, &f, 4);
    }
    void addTexParameteri(uint32_t target, uint32_t pname, int32_t param) {
        uint8_t* p = addRecord(DrawPacketOpcode::TexParameteri);
        putU32(p, target); putU32(p + 4, pname); putI32(p + 8, param);
    }
    const void* addTexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                              int32_t w, int32_t h, int32_t border, uint32_t format,
                              uint32_t type, const void* pixels) {
        uint8_t* p = addRecord(DrawPacketOpcode::TexImage2D);
        putU32(p, target); putI32(p + 4, level); putU32(p + 8, internalFormat);
        putI32(p + 12, w); putI32(p + 16, h); putI32(p + 20, border);
        putU32(p + 24, format); putU32(p + 28, type);
        // Pixels are a caller-lifetime buffer (often a member vector that is
        // refilled or cleared right after recording) — the executor replays
        // the address after the producer's frame returns, so pin a copy into
        // the writer arena, exactly like addBufferData does for vertices.
        // (2026-10-15) RETURNS the pointer the executor will hand to
        // onTexImage2D — the pinned arena copy, or the original when no copy
        // was made. Callers that register a pending-upload completion keyed
        // by the pixel pointer MUST key it by this returned pointer: the
        // executor's noteTexImageUploaded lookup uses the arena copy's
        // address, so keying by the caller's vector races a guaranteed miss
        // (the plane-ready bug: planeTexReady_ never fired and every plane
        // group fell back to sceneTex_ = the flat gray buildings).
        if (pixels && w > 0 && h > 0) {
            // Bytes per texel follow the TYPE for the packed 16-bit forms
            // (UNSIGNED_SHORT and the 4444 / 5551 / 565 layouts): 2 bytes, not
            // 4 bytes per channel-set. Copying 4 bytes overran the caller's
            // 2-byte buffer (the RGBA4444 warning-page upload, 2026-10-16).
            const bool packed16 = type == 0x1403u || type == 0x8033u ||
                                  type == 0x8034u || type == 0x8363u;
            const size_t bpp = packed16 ? 2
                              : (format == GL_RGB) ? 3
                              : (format == GL_RED) ? 1 : 4;
            const void* pinned = pinData(pixels, static_cast<size_t>(w) * h * bpp);
            putPtr(p + 32, pinned);
            return pinned;
        }
        putPtr(p + 32, pixels);
        return pixels;
    }
    // Perf lane: the producer HANDS OVER the pixel buffer. It is moved into the writer arena (no 50 MB copy) and
    // freed when the frame writer dies after the replay — the original's SetResident policy (0x38980c: once the
    // texture image is on the GPU the CPU copy is released). Returns the pointer the executor will pass to
    // onTexImage2D (key a registerPendingUpload completion with it, exactly like addTexImage2D). The vector must
    // hold at least w*h*bytesPerTexel bytes; an empty vector records a null pixel pointer.
    const void* addTexImage2DOwned(uint32_t target, int32_t level, uint32_t internalFormat,
                                   int32_t w, int32_t h, int32_t border, uint32_t format,
                                   uint32_t type, std::vector<uint8_t>&& pixels) {
        uint8_t* p = addRecord(DrawPacketOpcode::TexImage2D);
        putU32(p, target); putI32(p + 4, level); putU32(p + 8, internalFormat);
        putI32(p + 12, w); putI32(p + 16, h); putI32(p + 20, border);
        putU32(p + 24, format); putU32(p + 28, type);
        const void* stable = pixels.empty() ? nullptr : static_cast<const void*>(pixels.data());
        if (!pixels.empty()) dataArena_.push_back(std::move(pixels));
        putPtr(p + 32, stable);
        return stable;
    }
    // FBO render-target setup (BLOCK_J J17: ALScreenImpGLES ctor sequence —
    // opcodes 0x1E-0x24 build color texture + depth24-stencil8 renderbuffer).
    void addGenFramebuffers(uint32_t n, uint32_t* out) {
        uint8_t* p = addRecord(DrawPacketOpcode::GenFramebuffers);
        putU32(p, n); putPtr(p + 4, out);
    }
    void addBindFramebuffer(uint32_t target, uint32_t fbo) {
        uint8_t* p = addRecord(DrawPacketOpcode::BindFramebuffer);
        putU32(p, target); putU32(p + 4, fbo);
    }
    void addFramebufferTexture2D(uint32_t target, uint32_t attachment,
                                 uint32_t textarget, uint32_t texture, int32_t level) {
        uint8_t* p = addRecord(DrawPacketOpcode::FramebufferTexture2D);
        putU32(p, target); putU32(p + 4, attachment); putU32(p + 8, textarget);
        putU32(p + 12, texture); putI32(p + 16, level);
    }
    void addGenRenderbuffers(uint32_t n, uint32_t* out) {
        uint8_t* p = addRecord(DrawPacketOpcode::GenRenderbuffers);
        putU32(p, n); putPtr(p + 4, out);
    }
    void addBindRenderbuffer(uint32_t target, uint32_t rb) {
        uint8_t* p = addRecord(DrawPacketOpcode::BindRenderbuffer);
        putU32(p, target); putU32(p + 4, rb);
    }
    void addRenderbufferStorage(uint32_t target, uint32_t internalFormat, int32_t w, int32_t h) {
        uint8_t* p = addRecord(DrawPacketOpcode::RenderbufferStorage);
        putU32(p, target); putU32(p + 4, internalFormat); putI32(p + 8, w); putI32(p + 12, h);
    }
    void addFramebufferRenderbuffer(uint32_t target, uint32_t attachment,
                                    uint32_t rbTarget, uint32_t rb) {
        uint8_t* p = addRecord(DrawPacketOpcode::FramebufferRenderbuffer);
        putU32(p, target); putU32(p + 4, attachment); putU32(p + 8, rbTarget); putU32(p + 12, rb);
    }
    // Order tags (J17): opcode 0x3D tags a producer batch with submission order;
    // opcode 0x3C is the render thread's queue advance (CurrentOrder++).
    void addLastPacketOrder(uint32_t order) {
        putU32(addRecord(DrawPacketOpcode::LastPacketOrder), order);
    }
    void addCurrentOrder() { addRecord(DrawPacketOpcode::CurrentOrder); }
    void addSwapBuffers() { addRecord(DrawPacketOpcode::SwapBuffers); }
    void addEndOfFrame() { addRecord(DrawPacketOpcode::EndOfFrame); }
    void addSetTest() { addRecord(DrawPacketOpcode::SetTest); }
    void addSetBlend() { addRecord(DrawPacketOpcode::SetBlend); }

    // Record a raw payload verbatim (used by the material/draw-bind path).
    void addRaw(DrawPacketOpcode op, const void* payload, uint16_t payloadSize) {
        uint8_t* p = addWriteWork(op, payloadSize);
        if (payload && payloadSize) std::memcpy(p, payload, payloadSize);
    }

    const std::vector<uint8_t>& data() const { flushQuads(); return records_; }
    size_t size() const { flushQuads(); return records_.size(); }
    bool empty() const { flushQuads(); return records_.empty(); }

    // ── payload primitives ──
    static void putU32(uint8_t* p, uint32_t v) {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
        p[2] = static_cast<uint8_t>(v >> 16);
        p[3] = static_cast<uint8_t>(v >> 24);
    }
    static void putI32(uint8_t* p, int32_t v) { putU32(p, static_cast<uint32_t>(v)); }
    static void putF32(uint8_t* p, float f) {
        uint32_t u; std::memcpy(&u, &f, sizeof(u)); putU32(p, u);
    }
    static void putPtr(uint8_t* p, const void* ptr) {
        // Store the pointer at native width (kPtrSize) — the 32-bit binary
        // packed 4-byte pointers; the clean-room wire must carry 8-byte
        // pointers on 64-bit hosts or replayed addresses truncate.
        uintptr_t v = reinterpret_cast<uintptr_t>(ptr);
        for (size_t i = 0; i < kPtrSize; ++i)
            p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
    }

private:
    // The pending flat-quad run (see addFlatQuad).
    struct PendingQuads {
        bool active = false;
        bool stateBlock = false;
        uint32_t vbo = 0, program = 0;
        int32_t uResolution = -1, uColor = -1;
        int width = 0, height = 0;
        float r = 0, g = 0, b = 0, a = 0;
        std::vector<float> verts;  // 12 floats (6 vertices x xy) per quad
    } pq_;

    // Writes the pending run as the per-quad record sequence of QuadTextEmitter::emitQuad, once, for n quads.
    void emitQuadRun() {
        if (!pq_.active) return;
        pq_.active = false;  // first: the record helpers below re-enter addWriteWork
        const size_t quads = pq_.verts.size() / 12;
        addBindBuffer(0x8892u /*GL_ARRAY_BUFFER*/, pq_.vbo);
        addBufferData(0x8892u, pq_.verts.size() * sizeof(float), pq_.verts.data(), 0x88E8u /*GL_DYNAMIC_DRAW*/);
        addUseProgram(pq_.program);
        addEnableVertexAttribArray(0);
        addVertexAttribPointer(0, 2, 0x1406u /*GL_FLOAT*/, 8, 0);
        addEnableVertexAttribArray(1);
        addVertexAttribPointer(1, 2, 0x1406u, 8, 8);
        if (pq_.stateBlock) {
            if (pq_.uResolution >= 0)
                addUniform2f(pq_.uResolution, static_cast<float>(pq_.width), static_cast<float>(pq_.height));
            addEnable(0x0BE2u /*GL_BLEND*/);
            addBlendFunc(0x0302u /*GL_SRC_ALPHA*/, 0x0303u /*GL_ONE_MINUS_SRC_ALPHA*/);
        }
        if (pq_.uColor >= 0) addUniform4f(pq_.uColor, pq_.r, pq_.g, pq_.b, pq_.a);
        addDrawArrays(0x0004u /*GL_TRIANGLES*/, 0, static_cast<uint32_t>(6 * quads));
        pq_.verts.clear();
    }

    std::vector<uint8_t> records_;
    uint32_t drawRecords_ = 0;
    // Pinned payload storage for pointer-carrying records (addBufferData +
    // the *fv/*Ptr uniform records): the executor replays recorded ADDRESSES
    // after the producer's frame has returned, so producer-lifetime buffers
    // (locals/stack) must not be referenced. Each pinned chunk is a separate
    // heap vector — its data() address survives arena growth.
    std::vector<std::vector<uint8_t>> dataArena_;
};


// ── GL command sink: the abstract GL backend the executor drives ──
// Implementations translate opcodes into real GL (GLRenderer in gl_renderer.h)
// or record them (tests). Clean-room sink covers the opcodes the re-implementation
// actually emits; opcodes that are merely documented in J17 but not emitted yet
// default to no-op so a replayed stream never faults on an unimplemented opcode.
class DrawCommandSink {
public:
    virtual ~DrawCommandSink() = default;

    virtual void onEnable(uint32_t cap) { (void)cap; }
    virtual void onDisable(uint32_t cap) { (void)cap; }
    virtual void onEnableVertexAttribArray(uint32_t index) { (void)index; }
    virtual void onDisableVertexAttribArray(uint32_t index) { (void)index; }
    virtual void onBindTexture(uint32_t target, uint32_t texture) { (void)target; (void)texture; }
    virtual void onActiveTexture(uint32_t unit) { (void)unit; }
    virtual void onCullFace(uint32_t mode) { (void)mode; }
    virtual void onBlendEquation(uint32_t mode) { (void)mode; }
    virtual void onBlendEquationSeparate(uint32_t rgb, uint32_t alpha) { (void)rgb; (void)alpha; }
    virtual void onBlendFunc(uint32_t sfactor, uint32_t dfactor) { (void)sfactor; (void)dfactor; }
    virtual void onBlendFuncSeparate(uint32_t sr, uint32_t dr, uint32_t sa, uint32_t da) { (void)sr; (void)dr; (void)sa; (void)da; }
    virtual void onDeleteTextures(uint32_t n, uint32_t* textures) { (void)n; (void)textures; }
    virtual void onGenTextures(uint32_t n, uint32_t* textures) { (void)n; (void)textures; }
    virtual void onTexParameteri(uint32_t target, uint32_t pname, int32_t param) { (void)target; (void)pname; (void)param; }
    virtual void onTexParameterf(uint32_t target, uint32_t pname, float param) { (void)target; (void)pname; (void)param; }
    virtual void onTexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                              int32_t w, int32_t h, int32_t border, uint32_t format,
                              uint32_t type, const void* pixels) { (void)target; (void)level; (void)internalFormat; (void)w; (void)h; (void)border; (void)format; (void)type; (void)pixels; }
    virtual void onCompressedTexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                                        int32_t w, int32_t h, int32_t border, uint32_t size,
                                        const void* data) { (void)target; (void)level; (void)internalFormat; (void)w; (void)h; (void)border; (void)size; (void)data; }
    virtual void onTexSubImage2D(uint32_t target, int32_t level, int32_t x, int32_t y,
                                 int32_t w, int32_t h, uint32_t format, uint32_t type,
                                 const void* pixels) { (void)target; (void)level; (void)x; (void)y; (void)w; (void)h; (void)format; (void)type; (void)pixels; }
    virtual void onUniform1f(int32_t loc, float f) { (void)loc; (void)f; }
    virtual void onUniform1i(int32_t loc, int32_t i) { (void)loc; (void)i; }
    virtual void onUniform2f(int32_t loc, float x, float y) { (void)loc; (void)x; (void)y; }
    virtual void onUniform3f(int32_t loc, float x, float y, float z) { (void)loc; (void)x; (void)y; (void)z; }
    virtual void onUniform4f(int32_t loc, float r, float g, float b, float a) { (void)loc; (void)r; (void)g; (void)b; (void)a; }
    virtual void onUniform1iv(int32_t loc, const int* v) { (void)loc; (void)v; }
    virtual void onUniform2fv(int32_t loc, const float* v) { (void)loc; (void)v; }
    virtual void onUniform3fv(int32_t loc, const float* v) { (void)loc; (void)v; }
    virtual void onUniform4fv(int32_t loc, const float* v) { (void)loc; (void)v; }
    virtual void onUniformMatrix4fv(int32_t loc, const float* m, int count) { (void)loc; (void)m; (void)count; }
    virtual void onUniformMatrix3fv(int32_t loc, const float* m, int count) { (void)loc; (void)m; (void)count; }
    virtual void onUniformMatrix2fv(int32_t loc, const float* m, int count) { (void)loc; (void)m; (void)count; }
    virtual void onDeleteProgram(uint32_t program) { (void)program; }
    virtual void onDeleteShader(uint32_t shader) { (void)shader; }
    virtual void onGetIntegerv(uint32_t pname, int32_t* out) { (void)pname; (void)out; }
    virtual void onGenFramebuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void onDeleteFramebuffers(uint32_t n, const uint32_t* fb) { (void)n; (void)fb; }
    virtual void onBindFramebuffer(uint32_t target, uint32_t fbo) { (void)target; (void)fbo; }
    virtual void onFramebufferTexture2D(uint32_t target, uint32_t attachment,
                                        uint32_t textarget, uint32_t texture, int32_t level) { (void)target; (void)attachment; (void)textarget; (void)texture; (void)level; }
    virtual void onGenRenderbuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void onBindRenderbuffer(uint32_t target, uint32_t rb) { (void)target; (void)rb; }
    virtual void onDeleteRenderbuffers(uint32_t n, const uint32_t* rb) { (void)n; (void)rb; }
    virtual void onRenderbufferStorage(uint32_t target, uint32_t internalFormat, int32_t w, int32_t h) { (void)target; (void)internalFormat; (void)w; (void)h; }
    virtual void onFramebufferRenderbuffer(uint32_t target, uint32_t attachment,
                                           uint32_t rbTarget, uint32_t rb) { (void)target; (void)attachment; (void)rbTarget; (void)rb; }
    virtual void onViewport(int32_t x, int32_t y, int32_t w, int32_t h) { (void)x; (void)y; (void)w; (void)h; }
    virtual void onClearColor(float r, float g, float b, float a) { (void)r; (void)g; (void)b; (void)a; }
    virtual void onClearStencil(int32_t s) { (void)s; }
    virtual void onClear(uint32_t mask) { (void)mask; }
    virtual void onScissor(int32_t x, int32_t y, int32_t w, int32_t h) { (void)x; (void)y; (void)w; (void)h; }
    virtual void onGenBuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void onDeleteBuffers(uint32_t n, const uint32_t* bufs) { (void)n; (void)bufs; }
    virtual void onBindBuffer(uint32_t target, uint32_t buffer) { (void)target; (void)buffer; }
    virtual void onBufferData(uint32_t target, size_t size, const void* data, uint32_t usage) { (void)target; (void)size; (void)data; (void)usage; }
    virtual void onVertexAttribPointer(uint32_t index, int32_t size, uint32_t type, int32_t stride, int32_t offsetBytes) { (void)index; (void)size; (void)type; (void)stride; (void)offsetBytes; }
    virtual void onVertexAttrib4f(int32_t loc, float x, float y, float z, float w) { (void)loc; (void)x; (void)y; (void)z; (void)w; }
    virtual void onVertexAttrib3f(int32_t loc, float x, float y, float z) { (void)loc; (void)x; (void)y; (void)z; }
    virtual void onVertexAttrib2f(int32_t loc, float x, float y) { (void)loc; (void)x; (void)y; }
    virtual void onDrawElements(uint32_t mode, uint32_t count, uint32_t type, uint32_t offsetBytes) { (void)mode; (void)count; (void)type; (void)offsetBytes; }
    virtual void onDrawArrays(uint32_t mode, int32_t first, uint32_t count) { (void)mode; (void)first; (void)count; }
    virtual void onUseProgram(uint32_t program) { (void)program; }
    virtual void onSwapBuffers() {}
    virtual void onEndOfFrame() {}
    virtual void onCurrentOrder() {}
    virtual void onLastPacketOrder(uint32_t order) { (void)order; }
    virtual void onSetupShader(uint32_t program, uint32_t shaderIndex) { (void)program; (void)shaderIndex; }
    virtual void onSetTest() {}
    virtual void onSetBlend() {}
    virtual void onSetDrawBindIndexData(const uint32_t* fields) { (void)fields; }
    virtual void onDepthMask(bool write) { (void)write; }
};

// ── Consumer-side executor (ALDrawPacketGLES::ExecPacketMain equivalent) ──
// Walks a {opcode, payload} record stream and dispatches each record to the
// sink. Returns the number of records executed; stops on EndOfFrame (0x3B)
// or on the requested stopOp — the frame boundaries of the render loop.
class DrawPacketExecutor {
public:
    // Executes all records in [writer]'s buffer. Returns record count.
    size_t execPackets(const DrawPacketWriter& writer, DrawCommandSink& sink) {
        return execRange(writer.data().data(), writer.data().size(), sink);
    }

    // Executes until (and including) the EndOfFrame marker — the render thread's
    // per-frame replay (J17 DrawThreadFunc step e). Returns records executed.
    size_t execFrame(const DrawPacketWriter& writer, DrawCommandSink& sink) {
        return execUntil(writer.data().data(), writer.data().size(), sink,
                         DrawPacketOpcode::EndOfFrame);
    }

    // ── Optional per-opcode profiling (DGF_FRAMETIME set) ──
    static bool profiling() {
        static const bool on = std::getenv("DGF_FRAMETIME") != nullptr;
        return on;
    }
    double worstMs_ = 0.0;
    int worstOp_ = -1;
    size_t worstIdx_ = 0;
    double totalMs_[256] = {};

    // Executes a raw byte range as packets.
    size_t execRange(const uint8_t* data, size_t size, DrawCommandSink& sink) {
        return execUntil(data, size, sink, static_cast<DrawPacketOpcode>(0xFF));
    }

private:
    size_t execUntil(const uint8_t* data, size_t size, DrawCommandSink& sink,
                     DrawPacketOpcode stopOp) {
        size_t off = 0;
        size_t records = 0;
        while (off + 4 <= size) {
            const uint8_t opcode = data[off];
            const uint16_t payloadSize =
                static_cast<uint16_t>(data[off + 1]) |
                (static_cast<uint16_t>(data[off + 2]) << 8);
            const uint8_t* payload = data + off + 4;
            if (off + 4 + payloadSize > size) break;  // truncated — defensive

            const DrawPacketOpcode op = static_cast<DrawPacketOpcode>(opcode);
            if (profiling()) {
                const auto t0 = std::chrono::steady_clock::now();
                dispatch(op, payload, payloadSize, sink);
                const double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
                if (ms > worstMs_) { worstMs_ = ms; worstOp_ = opcode;
                                     worstIdx_ = records; }
                totalMs_[opcode] += ms;
            } else {
                dispatch(op, payload, payloadSize, sink);
            }
            records++;

            if (op == stopOp || op == DrawPacketOpcode::EndOfFrame) {
                break;  // frame boundary: end replay (J17: 0x3B breaks the loop)
            }
            if (op == DrawPacketOpcode::DrawArrays) {
                static const bool wireDump = [] {
                    const char* e = std::getenv("DGF_WIRE_DUMP");
                    return e && e[0] == '1';
                }();
                if (wireDump) {
                    const uint32_t wc = static_cast<uint32_t>(payload[8]) |
                          (static_cast<uint32_t>(payload[9]) << 8) |
                          (static_cast<uint32_t>(payload[10]) << 16) |
                          (static_cast<uint32_t>(payload[11]) << 24);
                    if (wc == 87 || wc == 354 || wc == 441)
                        std::fprintf(stderr,
                                     "[wire] rec=%zu off=%zu psz=%u bytes=%02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x\n",
                                     records - 1, off, (unsigned)payloadSize,
                                     payload[0], payload[1], payload[2],
                                     payload[3], payload[4], payload[5],
                                     payload[6], payload[7], payload[8],
                                     payload[9], payload[10], payload[11]);
                }
            }
            off += 4 + payloadSize;
        }
        return records;
    }

    void dispatch(DrawPacketOpcode op, const uint8_t* p, uint16_t n, DrawCommandSink& sink) {
        (void)n;  // payload size actually comes from the record header
        auto u32 = [p](size_t i) -> uint32_t {
            return static_cast<uint32_t>(p[i]) |
                   (static_cast<uint32_t>(p[i + 1]) << 8) |
                   (static_cast<uint32_t>(p[i + 2]) << 16) |
                   (static_cast<uint32_t>(p[i + 3]) << 24);
        };
        auto i32 = [&](size_t i) -> int32_t { return static_cast<int32_t>(u32(i)); };
        auto f32 = [&](size_t i) -> float {
            const uint32_t u = u32(i);
            float f;
            std::memcpy(&f, &u, sizeof(f));
            return f;
        };
        auto ptr = [&](size_t i) -> const void* {
            uintptr_t v = 0;
            for (size_t b = 0; b < kPtrSize; ++b)
                v |= static_cast<uintptr_t>(p[i + b]) << (8 * b);
            return reinterpret_cast<const void*>(v);
        };

        switch (op) {
            case DrawPacketOpcode::ActiveTexture:        sink.onActiveTexture(u32(0)); break;
            case DrawPacketOpcode::Enable:                 sink.onEnable(u32(0)); break;
            case DrawPacketOpcode::Disable:                sink.onDisable(u32(0)); break;
            case DrawPacketOpcode::EnableVertexAttribArray: sink.onEnableVertexAttribArray(u32(0)); break;
            case DrawPacketOpcode::DisableVertexAttribArray: sink.onDisableVertexAttribArray(u32(0)); break;
            case DrawPacketOpcode::BindTexture:            sink.onBindTexture(u32(0), u32(4)); break;
            case DrawPacketOpcode::DeleteTextures: {
                // ARM-exact DeleteTextures (0x24): the record carries ONE
                // texture NAME, not a count (resources.h ALTexture::
                // SetResident — "the dispatch hardcodes the count to 1 and
                // deletes the name at op-0. Confirmed."). The old dispatch
                // passed the name as the count with a NULL array: glibc
                // walked the null pointer and aborted the desktop build
                // ("double free or corruption"), and any sink that trusted
                // the bogus count deleted arbitrary GL objects. Releasing a
                // texture now deletes exactly its own name; a re-upload
                // gets a fresh glGenTextures name from the loader.
                uint32_t delName = u32(0);
                sink.onDeleteTextures(1, &delName);
                break;
            }
            case DrawPacketOpcode::CullFace:               sink.onCullFace(u32(0)); break;
            case DrawPacketOpcode::BlendEquation:          sink.onBlendEquation(u32(0)); break;
            case DrawPacketOpcode::BlendEquationSeparate:  sink.onBlendEquationSeparate(u32(0), u32(4)); break;
            case DrawPacketOpcode::BlendFunc:              sink.onBlendFunc(u32(0), u32(4)); break;
            case DrawPacketOpcode::BlendFuncSeparate:      sink.onBlendFuncSeparate(u32(0), u32(4), u32(8), u32(12)); break;
            case DrawPacketOpcode::GenTextures:            sink.onGenTextures(u32(0), reinterpret_cast<uint32_t*>(const_cast<void*>(ptr(4)))); break;
            case DrawPacketOpcode::TexParameteri:          sink.onTexParameteri(u32(0), u32(4), i32(8)); break;
            case DrawPacketOpcode::TexParameterf:          sink.onTexParameterf(u32(0), u32(4), f32(8)); break;
            case DrawPacketOpcode::TexImage2D:             sink.onTexImage2D(u32(0), i32(4), u32(8), i32(12), i32(16), i32(20), u32(24), u32(28), ptr(32)); break;
            case DrawPacketOpcode::CompressedTexImage2D:   sink.onCompressedTexImage2D(u32(0), i32(4), u32(8), i32(12), i32(16), i32(20), u32(24), ptr(28)); break;
            case DrawPacketOpcode::TexSubImage2D:          sink.onTexSubImage2D(u32(0), i32(4), i32(8), i32(12), i32(16), i32(20), u32(24), u32(28), ptr(32)); break;
            case DrawPacketOpcode::Uniform1f:              sink.onUniform1f(i32(0), f32(4)); break;
            case DrawPacketOpcode::Uniform1i:              sink.onUniform1i(i32(0), i32(4)); break;
            case DrawPacketOpcode::Uniform2f:              sink.onUniform2f(i32(0), f32(4), f32(8)); break;
            case DrawPacketOpcode::Uniform3f:              sink.onUniform3f(i32(0), f32(4), f32(8), f32(12)); break;
            case DrawPacketOpcode::Uniform4f:              sink.onUniform4f(i32(0), f32(4), f32(8), f32(12), f32(16)); break;
            case DrawPacketOpcode::Uniform1iv:             sink.onUniform1iv(i32(0), reinterpret_cast<const int*>(ptr(4))); break;
            case DrawPacketOpcode::Uniform2fv:             sink.onUniform2fv(i32(0), static_cast<const float*>(ptr(4))); break;
            case DrawPacketOpcode::Uniform3fv:             sink.onUniform3fv(i32(0), static_cast<const float*>(ptr(4))); break;
            case DrawPacketOpcode::Uniform4fv:             sink.onUniform4fv(i32(0), static_cast<const float*>(ptr(4))); break;
            case DrawPacketOpcode::DeleteProgram:          sink.onDeleteProgram(u32(0)); break;
            case DrawPacketOpcode::DeleteShader:           sink.onDeleteShader(u32(0)); break;
            case DrawPacketOpcode::GetIntegerv:            sink.onGetIntegerv(u32(0), reinterpret_cast<int32_t*>(const_cast<void*>(ptr(4)))); break;
            case DrawPacketOpcode::GenFramebuffers:        sink.onGenFramebuffers(u32(0), reinterpret_cast<uint32_t*>(const_cast<void*>(ptr(4)))); break;
            case DrawPacketOpcode::BindFramebuffer:        sink.onBindFramebuffer(u32(0), u32(4)); break;
            case DrawPacketOpcode::FramebufferTexture2D:   sink.onFramebufferTexture2D(u32(0), u32(4), u32(8), u32(12), i32(16)); break;
            case DrawPacketOpcode::GenRenderbuffers:       sink.onGenRenderbuffers(u32(0), reinterpret_cast<uint32_t*>(const_cast<void*>(ptr(4)))); break;
            case DrawPacketOpcode::BindRenderbuffer:       sink.onBindRenderbuffer(u32(0), u32(4)); break;
            case DrawPacketOpcode::RenderbufferStorage:    sink.onRenderbufferStorage(u32(0), u32(4), i32(8), i32(12)); break;
            case DrawPacketOpcode::FramebufferRenderbuffer: sink.onFramebufferRenderbuffer(u32(0), u32(4), u32(8), u32(12)); break;
            case DrawPacketOpcode::Viewport:               sink.onViewport(i32(0), i32(4), i32(8), i32(12)); break;
            case DrawPacketOpcode::ClearColor:             sink.onClearColor(f32(0), f32(4), f32(8), f32(12)); break;
            case DrawPacketOpcode::ClearStencil:           sink.onClearStencil(i32(0)); break;
            case DrawPacketOpcode::Clear:                  sink.onClear(u32(0)); break;
            case DrawPacketOpcode::Scissor:                sink.onScissor(i32(0), i32(4), i32(8), i32(12)); break;
            case DrawPacketOpcode::BufferData:             sink.onBufferData(u32(0), u32(4), ptr(8), u32(8 + kPtrSize)); break;
            case DrawPacketOpcode::DeleteBuffers:          sink.onDeleteBuffers(u32(0), static_cast<const uint32_t*>(nullptr)); break;
            case DrawPacketOpcode::BindBuffer:             sink.onBindBuffer(u32(0), u32(4)); break;
            case DrawPacketOpcode::VertexAttribPointer:    sink.onVertexAttribPointer(u32(0), i32(4), u32(8), i32(12), i32(16)); break;
            case DrawPacketOpcode::UniformMatrix4fv:       sink.onUniformMatrix4fv(i32(0), static_cast<const float*>(ptr(8)), i32(4)); break;
            case DrawPacketOpcode::UniformMatrix3fv:       sink.onUniformMatrix3fv(i32(0), static_cast<const float*>(ptr(8)), i32(4)); break;
            case DrawPacketOpcode::UniformMatrix2fv:       sink.onUniformMatrix2fv(i32(0), static_cast<const float*>(ptr(8)), i32(4)); break;
            case DrawPacketOpcode::DrawArrays: {
                // (2026-10-15) the large-draw replay probe: the area-object
                // groups emit >100-vertex DrawArrays that never showed in
                // the GL trace — census every distinct count that reaches
                // the sink (DGF_REPLAY_CENSUS).
                const uint32_t dcount = u32(8);
                if (dcount > 100 && std::getenv("DGF_REPLAY_CENSUS")) {
                    static std::map<uint32_t, uint32_t> bigCounts;
                    static uint32_t distinctDumped = 0;
                    auto it = bigCounts.find(dcount);
                    const bool isNew = (it == bigCounts.end());
                    if (isNew) {
                        bigCounts[dcount] = 1;
                        // (2026-10-15b) dump EVERY new distinct count — the
                        // one-shot-at-24 dump missed the corridor's area
                        // groups (the boot's map primitives filled the
                        // window first).
                        std::fprintf(stderr, "[replay-new] count=%u\n", dcount);
                    } else {
                        ++it->second;
                    }
                    (void)distinctDumped;
                }
                sink.onDrawArrays(u32(0), i32(4), u32(8)); break;
            }
            case DrawPacketOpcode::VertexAttrib4f:         sink.onVertexAttrib4f(i32(0), f32(4), f32(8), f32(12), f32(16)); break;
            case DrawPacketOpcode::VertexAttrib3f:         sink.onVertexAttrib3f(i32(0), f32(4), f32(8), f32(12)); break;
            case DrawPacketOpcode::VertexAttrib2f:         sink.onVertexAttrib2f(i32(0), f32(4), f32(8)); break;
            case DrawPacketOpcode::DrawElements:           sink.onDrawElements(u32(0), u32(4), u32(8), u32(12)); break;
            case DrawPacketOpcode::UniformMatrix4fvSingle: sink.onUniformMatrix4fv(i32(0), reinterpret_cast<const float*>(p + 4), 1); break;
            case DrawPacketOpcode::UniformMatrix3fvSingle: sink.onUniformMatrix3fv(i32(0), reinterpret_cast<const float*>(p + 4), 1); break;
            case DrawPacketOpcode::UniformMatrix2fvSingle: sink.onUniformMatrix2fv(i32(0), reinterpret_cast<const float*>(p + 4), 1); break;
            case DrawPacketOpcode::UseProgram:             sink.onUseProgram(u32(0)); break;
            case DrawPacketOpcode::SwapBuffers:            sink.onSwapBuffers(); break;
            case DrawPacketOpcode::EndOfFrame:             sink.onEndOfFrame(); break;
            case DrawPacketOpcode::CurrentOrder:           sink.onCurrentOrder(); break;
            case DrawPacketOpcode::LastPacketOrder:        sink.onLastPacketOrder(u32(0)); break;
            case DrawPacketOpcode::SetupShader:            sink.onSetupShader(u32(0), u32(4)); break;
            case DrawPacketOpcode::SetTest:                sink.onSetTest(); break;
            case DrawPacketOpcode::SetBlend:               sink.onSetBlend(); break;
            case DrawPacketOpcode::SetDrawBindIndexData:   sink.onSetDrawBindIndexData(reinterpret_cast<const uint32_t*>(p)); break;
            case DrawPacketOpcode::DepthMask:              sink.onDepthMask(u32(0) != 0); break;
            default: break;
        }
    }
};

// ── Overspeed warning pulse (BLOCK_D_DEPARTURE.md D6.5 procSpeedMeter) ──
// The cab's overspeed warning icon is driven by a free-running counter in
// a 0x78 (120)-frame cycle: visible while the counter is below 0x3d (61),
// and its vertical offset slides via the triangle-wave
// `0x80 - (counter * 0x80) / 0x3c` (128 px down to 0 over the visible
// half) — the icon blinks AND slides, gated on the overspeed flag.
inline void overspeedPulsePhase(int frame, bool& visible, int& yOffsetPx) {
    const int c = frame < 0 ? 0 : (frame % 120);
    visible = c < 0x3d;
    yOffsetPx = 0x80 - (c * 0x80) / 0x3c;
}


// ── Line-select completion badge (BLOCK_C Entry_MenuCommandSprite_0 slot
// 0xc): a row shows the "NEW" marker while new_notice is set, else the
// clear-rank badge when clear_rank != 0 (the original's sprite texture id
// = clear_rank + 0x15a). Pure: kind 0 = no badge, 1 = NEW, 2 = rank.
inline int completionBadgeKind(int clearRank, int newNotice) {
    if (newNotice != 0) return 1;
    if (clearRank != 0) return 2;
    return 0;
}

// ── Navi forecast strip (BLOCK_D D6.8 `_put_eventtrigger`): the cab's
// scrolling upcoming-events forecast — the next N rail-trig events ahead
// of the train render as ticks along a strip, their x proportional to the
// remaining distance; speed-limit types 0x35..0x4d carry the posted value
// ((type-0x34)*5 km/h — the same formula setSpeedLimitEvent uses).
// Pure: fills out[] with {x01, kind} pairs for events sorted ascending by
// pos within [runPos, runPos + maxDist). kind: 0 = plain, 1 = speed limit.
// Returns the tick count.
inline int naviStripTicks(const int* types, const float* poss, int n,
                          float runPos, float maxDist,
                          float outX[8], int outKind[8], int cap = 8) {
    int count = 0;
    if (maxDist <= 0.0f) return 0;
    for (int i = 0; i < n && count < cap; ++i) {
        const float d = poss[i] - runPos;
        if (d < 0.0f) continue;                 // behind the train
        if (d > maxDist) break;                 // beyond the forecast window
        outX[count] = d / maxDist;              // 0..1 normalized across the strip
        const int t = types[i];
        outKind[count] = (t >= 0x35 && t <= 0x4d) ? 1 : 0;
        ++count;
    }
    return count;
}

// ── G-sensor gauge phase (BLOCK_F "G-sensor gauge", judgeGSensorFrame):
// the cab gauge previews the rough-ride power against the penalty bands —
// green < 70, yellow 70..90, red ≥ 90 (the 70 warning / 90 penalty
// thresholds, judgeTbl-verified). Pure helper for the HUD color logic.
inline int gsensorGaugePhase(float power) {
    if (power >= 90.0f) return 2;
    if (power >= 70.0f) return 1;
    return 0;
}

// ── Diatime dual-clock text (BLOCK_D __update_drawtime): the cab HUD
// renders two HH:MM:SS clocks — the live current time and the scheduled
// arrival time; both decompose with % 86400 (24 h) then /3600/%60/%60.
// Pure: given the seconds-of-day clock, fills the 8-char "HH:MM:SS" buffer.
inline void diatimeClockText(int seconds, char out[9]) {
    const int day = seconds % 86400;
    const int h = day / 3600;
    const int m = (day % 3600) / 60;
    const int s = day % 60;
    std::snprintf(out, 9, "%02d:%02d:%02d", h, m, s);
}

// ── Menu-sky crossfade (G8): the original α-blends between backdrop
// frames; the packet layer carries a one-shot 30-frame fade of the
// incoming entry over the outgoing one. Pure: given the fade's elapsed
// frames returns the incoming alpha 0..1 (the renderer draws old at full
// alpha and the new sky over it). ──
inline float menuSkyFadeAlpha(int elapsedFrames, int duration = 30) {
    if (elapsedFrames <= 0) return 0.0f;
    if (elapsedFrames >= duration) return 1.0f;
    return static_cast<float>(elapsedFrames) / static_cast<float>(duration);
}

}  // namespace dgf
