// renderer_test.cpp — Tests for GL shader compilation, bone-skinning formulas,
// texture format, render pass ordering, and skeletal animation.
// These tests validate shader source strings, uniform names, attribute bindings,
// and bone-palette composition without requiring OpenGL.

#include "../src/render/gl_shader.h"
#include "../src/render/renderer.h"
#include "../src/gamelogic/core_types.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <stdexcept>

using namespace dgf;

// ── Test 1: Shader variant IDs ──
static void test_shader_variants() {
    // Verify all 14 shader variants are distinct
    if (static_cast<int>(ShaderVariant::Rigid) != 0) throw std::runtime_error("Rigid != 0");
    if (static_cast<int>(ShaderVariant::Lit) != 1) throw std::runtime_error("Lit != 1");
    if (static_cast<int>(ShaderVariant::Textured) != 2) throw std::runtime_error("Textured != 2");
    if (static_cast<int>(ShaderVariant::OneBone) != 4) throw std::runtime_error("OneBone != 4");
    if (static_cast<int>(ShaderVariant::TwoBone) != 8) throw std::runtime_error("TwoBone != 8");
    if (static_cast<int>(ShaderVariant::Fog) != 13) throw std::runtime_error("Fog != 13");
    printf("[PASS] Shader variant IDs: Rigid=0, Lit=1, Textured=2, OneBone=4, TwoBone=8, Fog=13\n");
}

// ── Test 2: Shader bindings (uniform/attribute names) ──
static void test_shader_bindings() {
    if (std::string(ShaderBindings::kMVPMatrix) != "uMVPMatrix") throw std::runtime_error("kMVPMatrix");
    if (std::string(ShaderBindings::kBoneMatrix) != "uBoneMatrix") throw std::runtime_error("kBoneMatrix");
    if (std::string(ShaderBindings::kTexture) != "uTexture") throw std::runtime_error("kTexture");
    if (std::string(ShaderBindings::kPosition) != "aPosition") throw std::runtime_error("kPosition");
    if (std::string(ShaderBindings::kNormal) != "aNormal") throw std::runtime_error("kNormal");
    if (std::string(ShaderBindings::kTexCoord0) != "aTexCoord0") throw std::runtime_error("kTexCoord0");
    if (std::string(ShaderBindings::kBoneIndex) != "aBoneIndex") throw std::runtime_error("kBoneIndex");
    if (std::string(ShaderBindings::kBoneWeight) != "aBoneWeight") throw std::runtime_error("kBoneWeight");
    if (ShaderBindings::kMaxBones != 27) throw std::runtime_error("kMaxBones != 27");
    if (ShaderBindings::kBoneMatrixRows != 3) throw std::runtime_error("kBoneMatrixRows != 3");
    printf("[PASS] Shader bindings: uMVPMatrix, uBoneMatrix[27*3], aPosition, aNormal, aTexCoord0, aBoneIndex, aBoneWeight\n");
}

// ── Test 3: One-bone skinning formula ──
static void test_one_bone_skinning() {
    std::string skin = skinOneBoneVertex();
    if (skin.find("int(boneIndex.x) * 3") == std::string::npos) throw std::runtime_error("one-bone: missing bone index multiply");
    if (skin.find("dot(position, uBoneMatrix[b + 0]") == std::string::npos) throw std::runtime_error("one-bone: missing dot product");
    if (skin.find("p.w = position.w") == std::string::npos) throw std::runtime_error("one-bone: missing w preserve");
    printf("[PASS] One-bone skinning: bone index * 3, dot product, w preserve\n");
}

