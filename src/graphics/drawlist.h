// drawlist.h — Engine-side retained-mode draw-packet layer (L3) for the
// byte-exact Densha de Go! graphics port.
//
// Ports the two load-bearing functions of the original ARM graphics engine
// ('dgf', image base 0x8000) and wires them to a thin GL-backend seam so the
// executor is testable with a live-less trace backend:
//
//   * ALScreenImp::DrawMain            0x26c564  — per-frame pass order + dispatch
//   * ALDrawPacketGLES::ExecPacketMain 0x393c74  — the per-opcode GL dispatcher
//   * ALDrawPacketGLES::ExecPacket     0x3935bc  — cursor walk (advances by the
//                                                  size ExecPacketMain returns)
//
// Confirmed against the Ghidra decompile AND the ARM disassembly of both
// functions (2026-08-18). Every opcode 0x00..0x41, its GL call, its argument
// order, the three cached-key checks (UseProgram 0x18, SetTest 0x3f, SetBlend
// 0x40), and the frame-boundary cache reset (0x3a -> CurrentTest/CurrentBlend/
// CurrentProgram = 0xffffffff / -1) match the original. See the per-opcode
// comments for the address + confirmed mapping.
//
// Architecture (matches the original producer -> queue -> single-consumer flow):
//
//   scene passes (ScreenImp::DrawMain dispatch loop, 0x26c564)
//     └─ Recorder: appends {opcode, aux, operands} in submission order
//          └─ retained byte queue (command order == execution order)
//               └─ Executor::run / Dispatch  (render thread, DrawThreadFunc 0x3942f0)
//                    └─ GLBackend seam  ← the only backend touch
//
// WIRE FORMAT. The opcode values are reused verbatim from the clean-room
// dgf::DrawPacketOpcode (spec/tables/draw_packet_opcodes.md, recovered from
// ExecPacketMain). The on-the-wire operand layout is the clean-room
// DrawPacketWriter's layout (src/render/draw_packet.h) — the authoritative
// producer that the L2 vertex-list emits into — so a packet written by the
// clean-room DrawPacketWriter replays correctly through this Executor (and
// vice versa). The clean-room layout is a 64-bit adaptation of the original
// 32-bit packet stream:
//   * pointer operands use native pointer width (kPacketPtrSize = sizeof(void*));
//     the 32-bit original packed them as 4-byte pointers. Scalar operands keep
//     their original 4-byte width and argument order, so the GL call + arg order
//     (the byte-exact target) is unchanged.
//   * a few of the original's pointer-to-scalar / tightly-packed operands are
//     normalized to by-value / 4-byte fields (e.g. the *fv/*iv locations, the
//     single-matrix ops, the vertex-attrib draws). These are the documented
//     clean-room adaptations; the GL call they feed is identical.
//
// The dispatcher returns the packet size in bytes (4 + operand bytes), or 0 for
// an unknown opcode — exactly the value ExecPacket uses to advance its cursor.
//
// 2D vs 3D: the original has no single "2D mode" GL call. 2D sprites and 3D
// geometry flow through the SAME ExecPacketMain queue; "2D vs 3D" is expressed
// by which program (UseProgram), matrix (UniformMatrix*fv) and viewport are
// active — all ordinary packets. So this seam has no Set2DMode method.
//
// GL-BACKEND SEAM: `GLBackend` is the abstract interface the executor drives
// (one virtual per GL op). `TraceBackend` (below) records the call sequence for
// byte-exact verification with no live GL context. The clean-room GLRenderer
// (src/render/gl_renderer.h, `class GLRenderer : public dgf::DrawCommandSink`)
// already implements the same per-opcode surface; a thin forwarder from
// GLBackend -> that sink is the integration point. This header does NOT rewrite
// it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../render/draw_packet.h"  // reuse dgf::DrawPacketOpcode (ground truth)

namespace dgf {
namespace gfx {

// Native pointer width for pointer-valued packet operands. The 32-bit original
// used 4-byte pointers; this keeps scalar operand widths identical to the
// original and only widens pointer operands on 64-bit hosts (clean-room rule).
inline constexpr size_t kPacketPtrSize = sizeof(void*);

// ── Record sizes (total record = 4-byte header + operands) ───────────────
// ARM-exact: matches the original ExecPacketMain (0x393c74) return value for
// each opcode, with pointer operands widened to the host pointer width
// (kPacketPtrSize; 4 in the 32-bit original, so these equal the ARM size on a
// 32-bit build). Scalar operands are 4 bytes; VertexAttribPointer's packed
// type/normalized/stride fields keep their original 2/1/2-byte widths.
struct PacketSize {
    static size_t record(DrawPacketOpcode op) {
        using O = DrawPacketOpcode;
        constexpr size_t K = kPacketPtrSize;
        switch (op) {
            // header-only (ARM size 4)
            case O::SwapBuffers: case O::EndOfFrame: case O::CurrentOrder:
            case O::SetTest: case O::SetBlend:
                return 4;
            // one 4-byte scalar (ARM size 8)
            case O::Enable: case O::Disable:
            case O::ActiveTexture: case O::CullFace: case O::BlendEquation:
            case O::DeleteTextures: case O::DeleteProgram: case O::DeleteShader:
            case O::ClearStencil: case O::Clear:
            case O::DeleteBuffers: case O::LastPacketOrder:
                return 8;
            // two 4-byte scalars (ARM size 12). SetupShader stores shader@4
            // only (op-0 unused in the original) -> same 12.
            case O::BlendEquationSeparate: case O::BlendFunc:
            case O::SetupShader:
                return 12;
            // three 4-byte scalars (ARM size 16)
            case O::TexParameteri: case O::DrawArrays:
                return 16;
            // four 4-byte scalars (ARM size 20)
            case O::BlendFuncSeparate: case O::RenderbufferStorage:
            case O::Viewport: case O::ClearColor: case O::Scissor:
                return 20;
            // six 4-byte scalars (ARM size 28)
            case O::SetDrawBindIndexData:
                return 28;
            // one pointer operand (ARM size 8)
            case O::EnableVertexAttribArray: case O::DisableVertexAttribArray:
            case O::UseProgram:
                return 4 + K;
            // one scalar + one pointer (ARM size 12)
            case O::BindTexture: case O::GenTextures:
            case O::Uniform1f: case O::Uniform1i:
            case O::GetIntegerv: case O::GenFramebuffers:
            case O::BindFramebuffer: case O::GenRenderbuffers:
            case O::BindRenderbuffer: case O::GenBuffers:
            case O::BindBuffer:
                return 8 + K;
            // two scalars + one pointer (ARM size 16)
            case O::Uniform2f: case O::VertexAttrib2f:
                return 12 + K;
            // three scalars + one pointer (ARM size 20)
            case O::Uniform3f: case O::FramebufferRenderbuffer:
            case O::BufferData: case O::VertexAttrib3f:
            case O::DrawElements:
                return 16 + K;
            // four scalars + one pointer (ARM size 24)
            case O::Uniform4f: case O::FramebufferTexture2D:
            case O::VertexAttrib4f: case O::UniformMatrix2fvSingle:
                return 20 + K;
            // seven scalars + data-ptr (ARM size 36)
            case O::CompressedTexImage2D:
                return 32 + K;
            // eight scalars + pixel-ptr (ARM size 40)
            case O::TexImage2D: case O::TexSubImage2D:
                return 36 + K;
            // location-ptr + array-ptr (ARM size 12)
            case O::Uniform1iv: case O::Uniform2fv:
            case O::Uniform3fv: case O::Uniform4fv:
                return 4 + 2 * K;
            // transpose + location-ptr + matrix-ptr (ARM size 16)
            case O::UniformMatrix4fv: case O::UniformMatrix3fv:
            case O::UniformMatrix2fv:
                return 8 + 2 * K;
            // packed type(u16)/norm(u8)/stride(u16) + index-ptr + data-ptr
            // (ARM size 20)
            case O::VertexAttribPointer:
                return 12 + 2 * K;
            // inline 3x3 matrix (36) + location-ptr (ARM size 44)
            case O::UniformMatrix3fvSingle:
                return 40 + K;
            // inline 4x4 matrix (64) + location-ptr (ARM size 72)
            case O::UniformMatrix4fvSingle:
                return 68 + K;
            default: return 0;  // unknown opcode — dispatcher returns 0
        }
    }
};

// ── GL-backend seam ──────────────────────────────────────────────────────
// One virtual method per GL op the dispatcher can issue. Default bodies are
// no-ops so a partial backend never faults on an unimplemented opcode (the
// clean-room DrawCommandSink uses the same convention). A real backend forwards
// to GL; the TraceBackend records the sequence for verification.
class GLBackend {
public:
    virtual ~GLBackend() = default;

