// dgf_default_shader.h — Byte-exact port of the original's default-shader
// subsystem, ALDefaultShaderImpGLES (Ghidra 0x391xxx, program 'dgf').
//
// The original ships its shaders as three embedded ALLZ-compressed streams
// (shader_data.h), decoded at construction by ALLzDecoder (allz.h, verified
// byte-identical to the original's ALLzDecoder::Decode):
//
//   FragShaderData  48 unique fragment GLSL bodies + a 576-slot offset table
//   VertShaderData  72 unique vertex   GLSL bodies + a 576-slot offset table
//   UseShaderData   shader-use bytecode (decoded; not consumed by the active
//                   GetShaderIndex -> DoSetupShader -> MakeShader path)
//
// A 576-domain index selects a (vertex, fragment) shader PAIR: the same index
// is applied to each stream's offset table (Get{Vert,Frag}ShaderSource), which
// maps the index to one of the shared GLSL bodies. GetShaderIndex folds the
// material/vertex axes into that index. MakeShader compiles the pair with the
// original's exact GL sequence:
//
//   glCreateProgram
//   glCreateShader(GL_VERTEX_SHADER=0x8B31); glShaderSource; glCompileShader;
//       glAttachShader
//   glCreateShader(GL_FRAGMENT_SHADER=0x8B30); glShaderSource; glCompileShader;
//       glAttachShader
//   glLinkProgram
//
// The ONLY changes from the original (per the task: "only what is necessary to
// work with the other subsystems"):
//   1. GL entry points are injected (DGFShaderGL) instead of linked directly,
//      so the port runs headless (the ctest) and on the desktop GL backend.
//   2. The GLES2 GLSL (no #version, attribute/varying/gl_FragColor/texture2D)
//      is compiled with a "#version 130" prefix so it builds in a desktop GL
//      3.x CORE context. 130 is the first core-profile version that keeps the
//      legacy keyword/function names; 150+ strips gl_FragColor/texture2D. The
//      GLSL bytes themselves are untouched (the prefix is a separate source
//      string concatenated by glShaderSource).
//
// Decompiled anchors (Ghidra 'dgf'):
//   ctor                0x391454   ALDefaultShaderImpGLES::ALDefaultShaderImpGLES
//   GetVertShaderSource 0x391c7c   base + table[index+1]
//   GetFragShaderSource 0x391bac   base + table[index+1]
//   GetShaderIndex      0x38fffc   (this, ALMaterialImp, ALVertexListImp)
//   GetShaderIndex      0x391c18   (7 compact axes -> 576-domain product index)
//   GetShaderIndexInternal 0x391e2c fragCount*vertIndex + fragIndex
//   MakeShader          0x391694   compile+link pipeline
//   DoSetupShader       0x391ce8   select pair, call MakeShader

#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

#include "shader_data.h"
#include "../assets/allz.h"

namespace dgf {

// ── GL entry-point injection ──────────────────────────────────────────────
// The subset of GL the compile pipeline needs. The renderer fills this with
// its loaded pointers; the ctest fills it with a recording stub.
struct DGFShaderGL {
    uint32_t (*glCreateProgram)() = nullptr;
    uint32_t (*glCreateShader)(uint32_t type) = nullptr;
    void (*glShaderSource)(uint32_t shader, int count,
                           const char* const* source, const int* length) = nullptr;
    void (*glCompileShader)(uint32_t shader) = nullptr;
    void (*glAttachShader)(uint32_t program, uint32_t shader) = nullptr;
    void (*glLinkProgram)(uint32_t program) = nullptr;
    uint32_t (*glGetError)() = nullptr;
};

class DGFDefaultShaderGLES {
public:
    // Original GL enums (kept local so the port carries its own constants).
    static constexpr uint32_t kGLVertexShader = 0x8B31;
    static constexpr uint32_t kGLFragmentShader = 0x8B30;

    // The GLES2->desktop dialect shim (see file header).
    static constexpr const char* kVersionPrefix = "#version 130\n";

    // A decoded shader stream: the ALLZ payload, which is a little-endian
    // offset table (u32[0] = variant-slot count, u32[1..count] = per-slot body
    // offsets) followed by the concatenated null-terminated GLSL bodies.
    struct Stream {
        std::vector<uint8_t> data;

        const uint8_t* base() const { return data.data(); }
        size_t size() const { return data.size(); }
        // u32[0]: the number of variant slots (576 for both shader streams).
        uint32_t count() const {
            return data.size() >= 4 ? le32(data.data() + 0) : 0;
        }
        // Get{Vert,Frag}ShaderSource(index): decoded_base + table[index+1].
        // Returns the null-terminated GLSL source for that slot.
        const char* source(uint32_t index) const {
            const uint8_t* b = base();
            if (data.size() < (size_t)(index + 2) * 4) return nullptr;
            uint32_t off = le32(b + (size_t)(index + 1) * 4);
            if (off >= data.size()) return nullptr;
            return reinterpret_cast<const char*>(b + off);
        }
    };

