// renderer.h — Rendering pipeline (clean-room reimplementation of Block J).
// Spec: BLOCK_J_RENDERING.md J0-J11, PORTING_SPEC.md §4.
// This is NEW code written against the spec, not decompiled C.
//
// BLOCK_J J0 documents the per-frame pass order (fully mapped):
//   physics → view → TaikouControl → RendMap → weather → 2D/UI
// The renderer does NOT need to reproduce the Aqualead draw-packet interpreter;
// it needs to reproduce the OUTPUT. The per-frame pass order is fully mapped,
// camera/projection is known, lighting is static, fog is dead code.

#pragma once
#include "../gamelogic/core_types.h"
#include "../platform/platform.h"
#include <cstdint>
#include <cstring>
#include <vector>
#include <functional>

namespace dgf {

// ── Per-frame pass order (BLOCK_J J0) ──
// The original GameTask frame executes these passes in order:
// 1. ttTrainGo (physics)
// 2. moveMap (position update)
// 3. procSReplay (short replay recording)
// 4. MainGameMapCheck (map area streaming/bank-switching)
// 5. GameViewProc (camera/view processing)
// 6. commonMapFunc (event check, TimeCtl, game SE, taikou, announce, gmOverCheck, manners)
// 7. RendMap (render map)
// 8. setMapTrain (train model render visibility)
// 9. procRilTrain (train model rendering)
// 10. DispFallRain (rain effect)
// 11. drawEffectAll (all effects)
// 12. LectDispCheck (lecture display)
// 13. procLecture (tutorial processing)
// 14. procGameSp (speedometer, notch/brake, G-sensor, navi, dist, score, life)
// 15. procDispConductor (conductor display)
// 16. procGradeStg (grade/stage processing)
// 17. DispStationInt (station interior display)
// 18. procWordMenu (word menu)
// 19. procSprMove/Attach/Shade (sprite systems)
// 20. ttDelayTask(1) (yield one frame)
//
// The clean-room renderer implements the render passes (7-11, 14-19) as direct GL calls
// rather than recording/replaying draw packets.

enum class RenderPass : int {
    Physics       = 0,  // ttTrainGo
    Position      = 1,  // moveMap
    Replay        = 2,  // procSReplay
    MapStreaming  = 3,  // MainGameMapCheck
    Camera        = 4,  // GameViewProc
    EventCheck    = 5,  // commonMapFunc
    RenderMap     = 6,  // RendMap
    TrainModel    = 7,  // setMapTrain + procRilTrain
    Weather       = 8,  // DispFallRain
    Effects       = 9,  // drawEffectAll
    Lecture       = 10, // LectDispCheck + procLecture
    HUD           = 11, // procGameSp + procDispConductor + procGradeStg
    Station       = 12, // DispStationInt
    WordMenu      = 13, // procWordMenu
    Sprites       = 14, // procSprMove/Attach/Shade
    FrameEnd      = 15, // ttDelayTask(1)
};

// ── Camera (BLOCK_J J1) ──
// Camera is set by setMapCamera and updated by GameViewProc.
// The original uses a fixed logical resolution of 1280×720.
struct Camera {
    float positionX = 0.0f;
    float positionY = 0.0f;
    float positionZ = 0.0f;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float targetZ = 0.0f;
    float upX = 0.0f;
    float upY = 1.0f;
    float upZ = 0.0f;
    float fov = 45.0f;       // field of view (degrees)
    float aspectRatio = 1280.0f / 720.0f;  // 16:9
    float nearPlane = 0.1f;
    float farPlane = 5000.0f;  // _RailDispLimit / _OkiDispLimit draw distance
    int viewType = 0;         // 0=camera, 1/3=viewtype 3, 2/4=viewtype 3
};

// ── Lighting (BLOCK_J J8) ──
// Static, session-constant. Light direction decoded; zero runtime writers.
struct Lighting {
    float directionX = 0.0f;
    float directionY = -1.0f;  // default: from above
    float directionZ = 0.0f;
    float ambientR = 0.3f;
    float ambientG = 0.3f;
    float ambientB = 0.3f;
    float diffuseR = 0.7f;
    float diffuseG = 0.7f;
    float diffuseB = 0.7f;
    // Fog is dead PS2 code (SetFog FA/FB never read; BLOCK_J J3)
    bool fogEnabled = false;
};

// ── Scenery / draw distance (BLOCK_J J4/J5) ──
// _RailDispLimit / _OkiDispLimit tables control draw distance.
// TaikouControl 3-gate despawn: gate 1 (distance), gate 2 (view), gate 3 (area).
struct SceneryConfig {
    float railDispLimit = 5000.0f;  // _RailDispLimit
    float okiDispLimit = 3000.0f;   // _OkiDispLimit
    int taikouGate1 = 0;  // distance gate
    int taikouGate2 = 0;  // view gate
    int taikouGate3 = 0;  // area gate
};

// ── Render state ──
struct RenderState {
    dgf::Camera camera;   // qualified: dgf::gfx::Camera (graphics/camera.h) is
                          // also in scope via game_view.h's using-directive
    Lighting lighting;
    SceneryConfig scenery;
    int frameCount = 0;
    bool renderMapEnabled = true;
    bool trainModelVisible = true;
    bool rainEffectActive = false;
    bool conductorDisplayActive = false;
};

// ── CPU bone palette (BLOCK_J J9) ──
// SetBoneMatrix (0x2f5f60) operates on 3x4 affine matrices.  The native
// inverse-bind and draw-state arrays use a 0x30-byte stride, so keep the
// representation explicit rather than silently treating it as a 4x4 matrix.
struct BoneAffineMatrix {
    float row[3][4] = {};
};

static_assert(sizeof(BoneAffineMatrix) == 0x30,
              "native bone palette entries are 3 rows x 4 floats");

// Compose one native draw-state palette entry from the stored inverse-bind
// matrix and the current transform.  UnitW=(0,0,0,1) is the implicit fourth
// row used by SetBoneMatrix; it contributes only to the translation column.
// SetOrigBoneMatrix supplies inverseBind by inverting the authored bind
// matrix, while SetTotalBoneCount owns the surrounding per-bone arrays.
inline BoneAffineMatrix composeBonePaletteEntry(
    const BoneAffineMatrix& inverseBind,
    const BoneAffineMatrix& transform) {
    BoneAffineMatrix result{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            result.row[r][c] =
                inverseBind.row[0][c] * transform.row[r][0] +
                inverseBind.row[1][c] * transform.row[r][1] +
                inverseBind.row[2][c] * transform.row[r][2] +
                (c == 3 ? transform.row[r][3] : 0.0f);
        }
    }
    return result;
}