    virtual void Enable(uint32_t cap) { (void)cap; }
    virtual void Disable(uint32_t cap) { (void)cap; }
    virtual void EnableVertexAttribArray(uint32_t index) { (void)index; }
    virtual void DisableVertexAttribArray(uint32_t index) { (void)index; }
    virtual void BindTexture(uint32_t target, uint32_t texture) { (void)target; (void)texture; }
    virtual void ActiveTexture(uint32_t unit) { (void)unit; }
    virtual void CullFace(uint32_t mode) { (void)mode; }
    virtual void BlendEquation(uint32_t mode) { (void)mode; }
    virtual void BlendEquationSeparate(uint32_t rgb, uint32_t alpha) { (void)rgb; (void)alpha; }
    virtual void BlendFunc(uint32_t sfactor, uint32_t dfactor) { (void)sfactor; (void)dfactor; }
    virtual void BlendFuncSeparate(uint32_t sr, uint32_t dr, uint32_t sa, uint32_t da) {
        (void)sr; (void)dr; (void)sa; (void)da;
    }
    // SetTest (0x3f) byte-exact GL sequence (ALMaterialImpGLES::SetTest
    // 0x386538): depth/stencil/color-mask state. These four hooks were missing
    // from the backend contract; the advisory-mandated Option A adds them so the
    // byte-exact SetTest sequence can be emitted + recorded.
    virtual void DepthMask(bool flag) { (void)flag; }
    virtual void StencilFunc(uint32_t func, int32_t ref, uint32_t mask) {
        (void)func; (void)ref; (void)mask;
    }
    virtual void StencilOp(uint32_t sfail, uint32_t dpfail, uint32_t pass) {
        (void)sfail; (void)dpfail; (void)pass;
    }
    virtual void ColorMask(bool r, bool g, bool b, bool a) {
        (void)r; (void)g; (void)b; (void)a;
    }
    // n is hardcoded 1 in the original; the operand is a pointer to the single
    // name, dereferenced to pass it by value.
    virtual void DeleteTextures(uint32_t texture) { (void)texture; }
    virtual void GenTextures(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void TexParameteri(uint32_t target, uint32_t pname, int32_t param) {
        (void)target; (void)pname; (void)param;
    }
    virtual void TexParameterf(uint32_t target, uint32_t pname, float param) {
        (void)target; (void)pname; (void)param;
    }
    virtual void TexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                            int32_t w, int32_t h, int32_t border, uint32_t format,
                            uint32_t type, const void* pixels) {
        (void)target; (void)level; (void)internalFormat; (void)w; (void)h;
        (void)border; (void)format; (void)type; (void)pixels;
    }
    virtual void CompressedTexImage2D(uint32_t target, int32_t level,
                                      uint32_t internalFormat, int32_t w, int32_t h,
                                      int32_t border, uint32_t imageSize, const void* data) {
        (void)target; (void)level; (void)internalFormat; (void)w; (void)h;
        (void)border; (void)imageSize; (void)data;
    }
    virtual void TexSubImage2D(uint32_t target, int32_t level, int32_t x, int32_t y,
                               int32_t w, int32_t h, uint32_t format, uint32_t type,
                               const void* pixels) {
        (void)target; (void)level; (void)x; (void)y; (void)w; (void)h;
        (void)format; (void)type; (void)pixels;
    }
    virtual void Uniform1f(int32_t loc, float f) { (void)loc; (void)f; }
    virtual void Uniform1i(int32_t loc, int32_t i) { (void)loc; (void)i; }
    virtual void Uniform2f(int32_t loc, float x, float y) { (void)loc; (void)x; (void)y; }
    virtual void Uniform3f(int32_t loc, float x, float y, float z) {
        (void)loc; (void)x; (void)y; (void)z;
    }
    virtual void Uniform4f(int32_t loc, float r, float g, float b, float a) {
        (void)loc; (void)r; (void)g; (void)b; (void)a;
    }
    virtual void Uniform1iv(int32_t loc, int32_t count, const int* v) {
        (void)loc; (void)count; (void)v;
    }
    virtual void Uniform2fv(int32_t loc, int32_t count, const float* v) {
        (void)loc; (void)count; (void)v;
    }
    virtual void Uniform3fv(int32_t loc, int32_t count, const float* v) {
        (void)loc; (void)count; (void)v;
    }
    virtual void Uniform4fv(int32_t loc, int32_t count, const float* v) {
        (void)loc; (void)count; (void)v;
    }
    virtual void UniformMatrix4fv(int32_t loc, int32_t count, bool transpose, const float* m) {
        (void)loc; (void)count; (void)transpose; (void)m;
    }
    virtual void UniformMatrix3fv(int32_t loc, int32_t count, bool transpose, const float* m) {
        (void)loc; (void)count; (void)transpose; (void)m;
    }
    virtual void UniformMatrix2fv(int32_t loc, int32_t count, bool transpose, const float* m) {
        (void)loc; (void)count; (void)transpose; (void)m;
    }
    virtual void DeleteProgram(uint32_t program) { (void)program; }
    virtual void DeleteShader(uint32_t shader) { (void)shader; }
    virtual void GetIntegerv(uint32_t pname, int32_t* out) { (void)pname; (void)out; }
    virtual void GenFramebuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void BindFramebuffer(uint32_t target, uint32_t fbo) { (void)target; (void)fbo; }
    virtual void FramebufferTexture2D(uint32_t target, uint32_t attachment,
                                      uint32_t textarget, uint32_t texture, int32_t level) {
        (void)target; (void)attachment; (void)textarget; (void)texture; (void)level;
    }
    virtual void GenRenderbuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void BindRenderbuffer(uint32_t target, uint32_t rb) { (void)target; (void)rb; }
    virtual void RenderbufferStorage(uint32_t target, uint32_t internalFormat,
                                     int32_t w, int32_t h) {
        (void)target; (void)internalFormat; (void)w; (void)h;
    }
    virtual void FramebufferRenderbuffer(uint32_t target, uint32_t attachment,
                                         uint32_t rbTarget, uint32_t rb) {
        (void)target; (void)attachment; (void)rbTarget; (void)rb;
    }
    virtual void Viewport(int32_t x, int32_t y, int32_t w, int32_t h) {
        (void)x; (void)y; (void)w; (void)h;
    }
    virtual void ClearColor(float r, float g, float b, float a) {
        (void)r; (void)g; (void)b; (void)a;
    }
    virtual void ClearStencil(int32_t s) { (void)s; }
    virtual void Clear(uint32_t mask) { (void)mask; }
    virtual void Scissor(int32_t x, int32_t y, int32_t w, int32_t h) {
        (void)x; (void)y; (void)w; (void)h;
    }
    virtual void GenBuffers(uint32_t n, uint32_t* out) { (void)n; (void)out; }
    virtual void DeleteBuffers(uint32_t buffer) { (void)buffer; }  // n hardcoded 1
    virtual void BindBuffer(uint32_t target, uint32_t buffer) { (void)target; (void)buffer; }
    virtual void BufferData(uint32_t target, uint32_t size, const void* data, uint32_t usage) {
        (void)target; (void)size; (void)data; (void)usage;
    }
    virtual void VertexAttribPointer(uint32_t index, int32_t size, uint32_t type,
                                     uint32_t normalized, int32_t stride,
                                     const void* pointer) {
        (void)index; (void)size; (void)type; (void)normalized; (void)stride;
        (void)pointer;
    }
    virtual void VertexAttrib4f(int32_t loc, float x, float y, float z, float w) {
        (void)loc; (void)x; (void)y; (void)z; (void)w;
    }
    virtual void VertexAttrib3f(int32_t loc, float x, float y, float z) {
        (void)loc; (void)x; (void)y; (void)z;
    }
    virtual void VertexAttrib2f(int32_t loc, float x, float y) { (void)loc; (void)x; (void)y; }
    virtual void DrawElements(uint32_t mode, uint32_t count, uint32_t type,
                              const void* indices) {
        (void)mode; (void)count; (void)type; (void)indices;
    }
    virtual void DrawArrays(uint32_t mode, int32_t first, uint32_t count) {
        (void)mode; (void)first; (void)count;
    }
    virtual void UseProgram(uint32_t program) { (void)program; }