    DGFDefaultShaderGLES()
        : frag_(decode(kFragShaderData, kFragShaderDataSize)),
          vert_(decode(kVertShaderData, kVertShaderDataSize)),
          use_(decode(kUseShaderData, kUseShaderDataSize)) {}

    // ── Source access (byte-exact GLSL) ───────────────────────────────────
    const char* GetVertShaderSource(uint32_t index) const { return vert_.source(index); }
    const char* GetFragShaderSource(uint32_t index) const { return frag_.source(index); }
    const Stream& vertStream() const { return vert_; }
    const Stream& fragStream() const { return frag_; }
    const Stream& useStream() const { return use_; }
    uint32_t vertCount() const { return vert_.count(); }  // 576
    uint32_t fragCount() const { return frag_.count(); }  // 576

    // ── Variant selection (byte-exact) ────────────────────────────────────
    // GetShaderIndexInternal(vertIndex, fragIndex) = fragCount*vertIndex +
    // fragIndex (0x391e2c).
    uint32_t GetShaderIndexInternal(uint32_t vertIndex, uint32_t fragIndex) const {
        return fragCount() * vertIndex + fragIndex;
    }

    // GetShaderIndex over the seven compact shader axes (0x391c18). This is the
    // 576-domain product index that selects a (vert,frag) pair. The axes are
    // derived from the material/vertex state by the caller (see the 3-arg form,
    // which is the integration seam over ALMaterialImp/ALVertexListImp — the L2
    // resource structures).
    //
    //   return param_6 +
    //          (((param_4 + ((param_3 + (param_2 + (param_1 + param_7)*3)*2)*2)*3
    //            + param_5) * 2)
    static uint32_t GetShaderIndex(uint32_t a1, uint32_t a2, bool a3, bool a4,
                                   uint32_t a5, bool a6, uint32_t a7) {
        return (uint32_t)a6 +
               (((uint32_t)a4 + ((uint32_t)a3 + (a2 + (a1 + a7) * 3) * 2) * 2) * 3 + a5) * 2;
    }

    // ── Compilation (byte-exact GL sequence) ──────────────────────────────
    // DoSetupShader(index) (0x391ce8): select the (vert,frag) pair for the slot
    // and compile+link it. Returns the new program handle.
    uint32_t DoSetupShader(uint32_t index, const DGFShaderGL& gl) {
        return MakeShader(GetVertShaderSource(index), GetFragShaderSource(index), gl);
    }

    // MakeShader (0x391694): the original's compile+link pipeline. Compiles the
    // vertex stage (0x8B31) first, then the fragment stage (0x8B30), attaching
    // each after compile, then links. The GLES2 source is prefixed with
    // "#version 130" (a separate source string) for the desktop core context.
    uint32_t MakeShader(const char* vertSrc, const char* fragSrc, const DGFShaderGL& gl) {
        uint32_t program = gl.glCreateProgram ? gl.glCreateProgram() : 0;
        if (!program) return 0;
        // Vertex stage first (matches the original attach order).
        uint32_t vs = compileStage(vertSrc, kGLVertexShader, gl);
        if (vs && gl.glAttachShader) gl.glAttachShader(program, vs);
        // Fragment stage second.
        uint32_t fs = compileStage(fragSrc, kGLFragmentShader, gl);
        if (fs && gl.glAttachShader) gl.glAttachShader(program, fs);
        if (gl.glLinkProgram) gl.glLinkProgram(program);
        return program;
    }

private:
    static uint32_t le32(const uint8_t* p) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
               ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    }

    static Stream decode(const uint8_t* comp, size_t size) {
        Stream s;
        s.data = allzDecompress(comp, size);
        return s;
    }

    // Create + source + compile one stage. The "#version 130" prefix is passed
    // as a separate source string so the byte-exact GLES2 body is untouched.
    uint32_t compileStage(const char* src, uint32_t type, const DGFShaderGL& gl) const {
        if (!src || !gl.glCreateShader || !gl.glShaderSource || !gl.glCompileShader)
            return 0;
        uint32_t shader = gl.glCreateShader(type);
        const char* srcs[2] = {kVersionPrefix, src};
        gl.glShaderSource(shader, 2, srcs, nullptr);
        gl.glCompileShader(shader);
        return shader;
    }

    Stream frag_;
    Stream vert_;
    Stream use_;
};

}  // namespace dgf
