// trace_format.h — the verification-harness capture backend for the ported
// graphics pipeline (docs/GFX_EXECUTION_PLAN.md §1A, "GL call-trace equality").
//
// GLTraceFormat is a GLBackend (src/graphics/drawlist.h) that records every op
// the ported executor drives and serializes it to the CANONICAL dgf-gltrace v1
// format — the exact line format tools/glxtrace.c emits — so a headless
// ported-pipeline run (no GL context) produces a deterministic, diffable trace:
//
//   # dgf-gltrace v1
//   1 glViewport 0x00000000 0x00000000 0x00000258 0x000001e0
//   2 glClear 0x4000
//   3 glUseProgram 0x00000001
//   4 glBufferData 0x8892 0x10@<sha256> 0x88e0
//   5 glDrawArrays 0x0004 0x0000000a 0x00000011
//
// GL calls use the "gl" prefix and the shim's exact arg encoding (ints 0x%08x,
// floats as IEEE-754 bits 0x%08x, data payloads 0x<size>@<sha256>). The
// engine-level state ops the executor also issues (SetTest/SetBlend/SetupShader/
// SetDrawBindIndexData) and the frame boundary (SwapBuffers -> eglSwapBuffers)
// are recorded as their own lines — the headless trace is the ENGINE command
// stream (GL calls + engine ops); the LD_PRELOAD shim on the render target is
// the final GL command stream (the byte-exactness source of truth). Both share
// the canonical line format for the GL calls they both capture.
//
// Determinism: out-params (Gen*/Get* results) are filled with a deterministic
// counter so two runs on the same input produce byte-identical traces.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "drawlist.h"      // GLBackend
#include "gfx_sha256.h"    // gfx_sha256_hex (shared with the shim)

namespace dgf {
namespace gfx {

class GLTraceFormat : public GLBackend {
public:
    // Canonical line for one op (no sequence number).
    std::vector<std::string>& lines() { return lines_; }
    const std::vector<std::string>& lines() const { return lines_; }
    size_t count() const { return lines_.size(); }
    void clear() { lines_.clear(); }

    // Canonical text: header + "<seq> <line>" per call.
    std::string toText() const {
        std::string out = "# dgf-gltrace v1\n";
        for (size_t i = 0; i < lines_.size(); ++i)
            out += std::to_string(i + 1) + " " + lines_[i] + "\n";
        return out;
    }

    // First line index (0-based) where `a` and `b` differ, or -1 if identical.
    // (Self-contained divergence check for the ctest; the CLI is trace_diff.py.)
    static int firstDivergence(const std::vector<std::string>& a,
                               const std::vector<std::string>& b) {
        const size_t n = a.size() < b.size() ? a.size() : b.size();
        for (size_t i = 0; i < n; ++i)
            if (a[i] != b[i]) return static_cast<int>(i);
        return a.size() == b.size() ? -1 : static_cast<int>(n);
    }

    // ── arg formatting (matches tools/glxtrace.c exactly) ──────────────────
    static std::string hx(uint64_t v) { char b[16]; std::snprintf(b, sizeof b, "0x%08x", (uint32_t)v); return b; }
    static std::string hx16(uint64_t v) { char b[8]; std::snprintf(b, sizeof b, "0x%02x", (uint8_t)v); return b; }
    static std::string fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); char b[16]; std::snprintf(b, sizeof b, "0x%08x", u); return b; }
    static std::string dtok(const void* p, size_t n) {
        if (p && n > 0) { char h[65]; gfx_sha256_hex((const uint8_t*)p, n, h); char b[160]; std::snprintf(b, sizeof b, "0x%zx@%s", n, h); return b; }
        char b[32]; std::snprintf(b, sizeof b, "0x%zx", n); return b;
    }
    // texel bytes for the game's formats (RGB/RGBA x FLOAT/UINT/byte)
    static size_t texel_bytes(uint32_t format, uint32_t type) {
        int cp = (format == 0x1908) ? 4 : (format == 0x1907) ? 3 : 1;
        int tp = (type == 0x1406) ? 4 : (type == 0x1405) ? 4 : 1;
        return (size_t)cp * (size_t)tp;
    }

    // deterministic name allocator (fills Gen* out-params; recorded too)
    uint32_t nextName() { return ++gen_counter_; }

public:
    void rec(const std::string& line) { lines_.push_back(line); }