    // Frame boundary (0x3a): eglSwapBuffers. The executor also resets its three
    // GL-state caches (test/blend/program) to sentinels right after this call.
    virtual void SwapBuffers() {}

    // Cached state barriers. SetTest (0x3f): aux key bits 0..3 =
    // depth_test, depth_write_flag, stencil_equal, color_mask_off (the original
    // calls ALMaterialImpGLES::SetTest with exactly these four booleans).
    // SetBlend (0x40): aux key = blend mode 0..4 (ALMaterialImpGLES::SetBlend).
    // The executor calls these only when the key changes (cached-key check).
    virtual void SetTest(uint32_t key) { (void)key; }
    virtual void SetBlend(uint32_t mode) { (void)mode; }

    // 0x3e: ALShaderImpGLES::SetupShader — shader-variant -> program selection.
    // Not a direct GL call; L2 owns the variant table. The base is a no-op seam;
    // the wired version is dgf::gfx::ShaderProgramBackend (src/graphics/
    // resources.h), which drives the L2 ALShaderProgram (the cached fast path or
    // the MakeShader compile+link GL sequence through the injected DGFShaderGL).
    virtual void SetupShader(uint32_t shaderIndex) { (void)shaderIndex; }

    // 0x41: ALScreenImpGLES::SetDrawBindIndexData(screen, work, srcIndices,
    // elementCount, packedSelector, cursorInout). Appends rebased indices to a
    // draw-bind bank. The backend owns the bank; this seam just forwards it.
    virtual void SetDrawBindIndexData(uint32_t f0, uint32_t f1, uint32_t f2,
                                      uint32_t f3, uint32_t f4, uint32_t f5) {
        (void)f0; (void)f1; (void)f2; (void)f3; (void)f4; (void)f5;
    }
};

// ── Trace backend: records the GL call sequence for byte-exact verification ──
// Each call appends "Name" plus its args (floats rendered as IEEE-754 bits so
// the trace is deterministic and order-sensitive). Data-in-args rule (locked
// plan §1A): every op that dereferences a data pointer records the data
// values themselves (deterministic, never raw addresses), so the golden
// trace diff is byte-exact.
class TraceBackend : public GLBackend {
public:
    struct Call {
        std::string op;
        std::vector<uint64_t> args;  // ints / raw float bits
    };

    std::vector<Call>& calls() { return calls_; }
    const std::vector<Call>& calls() const { return calls_; }
    std::vector<std::string> names() const {
        std::vector<std::string> out; out.reserve(calls_.size());
        for (const Call& c : calls_) out.push_back(c.op);
        return out;
    }
    void clear() { calls_.clear(); }

private:
    static uint64_t fbits(float f) {
        uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u;
    }
    void rec(const char* op) { calls_.push_back(Call{op, {}}); }
    void rec(const char* op, uint64_t a) { calls_.push_back(Call{op, {a}}); }
    void rec(const char* op, uint64_t a, uint64_t b) { calls_.push_back(Call{op, {a, b}}); }
    void rec(const char* op, uint64_t a, uint64_t b, uint64_t c) { calls_.push_back(Call{op, {a, b, c}}); }
    void rec(const char* op, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
        calls_.push_back(Call{op, {a, b, c, d}});
    }
    void rec(const char* op, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
        calls_.push_back(Call{op, {a, b, c, d, e}});
    }

