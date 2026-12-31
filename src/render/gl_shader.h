// gl_shader.h — GLSL shader source strings and compilation logic.
// Spec: BLOCK_J J3 (shader variants), BLOCK_J J9 (bone-skinning formulas).
// The shaders are clean-room GLSL 3.30 (desktop GL 3.3 core) matching the
// recovered GLES2 uniform/attribute layout. Tested without OpenGL by validating
// shader source strings, uniform names, and attribute bindings.

#pragma once
#include <string>
#include <cstdint>

namespace dgf {

// ── Shader variant IDs ──
// 72 vertex + 48 fragment variants covering: rigid, lit, textured,
// skinned (one-bone/two-bone), alpha, blend, fog.
enum class ShaderVariant : int {
    Rigid = 0,       // No bones, no lighting, no texture
    Lit = 1,         // No bones, lighting, no texture
    Textured = 2,    // No bones, no lighting, texture
    LitTextured = 3, // No bones, lighting, texture
    OneBone = 4,     // One-bone skinning, no lighting, no texture
    OneBoneLit = 5,  // One-bone skinning, lighting, no texture
    OneBoneTextured = 6,  // One-bone skinning, texture
    OneBoneLitTextured = 7, // One-bone skinning, lighting, texture
    TwoBone = 8,      // Two-bone skinning, no lighting, no texture
    TwoBoneLit = 9,   // Two-bone skinning, lighting, no texture
    TwoBoneTextured = 10, // Two-bone skinning, texture
    TwoBoneLitTextured = 11, // Two-bone skinning, lighting, texture
    Alpha = 12,       // Alpha-blended variant
    Fog = 13,         // Fog variant
};

// ── Uniform/attribute bindings (recovered from ALDefaultShaderImpGLES) ──
struct ShaderBindings {
    // Uniforms
    static constexpr const char* kMVPMatrix = "uMVPMatrix";      // model-view-projection
    static constexpr const char* kBoneMatrix = "uBoneMatrix";     // bone palette [27*3]
    static constexpr const char* kTexture = "uTexture";           // sampler2D
    static constexpr const char* kLightDir = "uLightDir";         // vec3 light direction
    static constexpr const char* kAmbient = "uAmbient";           // vec3 ambient color
    static constexpr const char* kDiffuse = "uDiffuse";           // vec3 diffuse color
    static constexpr const char* kFogColor = "uFogColor";         // vec3 fog color
    static constexpr const char* kFogNear = "uFogNear";           // float fog near
    static constexpr const char* kFogFar = "uFogFar";             // float fog far

    // Attributes
    static constexpr const char* kPosition = "aPosition";         // vec3
    static constexpr const char* kNormal = "aNormal";             // vec3
    static constexpr const char* kTexCoord0 = "aTexCoord0";       // vec2
    static constexpr const char* kBoneIndex = "aBoneIndex";       // vec2 (one-bone: x used, two-bone: xy used)
    static constexpr const char* kBoneWeight = "aBoneWeight";     // float (one-bone: weight, two-bone: blend)