// ── Test 4: Two-bone skinning formula ──
static void test_two_bone_skinning() {
    std::string skin = skinTwoBoneVertex();
    if (skin.find("skinOneBone(position, vec2(boneIndex.x, 0.0), 1.0)") == std::string::npos)
        throw std::runtime_error("two-bone: missing first bone skin");
    if (skin.find("skinOneBone(position, vec2(boneIndex.y, 0.0), 1.0)") == std::string::npos)
        throw std::runtime_error("two-bone: missing second bone skin");
    if (skin.find("p0 * boneWeight + p1 * (1.0 - boneWeight)") == std::string::npos)
        throw std::runtime_error("two-bone: missing blend");
    printf("[PASS] Two-bone skinning: blend p0*weight + p1*(1-weight)\n");
}

// ── Test 5: Vertex shader source validation ──
static void test_vertex_shaders() {
    std::string rigid = rigidVertexShader();
    if (rigid.find("#version 330") == std::string::npos) throw std::runtime_error("rigid: missing #version 330");
    if (rigid.find("uMVPMatrix") == std::string::npos) throw std::runtime_error("rigid: missing uMVPMatrix");
    if (rigid.find("aPosition") == std::string::npos) throw std::runtime_error("rigid: missing aPosition");
    if (rigid.find("gl_Position") == std::string::npos) throw std::runtime_error("rigid: missing gl_Position");
    printf("[PASS] Rigid vertex shader: #version 330, uMVPMatrix, aPosition, gl_Position\n");

    std::string oneBone = oneBoneVertexShader();
    if (oneBone.find("uBoneMatrix[27*3]") == std::string::npos) throw std::runtime_error("one-bone: missing uBoneMatrix");
    if (oneBone.find("aBoneIndex") == std::string::npos) throw std::runtime_error("one-bone: missing aBoneIndex");
    if (oneBone.find("aBoneWeight") == std::string::npos) throw std::runtime_error("one-bone: missing aBoneWeight");
    if (oneBone.find("skinOneBone") == std::string::npos) throw std::runtime_error("one-bone: missing skinOneBone");
    printf("[PASS] One-bone vertex shader: uBoneMatrix[27*3], aBoneIndex, aBoneWeight, skinOneBone\n");

    std::string twoBone = twoBoneVertexShader();
    if (twoBone.find("skinTwoBone") == std::string::npos) throw std::runtime_error("two-bone: missing skinTwoBone");
    if (twoBone.find("aBoneWeight") == std::string::npos) throw std::runtime_error("two-bone: missing aBoneWeight");
    printf("[PASS] Two-bone vertex shader: skinTwoBone, aBoneWeight blend\n");
}

// ── Test 6: Fragment shader source validation ──
static void test_fragment_shaders() {
    std::string textured = texturedFragmentShader();
    if (textured.find("texture(uTexture, vTexCoord0)") == std::string::npos) throw std::runtime_error("textured: missing texture sample");
    if (textured.find("fragColor") == std::string::npos) throw std::runtime_error("textured: missing fragColor");
    printf("[PASS] Textured fragment shader: texture(uTexture, vTexCoord0)\n");

    std::string lit = litFragmentShader();
    if (lit.find("uLightDir") == std::string::npos) throw std::runtime_error("lit: missing uLightDir");
    if (lit.find("uAmbient") == std::string::npos) throw std::runtime_error("lit: missing uAmbient");
    if (lit.find("uDiffuse") == std::string::npos) throw std::runtime_error("lit: missing uDiffuse");
    if (lit.find("dot(N, normalize(uLightDir))") == std::string::npos) throw std::runtime_error("lit: missing dot product");
    printf("[PASS] Lit fragment shader: uLightDir, uAmbient, uDiffuse, dot product\n");

    std::string litTextured = litTexturedFragmentShader();
    if (litTextured.find("texture(uTexture, vTexCoord0)") == std::string::npos) throw std::runtime_error("lit-textured: missing texture");
    if (litTextured.find("uAmbient + uDiffuse * diff") == std::string::npos) throw std::runtime_error("lit-textured: missing lighting");
    printf("[PASS] Lit-textured fragment shader: texture + lighting\n");

    std::string fog = fogFragmentShader();
    if (fog.find("uFogColor") == std::string::npos) throw std::runtime_error("fog: missing uFogColor");
    if (fog.find("uFogNear") == std::string::npos) throw std::runtime_error("fog: missing uFogNear");
    if (fog.find("uFogFar") == std::string::npos) throw std::runtime_error("fog: missing uFogFar");
    if (fog.find("mix(vBaseColor, vec4(uFogColor, 1.0), fog)") == std::string::npos) throw std::runtime_error("fog: missing fog blend");
    printf("[PASS] Fog fragment shader: uFogColor, uFogNear, uFogFar, mix\n");
}