    void Enable(uint32_t cap) override { rec("Enable", cap); }
    void Disable(uint32_t cap) override { rec("Disable", cap); }
    void BindTexture(uint32_t t, uint32_t x) override { rec("BindTexture", t, x); }
    void ActiveTexture(uint32_t u) override { rec("ActiveTexture", u); }
    void CullFace(uint32_t m) override { rec("CullFace", m); }
    void DepthMask(bool flag) override { rec("DepthMask", flag ? 1 : 0); }
    void StencilFunc(uint32_t func, int32_t ref, uint32_t mask) override {
        rec("StencilFunc", func, (uint64_t)ref, mask);
    }
    void StencilOp(uint32_t sfail, uint32_t dpfail, uint32_t pass) override {
        rec("StencilOp", sfail, dpfail, pass);
    }
    void ColorMask(bool r, bool g, bool b, bool a) override {
        rec("ColorMask", r ? 1 : 0, g ? 1 : 0, b ? 1 : 0, a ? 1 : 0);
    }
    void BlendFunc(uint32_t s, uint32_t d) override { rec("BlendFunc", s, d); }
    void UseProgram(uint32_t p) override { rec("UseProgram", p); }
    void Uniform1f(int32_t l, float f) override { rec("Uniform1f", (uint64_t)l, fbits(f)); }
    void Uniform1i(int32_t l, int32_t i) override { rec("Uniform1i", (uint64_t)l, (uint64_t)i); }
    void Viewport(int32_t x, int32_t y, int32_t w, int32_t h) override {
        rec("Viewport", (uint64_t)x, (uint64_t)y, (uint64_t)w, (uint64_t)h);
    }
    void ClearColor(float r, float g, float b, float a) override {
        calls_.push_back(Call{"ClearColor", {fbits(r), fbits(g), fbits(b), fbits(a)}});
    }
    void ClearStencil(int32_t s) override { rec("ClearStencil", (uint64_t)s); }
    void Clear(uint32_t m) override { rec("Clear", m); }
    void DrawArrays(uint32_t m, int32_t f, uint32_t c) override {
        rec("DrawArrays", m, (uint64_t)f, c);
    }
    void DrawElements(uint32_t m, uint32_t c, uint32_t t, const void* idx) override {
        (void)idx;  // data pointer — not recorded (non-deterministic address)
        rec("DrawElements", m, c, (uint64_t)t);
    }
    void SwapBuffers() override { rec("SwapBuffers"); }
    void SetTest(uint32_t k) override { rec("SetTest", k); }
    void SetBlend(uint32_t m) override { rec("SetBlend", m); }
    void SetupShader(uint32_t s) override { rec("SetupShader", s); }
    void DeleteTextures(uint32_t texture) override { rec("DeleteTextures", texture); }
    void TexParameteri(uint32_t target, uint32_t pname, int32_t param) override {
        rec("TexParameteri", target, pname, (uint64_t)param);
    }
    void TexParameterf(uint32_t target, uint32_t pname, float param) override {
        rec("TexParameterf", target, pname, fbits(param));
    }
    // ── array uniforms (0x19-0x1c): (loc, count, data...) ──
    void Uniform1iv(int32_t l, int32_t c, const int* v) override {
        Call call{"Uniform1iv", {(uint64_t)l, (uint64_t)c}};
        for (int i = 0; i < c; ++i) call.args.push_back((uint64_t)(uint32_t)v[i]);
        calls_.push_back(call);
    }
    void Uniform2fv(int32_t l, int32_t c, const float* v) override {
        Call call{"Uniform2fv", {(uint64_t)l, (uint64_t)c}};
        for (int i = 0; i < c * 2; ++i) call.args.push_back(fbits(v[i]));
        calls_.push_back(call);
    }
    void Uniform3fv(int32_t l, int32_t c, const float* v) override {
        Call call{"Uniform3fv", {(uint64_t)l, (uint64_t)c}};
        for (int i = 0; i < c * 3; ++i) call.args.push_back(fbits(v[i]));
        calls_.push_back(call);
    }
    void Uniform4fv(int32_t l, int32_t c, const float* v) override {
        Call call{"Uniform4fv", {(uint64_t)l, (uint64_t)c}};
        for (int i = 0; i < c * 4; ++i) call.args.push_back(fbits(v[i]));
        calls_.push_back(call);
    }
    // ── matrix pointer ops (0x2e-0x30): (loc, count, transpose, samples) ──
    // Locked spec examples: UniformMatrix4fv(15, 1, 0, m4[0], m4[3], m4[12],
    // m4[15]); UniformMatrix3fv(16, 1, 0, m3[0], m3[4], m3[8]);
    // UniformMatrix2fv(17, 1, 0, m2[0], m2[2]).
    void UniformMatrix4fv(int32_t l, int32_t c, bool tr, const float* m) override {
        calls_.push_back(Call{"UniformMatrix4fv", {(uint64_t)l, (uint64_t)c,
                          (uint64_t)(tr ? 1 : 0), fbits(m[0]), fbits(m[3]),
                          fbits(m[12]), fbits(m[15])}});
    }
    void UniformMatrix3fv(int32_t l, int32_t c, bool tr, const float* m) override {
        calls_.push_back(Call{"UniformMatrix3fv", {(uint64_t)l, (uint64_t)c,
                          (uint64_t)(tr ? 1 : 0), fbits(m[0]), fbits(m[4]), fbits(m[8])}});
    }
    void UniformMatrix2fv(int32_t l, int32_t c, bool tr, const float* m) override {
        calls_.push_back(Call{"UniformMatrix2fv", {(uint64_t)l, (uint64_t)c,
                          (uint64_t)(tr ? 1 : 0), fbits(m[0]), fbits(m[2])}});
    }
    // ── VertexAttribPointer (0x31): (index, size, type, normalized, stride,
    // first-element data) — spec: VertexAttribPointer(3, 3, 0x001a, 0, 12,
    // v0, v1, v2).
    void VertexAttribPointer(uint32_t i, int32_t s, uint32_t t, uint32_t n, int32_t st,
                             const void* p) override {
        Call call{"VertexAttribPointer", {i, (uint64_t)s, t, n, (uint64_t)st}};
        const float* f = (const float*)p;
        for (int j = 0; p && j < s; ++j) call.args.push_back(fbits(f[j]));
        calls_.push_back(call);
    }
    // ── texture image ops: pixel bytes appended (deterministic data) ──
    static size_t texDataBytes(int32_t w, int32_t h, uint32_t format, uint32_t type) {
        size_t ch = 1;  // GL_LUMINANCE
        switch (format) {
            case 0x001cu: ch = 3; break;  // GL_RGB
            case 0x1908u: ch = 4; break;  // GL_RGBA
            case 0x190au: ch = 2; break;  // GL_LUMINANCE_ALPHA
            default: break;
        }
        size_t bpp = 1;  // GL_UNSIGNED_BYTE
        switch (type) {
            case 0x1403u: bpp = 2; break;  // GL_UNSIGNED_SHORT
            case 0x1406u: bpp = 4; break;  // GL_FLOAT
            default: break;
        }
        return (size_t)w * (size_t)h * ch * bpp;
    }
    static void appendBytes(Call& call, const void* p, size_t n) {
        const uint8_t* b = (const uint8_t*)p;
        for (size_t i = 0; i < n; ++i) call.args.push_back(b[i]);
    }
    void TexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                    int32_t w, int32_t h, int32_t border, uint32_t format,
                    uint32_t type, const void* pixels) override {
        Call call{"TexImage2D", {target, (uint64_t)level, internalFormat,
                                 (uint64_t)w, (uint64_t)h, (uint64_t)border, format, type}};
        if (pixels) appendBytes(call, pixels, texDataBytes(w, h, format, type));
        calls_.push_back(call);
    }
    void CompressedTexImage2D(uint32_t target, int32_t level,
                              uint32_t internalFormat, int32_t w, int32_t h,
                              int32_t border, uint32_t imageSize, const void* data) override {
        Call call{"CompressedTexImage2D", {target, (uint64_t)level, internalFormat,
                                            (uint64_t)w, (uint64_t)h, (uint64_t)border, imageSize}};
        if (data) appendBytes(call, data, imageSize);
        calls_.push_back(call);
    }
    void TexSubImage2D(uint32_t target, int32_t level, int32_t x, int32_t y,
                       int32_t w, int32_t h, uint32_t format, uint32_t type,
                       const void* pixels) override {
        Call call{"TexSubImage2D", {target, (uint64_t)level, (uint64_t)x, (uint64_t)y,
                                     (uint64_t)w, (uint64_t)h, format, type}};
        if (pixels) appendBytes(call, pixels, texDataBytes(w, h, format, type));
        calls_.push_back(call);
    }
    std::vector<Call> calls_;
};

// ── Retained-mode recorder (packet producer queue) ───────────────────────
// Mirrors the original packet buffer the producer appends to (the clean-room
// DrawPacketWriter). Records are appended in submission order, so the retained
// queue order IS the execution order the render thread replays: command order
// == execution order.
class Recorder {
public:
    void clear() { buf_.clear(); }
    const std::vector<uint8_t>& data() const { return buf_; }
    size_t size() const { return buf_.size(); }
    bool empty() const { return buf_.empty(); }

    // Append a raw record: [u16 opcode][u16 aux][payload]. Returns pointer to
    // the payload area (payloadSize bytes). The caller fills the payload.
    uint8_t* begin(DrawPacketOpcode op, uint16_t aux, uint16_t payloadSize) {
        const size_t at = buf_.size();
        buf_.resize(at + 4 + payloadSize);
        const uint16_t ov = static_cast<uint16_t>(op);
        buf_[at] = static_cast<uint8_t>(ov & 0xFF);
        buf_[at + 1] = static_cast<uint8_t>((ov >> 8) & 0xFF);
        buf_[at + 2] = static_cast<uint8_t>(aux & 0xFF);
        buf_[at + 3] = static_cast<uint8_t>((aux >> 8) & 0xFF);
        return buf_.data() + at + 4;
    }

    // Reserve a record of the canonical size for op; return its payload area.
    uint8_t* reserve(DrawPacketOpcode op, uint16_t aux = 0) {
        return begin(op, aux, static_cast<uint16_t>(PacketSize::record(op) - 4));
    }