    // Constants
    static constexpr int kMaxBones = 27;       // uBoneMatrix[27*3]
    static constexpr int kBoneMatrixRows = 3;  // 3 rows per bone
};

// ── One-bone skinning function (BLOCK_J J9) ──
// int b = int(aBoneIndex.x) * 3;
// vec4 p;
// p.x = dot(aPosition, uBoneMatrix[b + 0]);
// p.y = dot(aPosition, uBoneMatrix[b + 1]);
// p.z = dot(aPosition, uBoneMatrix[b + 2]);
// p.w = aPosition.w;
// gl_Position = uMVPMatrix * p;
inline std::string skinOneBoneVertex() {
    return std::string(
        "// One-bone skinning (BLOCK_J J9)\n"
        "vec4 skinOneBone(vec4 position, vec2 boneIndex, float boneWeight) {\n"
        "    int b = int(boneIndex.x) * 3;\n"
        "    vec4 p;\n"
        "    p.x = dot(position, uBoneMatrix[b + 0]);\n"
        "    p.y = dot(position, uBoneMatrix[b + 1]);\n"
        "    p.z = dot(position, uBoneMatrix[b + 2]);\n"
        "    p.w = position.w;\n"
        "    return p;\n"
        "}\n"
    );
}

// ── Two-bone skinning function (BLOCK_J J9) ──
// vec4 p0 = skin(aPosition, int(aBoneIndex.x) * 3);
// vec4 p1 = skin(aPosition, int(aBoneIndex.y) * 3);
// vec4 p = p0 * aBoneWeight + p1 * (1.0 - aBoneWeight);
// gl_Position = uMVPMatrix * p;
inline std::string skinTwoBoneVertex() {
    return std::string(
        "// Two-bone skinning (BLOCK_J J9)\n"
        "vec4 skinTwoBone(vec4 position, vec2 boneIndex, float boneWeight) {\n"
        "    vec4 p0 = skinOneBone(position, vec2(boneIndex.x, 0.0), 1.0);\n"
        "    vec4 p1 = skinOneBone(position, vec2(boneIndex.y, 0.0), 1.0);\n"
        "    return p0 * boneWeight + p1 * (1.0 - boneWeight);\n"
        "}\n"
    );
}

// ── Rigid vertex shader (no bones, no lighting, no texture) ──
inline std::string rigidVertexShader() {
    return std::string(
        "#version 330\n"
        "uniform mat4 uMVPMatrix;\n"
        "in vec3 aPosition;\n"
        "void main() {\n"
        "    gl_Position = uMVPMatrix * vec4(aPosition, 1.0);\n"
        "}\n"
    );
}

// ── One-bone skinned vertex shader ──
inline std::string oneBoneVertexShader() {
    return std::string(
        "#version 330\n"
        "uniform mat4 uMVPMatrix;\n"
        "uniform vec4 uBoneMatrix[27*3];\n"
        "in vec3 aPosition;\n"
        "in vec2 aBoneIndex;\n"
        "in float aBoneWeight;\n"
        "vec4 skinOneBone(vec4 position, vec2 boneIndex, float boneWeight) {\n"
        "    int b = int(boneIndex.x) * 3;\n"
        "    vec4 p;\n"
        "    p.x = dot(position, uBoneMatrix[b + 0]);\n"
        "    p.y = dot(position, uBoneMatrix[b + 1]);\n"
        "    p.z = dot(position, uBoneMatrix[b + 2]);\n"
        "    p.w = position.w;\n"
        "    return p;\n"
        "}\n"
        "void main() {\n"
        "    vec4 p = skinOneBone(vec4(aPosition, 1.0), aBoneIndex, aBoneWeight);\n"
        "    gl_Position = uMVPMatrix * p;\n"
        "}\n"
    );
}

// ── Two-bone skinned vertex shader ──
inline std::string twoBoneVertexShader() {
    return std::string(
        "#version 330\n"
        "uniform mat4 uMVPMatrix;\n"
        "uniform vec4 uBoneMatrix[27*3];\n"
        "in vec3 aPosition;\n"
        "in vec2 aBoneIndex;\n"
        "in float aBoneWeight;\n"
        "vec4 skinOneBone(vec4 position, vec2 boneIndex, float boneWeight) {\n"
        "    int b = int(boneIndex.x) * 3;\n"
        "    vec4 p;\n"
        "    p.x = dot(position, uBoneMatrix[b + 0]);\n"
        "    p.y = dot(position, uBoneMatrix[b + 1]);\n"
        "    p.z = dot(position, uBoneMatrix[b + 2]);\n"
        "    p.w = position.w;\n"
        "    return p;\n"
        "}\n"
        "vec4 skinTwoBone(vec4 position, vec2 boneIndex, float boneWeight) {\n"
        "    vec4 p0 = skinOneBone(position, vec2(boneIndex.x, 0.0), 1.0);\n"
        "    vec4 p1 = skinOneBone(position, vec2(boneIndex.y, 0.0), 1.0);\n"
        "    return p0 * boneWeight + p1 * (1.0 - boneWeight);\n"
        "}\n"
        "void main() {\n"
        "    vec4 p = skinTwoBone(vec4(aPosition, 1.0), aBoneIndex, aBoneWeight);\n"
        "    gl_Position = uMVPMatrix * p;\n"
        "}\n"
    );
}

// ── Textured fragment shader (sample texture, no lighting) ──
inline std::string texturedFragmentShader() {
    return std::string(
        "#version 330\n"
        "uniform sampler2D uTexture;\n"
        "in vec2 vTexCoord0;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    fragColor = texture(uTexture, vTexCoord0);\n"
        "}\n"
    );
}

// ── Lit fragment shader (directional + ambient lighting, no texture) ──
inline std::string litFragmentShader() {
    return std::string(
        "#version 330\n"
        "uniform vec3 uLightDir;\n"
        "uniform vec3 uAmbient;\n"
        "uniform vec3 uDiffuse;\n"
        "in vec3 vNormal;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    vec3 N = normalize(vNormal);\n"
        "    float diff = max(dot(N, normalize(uLightDir)), 0.0);\n"
        "    vec3 color = uAmbient + uDiffuse * diff;\n"
        "    fragColor = vec4(color, 1.0);\n"
        "}\n"
    );
}

// ── Lit + textured fragment shader ──
inline std::string litTexturedFragmentShader() {
    return std::string(
        "#version 330\n"
        "uniform sampler2D uTexture;\n"
        "uniform vec3 uLightDir;\n"
        "uniform vec3 uAmbient;\n"
        "uniform vec3 uDiffuse;\n"
        "in vec2 vTexCoord0;\n"
        "in vec3 vNormal;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    vec3 N = normalize(vNormal);\n"
        "    float diff = max(dot(N, normalize(uLightDir)), 0.0);\n"
        "    vec3 light = uAmbient + uDiffuse * diff;\n"
        "    vec4 tex = texture(uTexture, vTexCoord0);\n"
        "    fragColor = vec4(tex.rgb * light, tex.a);\n"
        "}\n"
    );
}

// ── Fog fragment shader (fog blend) ──
inline std::string fogFragmentShader() {
    return std::string(
        "#version 330\n"
        "uniform vec3 uFogColor;\n"
        "uniform float uFogNear;\n"
        "uniform float uFogFar;\n"
        "in float vFogFactor;\n"
        "in vec4 vBaseColor;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    float fog = clamp((vFogFactor - uFogNear) / (uFogFar - uFogNear), 0.0, 1.0);\n"
        "    fragColor = mix(vBaseColor, vec4(uFogColor, 1.0), fog);\n"
        "}\n"
    );
}

// ── Get the vertex shader source for a variant ──
inline std::string getVertexShader(ShaderVariant variant) {
    switch (variant) {
        case ShaderVariant::Rigid:
        case ShaderVariant::Textured:
        case ShaderVariant::Alpha:
        case ShaderVariant::Fog:
            return rigidVertexShader();
        case ShaderVariant::OneBone:
        case ShaderVariant::OneBoneTextured:
        case ShaderVariant::OneBoneLit:
        case ShaderVariant::OneBoneLitTextured:
            return oneBoneVertexShader();
        case ShaderVariant::TwoBone:
        case ShaderVariant::TwoBoneTextured:
        case ShaderVariant::TwoBoneLit:
        case ShaderVariant::TwoBoneLitTextured:
            return twoBoneVertexShader();
        default:
            return rigidVertexShader();
    }
}

// ── Get the fragment shader source for a variant ──
inline std::string getFragmentShader(ShaderVariant variant) {
    switch (variant) {
        case ShaderVariant::Rigid:
        case ShaderVariant::OneBone:
        case ShaderVariant::TwoBone:
            return litFragmentShader();  // base lighting
        case ShaderVariant::Textured:
        case ShaderVariant::OneBoneTextured:
        case ShaderVariant::TwoBoneTextured:
            return texturedFragmentShader();
        case ShaderVariant::LitTextured:
        case ShaderVariant::OneBoneLitTextured:
        case ShaderVariant::TwoBoneLitTextured:
            return litTexturedFragmentShader();
        case ShaderVariant::Fog:
            return fogFragmentShader();
        default:
            return litFragmentShader();
    }
}

// ── Texture format constants (BLOCK_J J3) ──
// ETC1 compressed textures: GL_ETC1_RGB8_OES = 0x8D64
// ETC2 upgrade path: GL_COMPRESSED_RGB8_ETC2 = 0x9274
// EC1A ("ETC1 + Alpha"): second ETC1-compressed texture carrying alpha mask
// KTX container: standard Khronos KTX v1, 12-byte identifier
static constexpr uint32_t GL_ETC1_RGB8_OES = 0x8D64;
static constexpr uint32_t GL_COMPRESSED_RGB8_ETC2 = 0x9274;
static constexpr uint32_t GL_RGBA = 0x1908;
static constexpr uint32_t GL_UNSIGNED_BYTE = 0x1401;
static constexpr uint32_t GL_NEAREST = 0x2600;
static constexpr uint32_t GL_CLAMP_TO_EDGE = 0x812F;
static constexpr uint32_t GL_TEXTURE0 = 0x84C0;

// KTX identifier (12 bytes): AB 4B 54 58 20 31 31 BB 0D 0A 1A 0A
static constexpr uint8_t kKtxIdentifier[12] = {
    0xAB, 0x4B, 0x54, 0x58, 0x20, 0x31, 0x31, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
};

// ── Check if a data buffer starts with the KTX identifier ──
inline bool isKtx(const uint8_t* data, size_t size) {
    if (size < 12) return false;
    for (int i = 0; i < 12; ++i) {
        if (data[i] != kKtxIdentifier[i]) return false;
    }
    return true;
}

}  // namespace dgf