    // ── state ─────────────────────────────────────────────────────────────
    void Enable(uint32_t c) override { rec("glEnable " + hx(c)); }
    void Disable(uint32_t c) override { rec("glDisable " + hx(c)); }
    void EnableVertexAttribArray(uint32_t i) override { rec("glEnableVertexAttribArray " + hx(i)); }
    void DisableVertexAttribArray(uint32_t i) override { rec("glDisableVertexAttribArray " + hx(i)); }
    void CullFace(uint32_t m) override { rec("glCullFace " + hx(m)); }
    void BlendEquation(uint32_t m) override { rec("glBlendEquation " + hx(m)); }
    void BlendEquationSeparate(uint32_t r, uint32_t a) override { rec("glBlendEquationSeparate " + hx(r) + " " + hx(a)); }
    void BlendFunc(uint32_t s, uint32_t d) override { rec("glBlendFunc " + hx(s) + " " + hx(d)); }
    void BlendFuncSeparate(uint32_t sr, uint32_t dr, uint32_t sa, uint32_t da) override {
        rec("glBlendFuncSeparate " + hx(sr) + " " + hx(dr) + " " + hx(sa) + " " + hx(da));
    }
    void Viewport(int32_t x, int32_t y, int32_t w, int32_t h) override {
        rec("glViewport " + hx(x) + " " + hx(y) + " " + hx(w) + " " + hx(h));
    }
    void Scissor(int32_t x, int32_t y, int32_t w, int32_t h) override {
        rec("glScissor " + hx(x) + " " + hx(y) + " " + hx(w) + " " + hx(h));
    }
    void ClearColor(float r, float g, float b, float a) override {
        rec("glClearColor " + fb(r) + " " + fb(g) + " " + fb(b) + " " + fb(a));
    }
    void ClearStencil(int32_t s) override { rec("glClearStencil " + hx(s)); }
    void Clear(uint32_t m) override { rec("glClear " + hx(m)); }
    void DrawArrays(uint32_t m, int32_t f0, uint32_t c) override {
        rec("glDrawArrays " + hx(m) + " " + hx(f0) + " " + hx(c));
    }
    void DrawElements(uint32_t m, uint32_t c, uint32_t t, const void* idx) override {
        const size_t sz = c * ((t == 0x1405) ? 4 : 2);
        rec("glDrawElements " + hx(m) + " " + hx(c) + " " + hx(t) + " " + dtok(idx, sz));
    }

    // ── textures ──────────────────────────────────────────────────────────
    void ActiveTexture(uint32_t u) override { rec("glActiveTexture " + hx(u)); }
    void BindTexture(uint32_t t, uint32_t x) override { rec("glBindTexture " + hx(t) + " " + hx(x)); }
    void DeleteTextures(uint32_t n) override { rec("glDeleteTextures " + hx(n)); }
    void GenTextures(uint32_t n, uint32_t* out) override {
        std::string s = "glGenTextures " + hx(n);
        for (uint32_t i = 0; i < n; ++i) { uint32_t v = nextName(); if (out) out[i] = v; s += " " + hx(v); }
        rec(s);
    }
    void TexParameteri(uint32_t t, uint32_t p, int32_t v) override { rec("glTexParameteri " + hx(t) + " " + hx(p) + " " + hx(v)); }
    void TexParameterf(uint32_t t, uint32_t p, float v) override { rec("glTexParameterf " + hx(t) + " " + hx(p) + " " + fb(v)); }
    void TexImage2D(uint32_t t, int32_t l, uint32_t ifmt, int32_t w, int32_t h, int32_t b,
                    uint32_t fmt, uint32_t type, const void* px) override {
        const size_t sz = (size_t)w * (size_t)h * texel_bytes(fmt, type);
        rec("glTexImage2D " + hx(t) + " " + hx(l) + " " + hx(ifmt) + " " + hx(w) + " " + hx(h) +
            " " + hx(b) + " " + hx(fmt) + " " + hx(type) + " " + dtok(px, sz));
    }
    void CompressedTexImage2D(uint32_t t, int32_t l, uint32_t ifmt, int32_t w, int32_t h,
                              int32_t b, uint32_t sz, const void* d) override {
        rec("glCompressedTexImage2D " + hx(t) + " " + hx(l) + " " + hx(ifmt) + " " + hx(w) +
            " " + hx(h) + " " + hx(b) + " " + dtok(d, sz));
    }
    void TexSubImage2D(uint32_t t, int32_t l, int32_t x, int32_t y, int32_t w, int32_t h,
                       uint32_t fmt, uint32_t type, const void* px) override {
        const size_t sz = (size_t)w * (size_t)h * texel_bytes(fmt, type);
        rec("glTexSubImage2D " + hx(t) + " " + hx(l) + " " + hx(x) + " " + hx(y) + " " + hx(w) +
            " " + hx(h) + " " + hx(fmt) + " " + hx(type) + " " + dtok(px, sz));
    }