    // ── typed enqueue helpers (scene passes call these, in order) ──
    void addEnable(uint32_t cap) { putU32(reserve(DrawPacketOpcode::Enable), cap); }
    void addDisable(uint32_t cap) { putU32(reserve(DrawPacketOpcode::Disable), cap); }
    void addBindTexture(uint32_t target, uint32_t texture) {
        uint8_t* p = reserve(DrawPacketOpcode::BindTexture);
        putU32(p, target);              // target by value @0
        putPtr(p + 4, pinData(&texture, 4));  // texture name P2V @4
    }
    void addActiveTexture(uint32_t unit) { putU32(reserve(DrawPacketOpcode::ActiveTexture), unit); }
    void addCullFace(uint32_t mode) { putU32(reserve(DrawPacketOpcode::CullFace), mode); }
    void addBlendFunc(uint32_t s, uint32_t d) {
        uint8_t* p = reserve(DrawPacketOpcode::BlendFunc);
        putU32(p, s); putU32(p + 4, d);
    }
    void addUseProgram(uint32_t program) { putPtr(reserve(DrawPacketOpcode::UseProgram), pinData(&program, 4)); }
    // Op 0x0f (spec draw_packet_opcodes.md): loc@+0x04 by value, value@+0x08
    // as a P2V pointer. The trailing component is the P2V operand.
    void addUniform1f(int32_t loc, float f) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform1f);
        putI32(p, loc);
        putPtr(p + 4, pinData(&f, 4));
    }
    // Op 0x10: the integer value@+0x04 precedes the location P2V pointer
    // @+0x08 (spec draw_packet_opcodes.md).
    void addUniform1i(int32_t loc, int32_t i) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform1i);
        putI32(p, i);
        putPtr(p + 4, pinData(&loc, 4));
    }
    void addViewport(int32_t x, int32_t y, int32_t w, int32_t h) {
        uint8_t* p = reserve(DrawPacketOpcode::Viewport);
        putI32(p, x); putI32(p + 4, y); putI32(p + 8, w); putI32(p + 12, h);
    }
    void addClearColor(float r, float g, float b, float a) {
        uint8_t* p = reserve(DrawPacketOpcode::ClearColor);
        putF32(p, r); putF32(p + 4, g); putF32(p + 8, b); putF32(p + 12, a);
    }
    void addClearStencil(int32_t s) { putI32(reserve(DrawPacketOpcode::ClearStencil), s); }
    void addClear(uint32_t mask) { putU32(reserve(DrawPacketOpcode::Clear), mask); }
    void addDrawArrays(uint32_t mode, int32_t first, uint32_t count) {
        uint8_t* p = reserve(DrawPacketOpcode::DrawArrays);
        putU32(p, mode); putI32(p + 4, first); putU32(p + 8, count);
    }
    void addDrawElements(uint32_t mode, uint32_t count, uint32_t type, int32_t offsetBytes) {
        uint8_t* p = reserve(DrawPacketOpcode::DrawElements);
        putU32(p, mode); putU32(p + 4, count); putU32(p + 8, type); putI32(p + 12, offsetBytes);
    }
    void addUniformMatrix4fv(int32_t loc, const float m[16]) {
        uint8_t* p = reserve(DrawPacketOpcode::UniformMatrix4fvSingle);
        std::memcpy(p, m, 16 * sizeof(float));  // matrix by value @0
        putPtr(p + 64, pinData(&loc, 4));       // location P2V @64
    }

    // ── array uniforms (ops 0x19-0x1c) ──
    // location P2V@0, array pointer @K (pinned copy), count = aux (header +2).
    void addUniform1iv(int32_t loc, const int32_t* v, uint32_t count) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform1iv, (uint16_t)count);
        putPtr(p, pinData(&loc, 4));
        putPtr(p + kPacketPtrSize, pinData(v, (size_t)count * 4));
    }
    void addUniform2fv(int32_t loc, const float* v, uint32_t count) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform2fv, (uint16_t)count);
        putPtr(p, pinData(&loc, 4));
        putPtr(p + kPacketPtrSize, pinData(v, (size_t)count * 2 * 4));
    }
    void addUniform3fv(int32_t loc, const float* v, uint32_t count) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform3fv, (uint16_t)count);
        putPtr(p, pinData(&loc, 4));
        putPtr(p + kPacketPtrSize, pinData(v, (size_t)count * 3 * 4));
    }
    void addUniform4fv(int32_t loc, const float* v, uint32_t count) {
        uint8_t* p = reserve(DrawPacketOpcode::Uniform4fv, (uint16_t)count);
        putPtr(p, pinData(&loc, 4));
        putPtr(p + kPacketPtrSize, pinData(v, (size_t)count * 4 * 4));
    }

    // ── matrix uniforms, pointer form (ops 0x2e/0x2f/0x30) ──
    // transpose u32@0, location P2V@4, matrix pointer @4+K (pinned copy),
    // count = aux (header +2). Overloaded with the 0x37 single form above.
    void addUniformMatrix4fv(int32_t loc, const float* m, uint32_t count, bool transpose) {
        uint8_t* p = reserve(DrawPacketOpcode::UniformMatrix4fv, (uint16_t)count);
        putU32(p, transpose ? 1u : 0u);
        putPtr(p + 4, pinData(&loc, 4));
        putPtr(p + 4 + kPacketPtrSize, pinData(m, (size_t)count * 16 * 4));
    }
    void addUniformMatrix3fv(int32_t loc, const float* m, uint32_t count, bool transpose) {
        uint8_t* p = reserve(DrawPacketOpcode::UniformMatrix3fv, (uint16_t)count);
        putU32(p, transpose ? 1u : 0u);
        putPtr(p + 4, pinData(&loc, 4));
        putPtr(p + 4 + kPacketPtrSize, pinData(m, (size_t)count * 9 * 4));
    }
    void addUniformMatrix2fv(int32_t loc, const float* m, uint32_t count, bool transpose) {
        uint8_t* p = reserve(DrawPacketOpcode::UniformMatrix2fv, (uint16_t)count);
        putU32(p, transpose ? 1u : 0u);
        putPtr(p + 4, pinData(&loc, 4));
        putPtr(p + 4 + kPacketPtrSize, pinData(m, (size_t)count * 4 * 4));
    }

    // ── vertex attribute pointer (op 0x31) ──
    // type u16@0, normalized u8@2, stride u16@4, index P2V@8, data pointer
    // @8+K (pinned copy of byteSize bytes); component size = aux (header +2).
    void addVertexAttribPointer(uint32_t index, uint32_t size, uint32_t type,
                                bool normalized, uint32_t stride,
                                const void* ptr, size_t byteSize) {
        uint8_t* p = reserve(DrawPacketOpcode::VertexAttribPointer, (uint16_t)size);
        putU16(p, (uint16_t)type);
        p[2] = normalized ? 1 : 0;
        putU16(p + 4, (uint16_t)stride);
        putPtr(p + 8, pinData(&index, 4));
        putPtr(p + 8 + kPacketPtrSize, pinData(ptr, byteSize));
    }
    void addDeleteTextures(uint32_t name) {
        putU32(reserve(DrawPacketOpcode::DeleteTextures), name);  // name by value @0
    }
    void addTexParameteri(uint32_t target, uint32_t pname, int32_t param) {
        uint8_t* p = reserve(DrawPacketOpcode::TexParameteri);
        putU32(p, target); putU32(p + 4, pname); putI32(p + 8, param);
    }
    void addTexImage2D(uint32_t target, int32_t level, uint32_t internalFormat,
                       int32_t w, int32_t h, int32_t border, uint32_t format,
                       uint32_t type, const void* pixels) {
        uint8_t* p = reserve(DrawPacketOpcode::TexImage2D);
        putU32(p, target); putI32(p + 4, level); putU32(p + 8, internalFormat);
        putI32(p + 12, w); putI32(p + 16, h); putI32(p + 20, border);
        putU32(p + 24, format); putU32(p + 28, type);
        if (pixels && w > 0 && h > 0) {
            const size_t bpp = (format == GL_RGB) ? 3 : 4;
            putPtr(p + 32, pinData(pixels, static_cast<size_t>(w) * h * bpp));
        } else {
            putPtr(p + 32, pixels);
        }
    }
    void addSwapBuffers() { reserve(DrawPacketOpcode::SwapBuffers); }
    void addEndOfFrame() { reserve(DrawPacketOpcode::EndOfFrame); }
    void addSetTest(uint16_t key) { reserve(DrawPacketOpcode::SetTest, key); }
    void addSetBlend(uint16_t mode) { reserve(DrawPacketOpcode::SetBlend, mode); }

    static void putU32(uint8_t* p, uint32_t v) {
        p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
        p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
    }
    static void putI32(uint8_t* p, int32_t v) { putU32(p, (uint32_t)v); }
    static void putU16(uint8_t* p, uint16_t v) {
        p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    }
    static void putF32(uint8_t* p, float f) {
        uint32_t u; std::memcpy(&u, &f, sizeof(u)); putU32(p, u);
    }
    static void putPtr(uint8_t* p, const void* ptr) {
        uintptr_t v = reinterpret_cast<uintptr_t>(ptr);
        for (size_t i = 0; i < kPacketPtrSize; ++i)
            p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
    }
    // Pinned P2V values (public: the L2 resource producer pins values via
    // this when emitting records).
    const void* pinData(const void* data, size_t size) {
        std::vector<uint8_t> copy(static_cast<const uint8_t*>(data),
                                  static_cast<const uint8_t*>(data) + size);
        const void* stable = copy.data();
        dataArena_.push_back(std::move(copy));
        return stable;
    }