struct BoneVertexVector {
    float value[4] = {};
};

// Scalar mirror of the recovered GLES2 one-bone shader.  The native shader
// computes three row dot products and preserves aPosition.w as p.w.
inline BoneVertexVector skinOneBonePosition(
    const BoneAffineMatrix& palette,
    const BoneVertexVector& position) {
    BoneVertexVector result{};
    for (int r = 0; r < 3; ++r) {
        result.value[r] =
            palette.row[r][0] * position.value[0] +
            palette.row[r][1] * position.value[1] +
            palette.row[r][2] * position.value[2] +
            palette.row[r][3] * position.value[3];
    }
    result.value[3] = position.value[3];
    return result;
}

// Scalar mirror of the recovered two-bone shader.  The native attribute uses
// one scalar weight for the first bone and (1-weight) for the second.
inline BoneVertexVector skinTwoBonePosition(
    const BoneAffineMatrix& firstPalette,
    const BoneAffineMatrix& secondPalette,
    const BoneVertexVector& position,
    float firstWeight) {
    const BoneVertexVector first = skinOneBonePosition(firstPalette, position);
    const BoneVertexVector second = skinOneBonePosition(secondPalette, position);
    BoneVertexVector result{};
    for (int i = 0; i < 4; ++i) {
        result.value[i] = first.value[i] * firstWeight +
                          second.value[i] * (1.0f - firstWeight);
    }
    return result;
}

// ── Per-frame render pipeline ──
// Executes the render passes in order. The non-render passes (physics, position, event check)
// are handled by the game loop (game_loop.h). This pipeline handles the render-specific passes.
inline void renderFrame(RenderState& state) {
    // Render passes 6-19 are handled by GLRenderer (gl_renderer.h) in the main loop.
    // GLRenderer::clear() clears the framebuffer; GLRenderer::renderHud() draws
    // the 2D HUD overlay (speed bar, notch/brake, life, distance, G-sensor text).
    // The 3D passes (RendMap, train model, weather, effects, sprites) require
    // asset loading (ALTX textures, ALMS meshes, ALSN sounds) which is handled
    // by the asset pipeline (asset_pipeline.h) and loaded at runtime.
    // This function increments the frame counter for render-state tracking.
    state.frameCount++;
}