    // ── uniforms ──────────────────────────────────────────────────────────
    void Uniform1f(int32_t l, float v) override { rec("glUniform1f " + hx(l) + " " + fb(v)); }
    void Uniform1i(int32_t l, int32_t v) override { rec("glUniform1i " + hx(l) + " " + hx(v)); }
    void Uniform2f(int32_t l, float x, float y) override { rec("glUniform2f " + hx(l) + " " + fb(x) + " " + fb(y)); }
    void Uniform3f(int32_t l, float x, float y, float z) override { rec("glUniform3f " + hx(l) + " " + fb(x) + " " + fb(y) + " " + fb(z)); }
    void Uniform4f(int32_t l, float x, float y, float z, float w) override {
        rec("glUniform4f " + hx(l) + " " + fb(x) + " " + fb(y) + " " + fb(z) + " " + fb(w));
    }
    void Uniform1iv(int32_t l, int32_t n, const int* v) override {
        std::string s = "glUniform1iv " + hx(l) + " " + hx(n);
        for (int32_t i = 0; i < n; ++i) s += " " + hx(v[i]);
        rec(s);
    }
    void Uniform2fv(int32_t l, int32_t n, const float* v) override {
        std::string s = "glUniform2fv " + hx(l) + " " + hx(n);
        for (int32_t i = 0; i < 2 * n; ++i) s += " " + fb(v[i]);
        rec(s);
    }
    void Uniform3fv(int32_t l, int32_t n, const float* v) override {
        std::string s = "glUniform3fv " + hx(l) + " " + hx(n);
        for (int32_t i = 0; i < 3 * n; ++i) s += " " + fb(v[i]);
        rec(s);
    }
    void Uniform4fv(int32_t l, int32_t n, const float* v) override {
        std::string s = "glUniform4fv " + hx(l) + " " + hx(n);
        for (int32_t i = 0; i < 4 * n; ++i) s += " " + fb(v[i]);
        rec(s);
    }
    void UniformMatrix2fv(int32_t l, int32_t n, bool tr, const float* m) override {
        std::string s = "glUniformMatrix2fv " + hx(l) + " " + hx(n) + " " + hx16(tr ? 1 : 0);
        for (int32_t i = 0; i < 4 * n; ++i) s += " " + fb(m[i]);
        rec(s);
    }
    void UniformMatrix3fv(int32_t l, int32_t n, bool tr, const float* m) override {
        std::string s = "glUniformMatrix3fv " + hx(l) + " " + hx(n) + " " + hx16(tr ? 1 : 0);
        for (int32_t i = 0; i < 9 * n; ++i) s += " " + fb(m[i]);
        rec(s);
    }
    void UniformMatrix4fv(int32_t l, int32_t n, bool tr, const float* m) override {
        std::string s = "glUniformMatrix4fv " + hx(l) + " " + hx(n) + " " + hx16(tr ? 1 : 0);
        for (int32_t i = 0; i < 16 * n; ++i) s += " " + fb(m[i]);
        rec(s);
    }