private:
    std::vector<uint8_t> buf_;
    // Pinned P2V values: the ARM-exact layout stores a POINTER to the value
    // (K bytes on the host) for some fields (texture name, program, uniform
    // location). Pin each value in a stable arena chunk so the stored pointer
    // stays valid while the record buffer grows.
    std::vector<std::vector<uint8_t>> dataArena_;
};

// ── Executor (ALDrawPacketGLES::ExecPacketMain 0x393c74, faithful port) ──
// Dispatches one packet to the GLBackend with the exact GL call + argument
// order from the decompile, maintains the three cached GL-state keys, resets
// them at the frame boundary (0x3a), and returns the packet size in bytes (0
// for an unknown opcode). `run` walks a whole Recorder buffer in order.
class Executor {
public:
    static constexpr uint32_t kSentinel = 0xFFFFFFFFu;  // CurrentTest/CurrentBlend init
    static constexpr int32_t kNoProgram = -1;           // CurrentProgram init

    explicit Executor(GLBackend& backend) : backend_(backend) {}

    // Dispatch a single packet (points at its [u16 opcode][u16 aux] header).
    // Returns the packet size in bytes, or 0 for an unknown opcode.
    size_t Dispatch(const uint8_t* p) {
        const uint16_t opcode = static_cast<uint16_t>(p[0] | (p[1] << 8));
        const uint16_t aux = static_cast<uint16_t>(p[2] | (p[3] << 8));
        const size_t size = PacketSize::record(static_cast<DrawPacketOpcode>(opcode));
        if (size == 0) return 0;  // unknown opcode (decompile default: return 0)
        dispatch(static_cast<DrawPacketOpcode>(opcode), aux, p + 4);
        return size;
    }

    // Walk a Recorder buffer in order, dispatching until EndOfFrame or the end.
    // Returns the number of packets executed. Mirrors ExecPacket (0x3935bc)
    // advancing its cursor by the size Dispatch returns.
    size_t run(const Recorder& rec) {
        const std::vector<uint8_t>& d = rec.data();
        size_t off = 0, count = 0;
        while (off + 4 <= d.size()) {
            const size_t adv = Dispatch(d.data() + off);
            if (adv == 0) break;  // unknown opcode — stop (defensive)
            const uint16_t op = static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
            ++count;
            off += adv;
            if (op == static_cast<uint16_t>(DrawPacketOpcode::EndOfFrame)) break;
        }
        return count;
    }