// ── Shader system (BLOCK_J J3 — RESOLVED by RE) ──
// The GLES2 shader source IS recovered. `ALDefaultShaderImpGLES` owns embedded
// ALLZ-compressed vertex and fragment shader streams with 72 vertex and 48 fragment
// `main` variants covering: rigid, lit, textured, skinned (one-bone/two-bone),
// alpha, blend, and fog paths. The shader text is embedded in the binary, not a
// Data/-asset file. No embedded GLSL source strings exist in the binary as ASCII
// (confirmed twice with two techniques); shaders are precompiled or loaded from
// Data/ assets like everything else.
//
// Clean-room GLSL bone-skinning formulas (recovered from BLOCK_J J9):
//
// One-bone variant (aBoneIndex is vec2, only x used):
//   int b = int(aBoneIndex.x) * 3;
//   vec4 p;
//   p.x = dot(aPosition, uBoneMatrix[b + 0]);
//   p.y = dot(aPosition, uBoneMatrix[b + 1]);
//   p.z = dot(aPosition, uBoneMatrix[b + 2]);
//   p.w = aPosition.w;
//   gl_Position = uMVPMatrix * p;
//
// Two-bone variant:
//   vec4 p0 = skin(aPosition, int(aBoneIndex.x) * 3);
//   vec4 p1 = skin(aPosition, int(aBoneIndex.y) * 3);
//   vec4 p = p0 * aBoneWeight + p1 * (1.0 - aBoneWeight);
//   gl_Position = uMVPMatrix * p;
//
// Lit variants apply the same three-row dot products to aNormal.xyz, then normalize.
// The recovered source declares: uBoneMatrix[27*3], aBoneIndex as vec2, aBoneWeight
// as a scalar.
//
// Bone-palette composition (BLOCK_J J9, SetBoneMatrix 0x2f5f60):
//   palette[i].row[r] = bind_inverse[i].row[0] * T[r][0]
//                     + bind_inverse[i].row[1] * T[r][1]
//                     + bind_inverse[i].row[2] * T[r][2]
//                     + UnitW             * T[r][3]
// Three rows of four floats, 48 bytes per bone, affine composition on the CPU.
//
// Texture formats (BLOCK_J J3, BLOCK_G G6 — RESOLVED):
// - ETC1 compressed textures: GL_ETC1_RGB8_OES (0x8D64), via glCompressedTexImage2D
// - ETC2 upgrade path: GL_COMPRESSED_RGB8_ETC2 (0x9274) when HasEtc2 capability flag set
// - EC1A ("ETC1 + Alpha"): second ETC1-compressed texture carrying alpha mask
// - Palette textures: GPU-based lookup (ALPaletteImpGLES::UpdatePaletteTexture),
//   GL_RGBA/GL_UNSIGNED_BYTE, GL_NEAREST, GL_CLAMP_TO_EDGE, not CPU-expanded
// - KTX container: standard Khronos KTX v1, 12-byte identifier AB 4B 54 58 20 31 31 BB 0D 0A 1A 0A

// ── 2D sprite/UI draw (BLOCK_J J7) ──
// ALSpriteDrawGLES::Draw (0x389010) found: reads sprite texture/UV bounds via
// ALTextureImp::GetBounds/GetCenterX/GetCenterY, builds texture-space UV rect,
// feeds into ALVertexList::AddRect → same ExecPacketMain queue as 3D.
// The clean-room renders 2D sprites with standard GL quads and orthographic projection.

// ── Display offset + view-command release (0x1b7a05 setDispOffset /
//    0x1ee515 freeChangeData) ──
// setDispOffset mirrors the original's display-position offset write
// (WinSetDispOffset(x+0x14, y)); freeChangeData releases the outer-view
// buffer and clears the view-command/macro lists.
struct ViewChangeState {
    int dispOffsetX = 0;
    int dispOffsetY = 0;
    bool viewCommandListValid = false;
    bool viewMacroListValid = false;
};

inline void setDispOffset(ViewChangeState& s, int x, int y) {
    s.dispOffsetX = x + 0x14;
    s.dispOffsetY = y;
}

inline void freeChangeData(ViewChangeState& s) {
    s.viewCommandListValid = false;
    s.viewMacroListValid = false;
}

// ── ttDefaultScreen (0x567260) ──
// Module global containing screen configuration constants.
// Initial data (little-endian hex → float):
//   00 00 00 44 = 512.0f
//   00 00 80 3f = 1.0f
//   d7 a3 f0 3e ≈ 0.4714f
//   rest zeros (64 bytes total)
struct TTDefaultScreen {
    float field0;  // 512.0f
    float field4;  // 1.0f
    float field8;  // ~0.4714f
    uint8_t padding[0x40 - 0xC];  // zeros
};

// 0x567260 — set up during init, accessed via pointer
inline TTDefaultScreen ttDefaultScreen = {
    512.0f, 1.0f, [] { uint32_t bits = 0x3EF0A3D7; float f; static_assert(sizeof(f) == sizeof(bits)); std::memcpy(&f, &bits, 4); return f; }(), {}
};


}  // namespace dgf