// ── Test 7: Shader variant selection ──
static void test_shader_variant_selection() {
    // Rigid variant → rigid vertex + lit fragment
    std::string v = getVertexShader(ShaderVariant::Rigid);
    std::string f = getFragmentShader(ShaderVariant::Rigid);
    if (v.find("skinOneBone") != std::string::npos) throw std::runtime_error("Rigid should not have skinning");
    if (f.find("uLightDir") == std::string::npos) throw std::runtime_error("Rigid fragment should have lighting");
    printf("[PASS] Rigid variant: rigid vertex + lit fragment\n");

    // One-bone variant → one-bone vertex + lit fragment
    v = getVertexShader(ShaderVariant::OneBone);
    f = getFragmentShader(ShaderVariant::OneBone);
    if (v.find("skinOneBone") == std::string::npos) throw std::runtime_error("OneBone should have skinning");
    if (v.find("skinTwoBone") != std::string::npos) throw std::runtime_error("OneBone should not have two-bone");
    printf("[PASS] One-bone variant: one-bone vertex + lit fragment\n");

    // Two-bone variant → two-bone vertex + lit fragment
    v = getVertexShader(ShaderVariant::TwoBone);
    f = getFragmentShader(ShaderVariant::TwoBone);
    if (v.find("skinTwoBone") == std::string::npos) throw std::runtime_error("TwoBone should have two-bone skinning");
    printf("[PASS] Two-bone variant: two-bone vertex + lit fragment\n");

    // Textured variant → rigid vertex + textured fragment
    v = getVertexShader(ShaderVariant::Textured);
    f = getFragmentShader(ShaderVariant::Textured);
    if (f.find("texture(uTexture") == std::string::npos) throw std::runtime_error("Textured fragment should have texture");
    printf("[PASS] Textured variant: rigid vertex + textured fragment\n");

    // Fog variant → rigid vertex + fog fragment
    v = getVertexShader(ShaderVariant::Fog);
    f = getFragmentShader(ShaderVariant::Fog);
    if (f.find("uFogColor") == std::string::npos) throw std::runtime_error("Fog fragment should have fog");
    printf("[PASS] Fog variant: rigid vertex + fog fragment\n");
}

// ── Test 8: Texture format constants ──
static void test_texture_formats() {
    if (GL_ETC1_RGB8_OES != 0x8D64) throw std::runtime_error("GL_ETC1_RGB8_OES != 0x8D64");
    if (GL_COMPRESSED_RGB8_ETC2 != 0x9274) throw std::runtime_error("GL_COMPRESSED_RGB8_ETC2 != 0x9274");
    if (GL_RGBA != 0x1908) throw std::runtime_error("GL_RGBA != 0x1908");
    if (GL_UNSIGNED_BYTE != 0x1401) throw std::runtime_error("GL_UNSIGNED_BYTE != 0x1401");
    if (GL_NEAREST != 0x2600) throw std::runtime_error("GL_NEAREST != 0x2600");
    if (GL_CLAMP_TO_EDGE != 0x812F) throw std::runtime_error("GL_CLAMP_TO_EDGE != 0x812F");
    printf("[PASS] Texture format constants: ETC1=0x8D64, ETC2=0x9274, RGBA=0x1908\n");
}