    // Cached GL-state keys (module state in the original .cpp; per-executor
    // here). Reset at SwapBuffers (0x3a) to the sentinels.
    uint32_t currentTest_ = kSentinel;
    uint32_t currentBlend_ = kSentinel;
    int32_t currentProgram_ = kNoProgram;

private:
    // Little-endian readers over the operand area (p = packet + 4).
    static uint32_t u32(const uint8_t* p, size_t i) {
        return (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8) |
               ((uint32_t)p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
    }
    static int32_t i32(const uint8_t* p, size_t i) { return (int32_t)u32(p, i); }
    static uint16_t u16(const uint8_t* p, size_t i) {
        return (uint16_t)(p[i] | (p[i + 1] << 8));
    }
    static float f32(const uint8_t* p, size_t i) {
        const uint32_t u = u32(p, i); float f; std::memcpy(&f, &u, sizeof(f)); return f;
    }
    static const void* ptr(const uint8_t* p, size_t i) {
        uintptr_t v = 0;
        for (size_t b = 0; b < kPacketPtrSize; ++b)
            v |= (uintptr_t)p[i + b] << (8 * b);
        return reinterpret_cast<const void*>(v);
    }
    static void* mutPtr(const uint8_t* p, size_t i) { return const_cast<void*>(ptr(p, i)); }

    void dispatch(DrawPacketOpcode op, uint16_t aux, const uint8_t* p) {
        using O = DrawPacketOpcode;
        // ARM-exact operand reading, straight from the ExecPacketMain (0x393c74)
        // decompile. The original stores some fields by value (V), some as a
        // pointer-to-value (P2V, dereferenced to the scalar), and some as data
        // pointers (passed to GL). Matrix / UniformNv counts come from the
        // header aux. Pointer fields are kPacketPtrSize wide on the host.
        switch (op) {
            // ── caps / texture units / blend ──
            case O::Enable:  backend_.Enable(u32(p, 0)); break;
            case O::Disable: backend_.Disable(u32(p, 0)); break;
            case O::EnableVertexAttribArray: {
                const int32_t idx = *(const int32_t*)ptr(p, 0);  // P2V
                if (idx != -1) backend_.EnableVertexAttribArray((uint32_t)idx);
                break;
            }
            case O::DisableVertexAttribArray: {
                const int32_t idx = *(const int32_t*)ptr(p, 0);  // P2V
                if (idx != -1) backend_.DisableVertexAttribArray((uint32_t)idx);
                break;
            }
            // target@0 (V), texture@4 (P2V)
            case O::BindTexture:
                backend_.BindTexture(u32(p, 0), *(const uint32_t*)ptr(p, 4)); break;
            case O::ActiveTexture: backend_.ActiveTexture(u32(p, 0)); break;
            case O::CullFace:     backend_.CullFace(u32(p, 0)); break;
            case O::BlendEquation: backend_.BlendEquation(u32(p, 0)); break;
            case O::BlendEquationSeparate: backend_.BlendEquationSeparate(u32(p, 0), u32(p, 4)); break;
            case O::BlendFunc: backend_.BlendFunc(u32(p, 0), u32(p, 4)); break;
            case O::BlendFuncSeparate:
                backend_.BlendFuncSeparate(u32(p, 0), u32(p, 4), u32(p, 8), u32(p, 12)); break;
            // ── texture objects ──
            // glDeleteTextures(1, +0x4): n hardcoded 1, name stored by value @0.
            case O::DeleteTextures: backend_.DeleteTextures(u32(p, 0)); break;
            case O::GenTextures: backend_.GenTextures(u32(p, 0), (uint32_t*)mutPtr(p, 4)); break;
            case O::TexParameteri: backend_.TexParameteri(u32(p, 0), u32(p, 4), i32(p, 8)); break;
            case O::TexParameterf: backend_.TexParameterf(u32(p, 0), u32(p, 4), f32(p, 8)); break;
            case O::TexImage2D:
                backend_.TexImage2D(u32(p, 0), i32(p, 4), u32(p, 8), i32(p, 12), i32(p, 16),
                                    i32(p, 20), u32(p, 24), u32(p, 28), ptr(p, 32)); break;
            case O::CompressedTexImage2D:
                backend_.CompressedTexImage2D(u32(p, 0), i32(p, 4), u32(p, 8), i32(p, 12),
                                              i32(p, 16), i32(p, 20), u32(p, 24), ptr(p, 28)); break;
            case O::TexSubImage2D:
                backend_.TexSubImage2D(u32(p, 0), i32(p, 4), i32(p, 8), i32(p, 12), i32(p, 16),
                                       i32(p, 20), u32(p, 24), u32(p, 28), ptr(p, 32)); break;
            // ── uniforms (scalars): the trailing component is P2V ──
            // loc@0 (V), value@4 (P2V)
            case O::Uniform1f: backend_.Uniform1f(i32(p, 0), *(const float*)ptr(p, 4)); break;
            // value@0 (V), loc@4 (P2V)
            case O::Uniform1i: backend_.Uniform1i(*(const int32_t*)ptr(p, 4), i32(p, 0)); break;
            // loc@0, x@4 (V), y@8 (P2V)
            case O::Uniform2f: backend_.Uniform2f(i32(p, 0), f32(p, 4), *(const float*)ptr(p, 8)); break;
            // loc@0, x@4, y@8 (V), z@12 (P2V)
            case O::Uniform3f:
                backend_.Uniform3f(i32(p, 0), f32(p, 4), f32(p, 8), *(const float*)ptr(p, 12)); break;
            // loc@0, x@4, y@8, z@12 (V), w@16 (P2V)
            case O::Uniform4f:
                backend_.Uniform4f(i32(p, 0), f32(p, 4), f32(p, 8), f32(p, 12), *(const float*)ptr(p, 16)); break;
            // loc@0 (P2V), count = aux, data-ptr @ K
            case O::Uniform1iv:
                backend_.Uniform1iv(*(const int32_t*)ptr(p, 0), aux, (const int*)ptr(p, kPacketPtrSize)); break;
            case O::Uniform2fv:
                backend_.Uniform2fv(*(const int32_t*)ptr(p, 0), aux, (const float*)ptr(p, kPacketPtrSize)); break;
            case O::Uniform3fv:
                backend_.Uniform3fv(*(const int32_t*)ptr(p, 0), aux, (const float*)ptr(p, kPacketPtrSize)); break;
            case O::Uniform4fv:
                backend_.Uniform4fv(*(const int32_t*)ptr(p, 0), aux, (const float*)ptr(p, kPacketPtrSize)); break;
            // transpose@0 (V), loc@4 (P2V), count = aux, data-ptr @ 4+K
            case O::UniformMatrix4fv:
                backend_.UniformMatrix4fv(*(const int32_t*)ptr(p, 4), aux, i32(p, 0) != 0,
                                          (const float*)ptr(p, 4 + kPacketPtrSize)); break;
            case O::UniformMatrix3fv:
                backend_.UniformMatrix3fv(*(const int32_t*)ptr(p, 4), aux, i32(p, 0) != 0,
                                          (const float*)ptr(p, 4 + kPacketPtrSize)); break;
            case O::UniformMatrix2fv:
                backend_.UniformMatrix2fv(*(const int32_t*)ptr(p, 4), aux, i32(p, 0) != 0,
                                          (const float*)ptr(p, 4 + kPacketPtrSize)); break;
            case O::DeleteProgram: backend_.DeleteProgram(u32(p, 0)); break;
            case O::DeleteShader: backend_.DeleteShader(u32(p, 0)); break;
            case O::GetIntegerv: backend_.GetIntegerv(u32(p, 0), (int32_t*)mutPtr(p, 4)); break;
            // ── framebuffers / renderbuffers ──
            case O::GenFramebuffers: backend_.GenFramebuffers(u32(p, 0), (uint32_t*)mutPtr(p, 4)); break;
            // target@0 (V), fbo@4 (P2V)
            case O::BindFramebuffer: backend_.BindFramebuffer(u32(p, 0), *(const uint32_t*)ptr(p, 4)); break;
            // target@0, attach@4, textarget@8, level@12 (V), texture@16 (P2V)
            case O::FramebufferTexture2D:
                backend_.FramebufferTexture2D(u32(p, 0), u32(p, 4), u32(p, 8),
                                              *(const uint32_t*)ptr(p, 16), i32(p, 12)); break;
            case O::GenRenderbuffers: backend_.GenRenderbuffers(u32(p, 0), (uint32_t*)mutPtr(p, 4)); break;
            case O::BindRenderbuffer: backend_.BindRenderbuffer(u32(p, 0), *(const uint32_t*)ptr(p, 4)); break;
            case O::RenderbufferStorage:
                backend_.RenderbufferStorage(u32(p, 0), u32(p, 4), i32(p, 8), i32(p, 12)); break;
            // target@0, attach@4, rbtarget@8 (V), renderbuffer@12 (P2V)
            case O::FramebufferRenderbuffer:
                backend_.FramebufferRenderbuffer(u32(p, 0), u32(p, 4), u32(p, 8),
                                                 *(const uint32_t*)ptr(p, 12)); break;
            // ── viewport / clear / scissor ──
            case O::Viewport: backend_.Viewport(i32(p, 0), i32(p, 4), i32(p, 8), i32(p, 12)); break;
            case O::ClearColor: backend_.ClearColor(f32(p, 0), f32(p, 4), f32(p, 8), f32(p, 12)); break;
            case O::ClearStencil: backend_.ClearStencil(i32(p, 0)); break;
            case O::Clear: backend_.Clear(u32(p, 0)); break;
            case O::Scissor: backend_.Scissor(i32(p, 0), i32(p, 4), i32(p, 8), i32(p, 12)); break;
            // ── buffers ──
            case O::GenBuffers: backend_.GenBuffers(u32(p, 0), (uint32_t*)mutPtr(p, 4)); break;
            // glDeleteBuffers(1, +0x4): n hardcoded 1, name stored by value @0.
            case O::DeleteBuffers: backend_.DeleteBuffers(u32(p, 0)); break;
            // target@0 (V), buffer@4 (P2V)
            case O::BindBuffer: backend_.BindBuffer(u32(p, 0), *(const uint32_t*)ptr(p, 4)); break;
            // target@0, size@4, usage@8 (V), data-ptr@12
            case O::BufferData:
                backend_.BufferData(u32(p, 0), u32(p, 4), ptr(p, 12), u32(p, 8)); break;
            // ── vertex attribs ──
            // type@0 (u16), normalized@2 (u8), stride@4 (u16), size = aux,
            // index@8 (P2V), data-ptr @ 8+K
            case O::VertexAttribPointer: {
                const int32_t idx = *(const int32_t*)ptr(p, 8);  // P2V
                if (idx != -1)
                    backend_.VertexAttribPointer((uint32_t)idx, aux, u16(p, 0),
                                                 (uint32_t)p[2], (int32_t)u16(p, 4),
                                                 ptr(p, 8 + kPacketPtrSize));
                break;
            }
            // constant attribs: components by value first, then location (P2V,
            // checked for -1) at the end of the record.
            case O::VertexAttrib4f: {
                const int32_t loc = *(const int32_t*)ptr(p, 16);  // P2V
                if (loc != -1)
                    backend_.VertexAttrib4f(loc, f32(p, 0), f32(p, 4), f32(p, 8), f32(p, 12));
                break;
            }
            case O::VertexAttrib3f: {
                const int32_t loc = *(const int32_t*)ptr(p, 12);  // P2V
                if (loc != -1)
                    backend_.VertexAttrib3f(loc, f32(p, 0), f32(p, 4), f32(p, 8));
                break;
            }
            case O::VertexAttrib2f: {
                const int32_t loc = *(const int32_t*)ptr(p, 8);  // P2V
                if (loc != -1)
                    backend_.VertexAttrib2f(loc, f32(p, 0), f32(p, 4));
                break;
            }
            // ── draws ──
            // mode@0, count@4, type@8 (V), index data-ptr@12
            case O::DrawElements:
                backend_.DrawElements(u32(p, 0), u32(p, 4), u32(p, 8), ptr(p, 12)); break;
            case O::DrawArrays: backend_.DrawArrays(u32(p, 0), i32(p, 4), u32(p, 8)); break;
            // single inline matrices: m[...] by value @0 first, then location
            // (P2V) after the matrix (64 / 36 / 16 bytes for 4x4 / 3x3 / 2x2).
            case O::UniformMatrix4fvSingle:
                backend_.UniformMatrix4fv(*(const int32_t*)ptr(p, 64), 1, false, (const float*)(p + 0)); break;
            case O::UniformMatrix3fvSingle:
                backend_.UniformMatrix3fv(*(const int32_t*)ptr(p, 36), 1, false, (const float*)(p + 0)); break;
            case O::UniformMatrix2fvSingle:
                backend_.UniformMatrix2fv(*(const int32_t*)ptr(p, 16), 1, false, (const float*)(p + 0)); break;
            // ── cached state barriers ──
            // program@0 (P2V); skip the GL call when unchanged (cached).
            case O::UseProgram: {
                const int32_t prog = *(const int32_t*)ptr(p, 0);  // P2V
                if (prog == currentProgram_) break;
                currentProgram_ = prog;
                backend_.UseProgram((uint32_t)prog);
                break;
            }
            case O::SwapBuffers:
                backend_.SwapBuffers();
                currentTest_ = kSentinel;
                currentBlend_ = kSentinel;
                currentProgram_ = kNoProgram;  // frame-boundary cache reset
                break;
            case O::EndOfFrame: break;          // end-of-frame marker, no GL call
            case O::CurrentOrder: break;        // queue advance (walker handles)
            case O::LastPacketOrder: break;     // job order tag (producer side)
            // 0x3e: ALShaderImpGLES::SetupShader — single arg, shader index @4.
            case O::SetupShader:
                backend_.SetupShader(u32(p, 4)); break;
            case O::SetTest: {
                const uint32_t key = aux;
                if (key == currentTest_) break;  // cached — no call
                currentTest_ = key;
                backend_.SetTest(key);  // bits 0..3 = depth,depthwrite,stencil,colormask
                break;
            }
            case O::SetBlend: {
                const uint32_t key = aux;
                if (key == currentBlend_) break;  // cached — no call
                currentBlend_ = key;
                backend_.SetBlend(key);  // mode 0..4
                break;
            }
            // 0x41: six u32 fields, read in the original's call-argument order
            // (op-12, op-8, op-16, op-0, op-4, op-20).
            case O::SetDrawBindIndexData:
                backend_.SetDrawBindIndexData(u32(p, 12), u32(p, 8), u32(p, 16),
                                              u32(p, 0), u32(p, 4), u32(p, 20)); break;
            default: break;  // unknown opcode (Dispatch already returned 0)
        }
    }

    GLBackend& backend_;
};

// ── DrawMain (ALScreenImp::DrawMain 0x26c564, structural port) ───────────
// Confirmed per-frame pass order from the decompile (2026-08-18):
//   1. Save CurrentDrawScreen, set it to `this`; call the pre-draw vtable hook
//      (this+0x78).
//   2. Sort pass A (z-range [this+0x74-0x78, this+0x74>>12]): recompute each
//      object's draw-sort position (+0x20) via CalcDrawSortPos/vtable+0x34,
//      then DrawSort over the range.
//   3. Sort pass B (z-range [this+0x74-0x1000, (this+0x74+this+0x78)>>12]):
//      recompute sort positions, then DrawSort.
//   4. Sort pass C (z-bucket range [this+0x7c, this+0x80]): walk the bucket
//      list, recompute sort positions for objects in range, then DrawSort.
//   5. ALMaterialImp::PrepareDraw() — flush material state to the queue.
//   6. Dispatch loop: walk the priority list (this+0xd8). For each draw object
//      that is VISIBLE — condition (sub==0) || ((sub->+0x40) & screenMask) != 0
//      — issue DataMemoryBarrier, take exclusive access (0x7311bc) and
//      increment CurrentDrawOrder, release, DataMemoryBarrier, then call the
//      object's Draw (vtable+0x70) which EMITS its packets into the queue;
//      defer via the job pool or run inline.
//   7. Post-draw vtable hooks (this+0x74, this+0x78); restore CurrentDrawScreen.
// The actual GL execution (clear / 3D / sprites / HUD) happens on the render
// thread (DrawThreadFunc 0x3942f0) replaying the queue — NOT in DrawMain.
// DrawMain is the producer: its dispatch order IS the packet order in the queue.

class DrawObject {
public:
    virtual ~DrawObject() = default;
    // The original's vtable+0x70 Draw: emits this object's packets into the
    // recorder in submission order.
    virtual void Draw(Recorder&) const = 0;
    // Recompute the draw-sort position (original vtable+0x34 / +0x20 field).
    virtual float CalcSortPos() const = 0;
    float sortPos = 0.0f;    // +0x20 draw-sort position
    uint32_t flags = 0;      // the +0x40 visibility/priority field
};

class ScreenImp {
public:
    void addDraw(DrawObject* o) { draws_.push_back(o); }
    void setVisMask(uint32_t m) { visMask_ = m; }