    // ── programs / buffers / vertex ───────────────────────────────────────
    void DeleteProgram(uint32_t p) override { rec("glDeleteProgram " + hx(p)); }
    void DeleteShader(uint32_t s) override { rec("glDeleteShader " + hx(s)); }
    void GetIntegerv(uint32_t p, int32_t* out) override { if (out) *out = 0; rec("glGetIntegerv " + hx(p) + " => " + hx(0)); }
    void GenFramebuffers(uint32_t n, uint32_t* out) override {
        std::string s = "glGenFramebuffers " + hx(n);
        for (uint32_t i = 0; i < n; ++i) { uint32_t v = nextName(); if (out) out[i] = v; s += " " + hx(v); }
        rec(s);
    }
    void BindFramebuffer(uint32_t t, uint32_t fbo) override { rec("glBindFramebuffer " + hx(t) + " " + hx(fbo)); }
    void FramebufferTexture2D(uint32_t t, uint32_t a, uint32_t tt, uint32_t tex, int32_t l) override {
        rec("glFramebufferTexture2D " + hx(t) + " " + hx(a) + " " + hx(tt) + " " + hx(tex) + " " + hx(l));
    }
    void GenRenderbuffers(uint32_t n, uint32_t* out) override {
        std::string s = "glGenRenderbuffers " + hx(n);
        for (uint32_t i = 0; i < n; ++i) { uint32_t v = nextName(); if (out) out[i] = v; s += " " + hx(v); }
        rec(s);
    }
    void BindRenderbuffer(uint32_t t, uint32_t rb) override { rec("glBindRenderbuffer " + hx(t) + " " + hx(rb)); }
    void RenderbufferStorage(uint32_t t, uint32_t ifmt, int32_t w, int32_t h) override {
        rec("glRenderbufferStorage " + hx(t) + " " + hx(ifmt) + " " + hx(w) + " " + hx(h));
    }
    void FramebufferRenderbuffer(uint32_t t, uint32_t a, uint32_t rt, uint32_t rb) override {
        rec("glFramebufferRenderbuffer " + hx(t) + " " + hx(a) + " " + hx(rt) + " " + hx(rb));
    }
    void GenBuffers(uint32_t n, uint32_t* out) override {
        std::string s = "glGenBuffers " + hx(n);
        for (uint32_t i = 0; i < n; ++i) { uint32_t v = nextName(); if (out) out[i] = v; s += " " + hx(v); }
        rec(s);
    }
    void DeleteBuffers(uint32_t b) override { rec("glDeleteBuffers " + hx(b)); }
    void BindBuffer(uint32_t t, uint32_t b) override { rec("glBindBuffer " + hx(t) + " " + hx(b)); }
    void BufferData(uint32_t t, uint32_t sz, const void* d, uint32_t u) override {
        rec("glBufferData " + hx(t) + " " + dtok(d, sz) + " " + hx(u));
    }
    void VertexAttribPointer(uint32_t idx, int32_t size, uint32_t type, uint32_t norm,
                             int32_t stride, const void* p) override {
        char pb[24]; std::snprintf(pb, sizeof pb, "0x%p", p);
        rec("glVertexAttribPointer " + hx(idx) + " " + hx(size) + " " + hx(type) + " " +
            hx16(norm) + " " + hx(stride) + " " + pb);
    }
    void VertexAttrib4f(int32_t l, float x, float y, float z, float w) override {
        rec("glVertexAttrib4f " + hx(l) + " " + fb(x) + " " + fb(y) + " " + fb(z) + " " + fb(w));
    }
    void VertexAttrib3f(int32_t l, float x, float y, float z) override {
        rec("glVertexAttrib3f " + hx(l) + " " + fb(x) + " " + fb(y) + " " + fb(z));
    }
    void VertexAttrib2f(int32_t l, float x, float y) override {
        rec("glVertexAttrib2f " + hx(l) + " " + fb(x) + " " + fb(y));
    }
    void UseProgram(uint32_t p) override { rec("glUseProgram " + hx(p)); }

    // ── engine-level state ops + frame boundary ───────────────────────────
    void SwapBuffers() override { rec("eglSwapBuffers"); }
    void SetTest(uint32_t key) override { rec("SetTest " + hx(key)); }
    void SetBlend(uint32_t mode) override { rec("SetBlend " + hx(mode)); }
    void SetupShader(uint32_t idx) override { rec("SetupShader " + hx(idx)); }
    void SetDrawBindIndexData(uint32_t f0, uint32_t f1, uint32_t f2, uint32_t f3,
                              uint32_t f4, uint32_t f5) override {
        rec("SetDrawBindIndexData " + hx(f0) + " " + hx(f1) + " " + hx(f2) +
            " " + hx(f3) + " " + hx(f4) + " " + hx(f5));
    }

private:
    std::vector<std::string> lines_;
    uint32_t gen_counter_ = 0;
};

}  // namespace gfx
}  // namespace dgf