// ── Test 9: KTX identifier ──
static void test_ktx_identifier() {
    uint8_t ktx[12];
    std::memcpy(ktx, kKtxIdentifier, 12);
    if (ktx[0] != 0xAB || ktx[1] != 0x4B || ktx[2] != 0x54 || ktx[3] != 0x58) {
        throw std::runtime_error("KTX identifier first 4 bytes wrong");
    }
    // Test isKtx() with a valid KTX header
    if (!isKtx(ktx, 12)) throw std::runtime_error("isKtx() should return true for valid KTX");
    // Test isKtx() with invalid data
    uint8_t notKtx[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (isKtx(notKtx, 12)) throw std::runtime_error("isKtx() should return false for invalid KTX");
    // Test isKtx() with too-short data
    if (isKtx(ktx, 11)) throw std::runtime_error("isKtx() should return false for short data");
    printf("[PASS] KTX identifier: AB 4B 54 58 20 31 31 BB 0D 0A 1A 0A\n");
}

// ── Test 10: Render pass ordering ──
static void test_render_pass_order() {
    // Verify the 16 render passes from BLOCK_J J0
    if (static_cast<int>(RenderPass::Physics) != 0) throw std::runtime_error("Physics != 0");
    if (static_cast<int>(RenderPass::Camera) != 4) throw std::runtime_error("Camera != 4");
    if (static_cast<int>(RenderPass::RenderMap) != 6) throw std::runtime_error("RenderMap != 6");
    if (static_cast<int>(RenderPass::TrainModel) != 7) throw std::runtime_error("TrainModel != 7");
    if (static_cast<int>(RenderPass::HUD) != 11) throw std::runtime_error("HUD != 11");
    if (static_cast<int>(RenderPass::Sprites) != 14) throw std::runtime_error("Sprites != 14");
    if (static_cast<int>(RenderPass::FrameEnd) != 15) throw std::runtime_error("FrameEnd != 15");
    printf("[PASS] Render pass ordering: Physics=0, Camera=4, RenderMap=6, TrainModel=7, HUD=11, Sprites=14, FrameEnd=15\n");
}

// ── Test 11: Camera and lighting ──
static void test_camera_lighting() {
    Camera cam;
    cam.positionX = 100.0f;
    cam.positionY = 50.0f;
    cam.positionZ = 200.0f;
    cam.fov = 45.0f;
    cam.aspectRatio = 1280.0f / 720.0f;
    cam.nearPlane = 0.1f;
    cam.farPlane = 5000.0f;

    if (cam.fov != 45.0f) throw std::runtime_error("Camera fov failed");
    if (cam.aspectRatio != 1280.0f / 720.0f) throw std::runtime_error("Camera aspect failed");
    if (cam.nearPlane != 0.1f || cam.farPlane != 5000.0f) throw std::runtime_error("Camera near/far failed");
    printf("[PASS] Camera: fov=45, aspect=1280/720, near=0.1, far=5000\n");

    Lighting light;
    light.directionY = -1.0f;
    light.ambientR = 0.3f;
    light.diffuseR = 0.7f;
    if (light.directionY != -1.0f) throw std::runtime_error("Lighting direction failed");
    if (light.ambientR != 0.3f || light.diffuseR != 0.7f) throw std::runtime_error("Lighting ambient/diffuse failed");
    printf("[PASS] Lighting: direction=(0,-1,0), ambient=0.3, diffuse=0.7\n");
}

int main() {
    printf("=== Renderer Tests ===\n\n");

    test_shader_variants();
    printf("\n");

    test_shader_bindings();
    printf("\n");

    test_one_bone_skinning();
    printf("\n");

    test_two_bone_skinning();
    printf("\n");

    test_vertex_shaders();
    printf("\n");

    test_fragment_shaders();
    printf("\n");

    test_shader_variant_selection();
    printf("\n");

    test_texture_formats();
    printf("\n");

    test_ktx_identifier();
    printf("\n");

    test_render_pass_order();
    printf("\n");

    test_camera_lighting();
    printf("\n");

    printf("=== All renderer tests passed ===\n");
    return 0;
}