    // Step 5 — ALMaterialImp::PrepareDraw. Modelled as a no-op seam; L2 owns the
    // material -> packet emission. CONFIRM-PENDING for exact packet content.
    void prepareDraw() {}
    // Step 7 — post-draw vtable hooks. no-op seam (end-of-frame / swap are
    // emitted as 0x3a/0x3b packets by the render-thread path, not DrawMain).
    void postDraw() {}

    // The confirmed DrawMain pass order. Recomputes each object's sort position
    // (steps 2-4 reduce to ordering by the recomputed sort key — the original's
    // three z-bucketed DrawSort passes establish the same final order), prepares
    // (step 5), then dispatches each VISIBLE object's Draw() in ascending sort
    // order so the recorder accumulates packets in exact execution order.
    void DrawMain(Recorder& rec) {
        for (DrawObject* o : draws_) o->sortPos = o->CalcSortPos();  // steps 2-4
        stableSortBySortPos();
        prepareDraw();                                              // step 5
        for (DrawObject* o : draws_) {                              // step 6
            // Original visibility: (sub==0) || ((sub->+0x40) & mask) != 0.
            const bool visible = (o->flags == 0) || ((o->flags & visMask_) != 0);
            if (!visible) continue;
            ++drawOrder_;  // the exclusive-access-incremented CurrentDrawOrder
            o->Draw(rec);
        }
        postDraw();                                                 // step 7
    }

    int32_t drawOrder_ = 0;

private:
    void stableSortBySortPos() {
        // Insertion sort: stable, preserves submission order for equal keys
        // (matches the original's stable z-bucket insertion).
        for (size_t i = 1; i < draws_.size(); ++i) {
            DrawObject* key = draws_[i];
            size_t j = i;
            while (j > 0 && draws_[j - 1]->sortPos > key->sortPos) {
                draws_[j] = draws_[j - 1]; --j;
            }
            draws_[j] = key;
        }
    }
    std::vector<DrawObject*> draws_;
    uint32_t visMask_ = 0xFFFFFFFFu;
};

}  // namespace gfx
}  // namespace dgf
