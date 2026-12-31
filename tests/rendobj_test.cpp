// tests/rendobj_test.cpp — the byte-exact contract for the __rendobj port
// (src/graphics/rendobj.h, impl__rendobj — the port of __rendobj @ 0x201478
// in Ghidra program `dgf`). Every seam + global-data seam is bound to a
// recording fixture; the checks pin, in the original's order:
//   * the cull gate (coord < 0 OR attr bit 29) and the [obj+0x118] early-out,
//   * the minimal early-out DALObjectCommand field set,
//   * the one-pass Pdb bit cascade (21 → 20 → 19 → 18): exact call order,
//     the datPtr args, the bit-clears in [obj+0] (and the ABSENCE of a
//     0x40000 clear),
//   * the PdbOffLight ×0.25 gate: (ConvTextureUse16 == 0) OR
//     ([getGameStatus()+0x354] == 1),
//   * the WinSetDBBaseColorRGBF plain vs ×([0xf4]·1/128)-scaled gate on
//     (flag & 0x80200000),
//   * the WinSetSpecularS gate on flag bit 17,
//   * the full DALObjectCommand wiring: the Decompose/IsEquals/Assign seam
//     order and args, the [0x11c]/[0x120]/[0x124] mode fields (and the
//     zeros+3 fallback), the 0x80300000 colour-mode branch, the 0x30000
//     uv-pair branch,
//   * the 9-arg rendPdbDirectWithAttr tuple (r0-r3, s0-s2, the re-read attr
//     and the coord stack words).
// NEGATIVE CONTROL: [obj+0x118]==0 and objCalcCoord<0 → NO DALObjectAdd /
// rendPdb / Pdb* calls at all (clean return); plus a fully-unbound run that
// must produce zero side effects.

#include "../src/graphics/rendobj.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;

static int g_fails = 0;
static int g_checks = 0;

static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("FAIL: %s\n", what);
    }
    return ok;
}

// ── The recording fixtures ─────────────────────────────────────────────────
struct Recorder {
    std::vector<std::string> events;
    int objCalcCalls = 0;
    int getGameStatusCalls = 0;
    std::vector<uint32_t> onTextureArgs, offTextureArgs, onLightArgs,
        offLightArgs;
    struct RGB {
        float r, g, b;
    };
    std::vector<RGB> baseColor;
    std::vector<float> specular;
    struct Decompose {
        float* scale;
        float* quat;
        const float* matrix;
    };
    std::vector<Decompose> decompose;
    struct IsEq {
        float a0, a1, a2;  // snapshot of *a (the command scale field)
        const float* b;
        float b0, b1, b2;  // snapshot of *b (the ALVector::One fixture)
        float eps;
        int32_t result;
    };
    std::vector<IsEq> isEquals;
    struct Assign {
        float* dst;
        const float* src;
        float s0, s1, s2, s3;
    };
    std::vector<Assign> assign;
    std::vector<gfx::DALObjectCommand> commands;
    struct Rend {
        uint32_t wg, pdb, dat;
        const float* world;
        float c3, uv0, uv1;
        uint32_t attr;
        int32_t coord;
    };
    std::vector<Rend> rend;
    uint32_t subObjCalls = 0;
    uint32_t winScreenCalls = 0;
    std::vector<uint32_t> winScreenArgs;
};
static Recorder g_r;

// The global-data fixtures.
static uint8_t g_ctu16 = 0;
static float g_one[3] = {1.0f, 1.0f, 1.0f};
static uint32_t g_status[0x358 / 4 + 1];  // ≥ 0x354 words of game status
static int32_t g_status354 = 0;

// The seam controls.
static int32_t g_coord = 0;
static int32_t g_isEqualsResult = 0;
static uint32_t g_subObjToken = 0x12345678;
static uint32_t g_screenToken = 0x40001000;

static void ev(const char* name) { g_r.events.push_back(name); }

// The fixtures.
static int32_t fx_objCalcCoord(gfx::TrainObjCtl&) {
    ++g_r.objCalcCalls;
    return g_coord;
}
static void fx_pdbOnTexture(uint32_t d) {
    ev("PdbOnTexture");
    g_r.onTextureArgs.push_back(d);
}
static void fx_pdbOffTexture(uint32_t d) {
    ev("PdbOffTexture");
    g_r.offTextureArgs.push_back(d);
}
static void fx_pdbOnLight(uint32_t d) {
    ev("PdbOnLight");
    g_r.onLightArgs.push_back(d);
}
static void fx_pdbOffLight(uint32_t d) {
    ev("PdbOffLight");
    g_r.offLightArgs.push_back(d);
}
static void* fx_getGameStatus() {
    ++g_r.getGameStatusCalls;
    g_status[0x354 / 4] = static_cast<uint32_t>(g_status354);
    return g_status;
}
static void fx_winSetBaseColor(float r, float g, float b) {
    ev("WinSetDBBaseColorRGBF");
    g_r.baseColor.push_back({r, g, b});
}
static void fx_winSetSpecular(float s) {
    ev("WinSetSpecularS");
    g_r.specular.push_back(s);
}
static void fx_decompose(float* scale, float* quat, const float* matrix) {
    ev("Decompose");
    g_r.decompose.push_back({scale, quat, matrix});
    scale[0] = 2.0f;
    scale[1] = 3.0f;
    scale[2] = 4.0f;  // the known scale → the command's scale field
    quat[0] = 0.1f;
    quat[1] = 0.2f;
    quat[2] = 0.3f;
    quat[3] = 0.9f;
}
static int32_t fx_isEquals(const float* a, const float* b, float eps) {
    ev("IsEquals");
    g_r.isEquals.push_back({a[0], a[1], a[2], b, b[0], b[1], b[2], eps,
                            g_isEqualsResult});
    return g_isEqualsResult;
}
static void fx_assign(float* dst, const float* src) {
    ev("Assign");
    g_r.assign.push_back({dst, src, src[0], src[1], src[2], src[3]});
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
}
static void fx_dalObjectAdd(const gfx::DALObjectCommand* c) {
    ev("DALObjectAdd");
    g_r.commands.push_back(*c);
}
static void fx_rendPdb(uint32_t wg, uint32_t pdb, uint32_t dat,
                       const float* world, float c3, float uv0, float uv1,
                       uint32_t attr, int32_t coord) {
    ev("rendPdb");
    g_r.rend.push_back({wg, pdb, dat, world, c3, uv0, uv1, attr, coord});
}
static uint32_t fx_subObjSlot(const gfx::TrainObjCtl&) {
    ++g_r.subObjCalls;
    return g_subObjToken;
}
static uint32_t fx_winScreenPtr(uint32_t wg) {
    ++g_r.winScreenCalls;
    g_r.winScreenArgs.push_back(wg);
    return g_screenToken;
}

static void bindAll() {
    namespace ro = rendobj_detail;
    ro::s_objCalcCoord = fx_objCalcCoord;
    ro::s_pdbOnTexture = fx_pdbOnTexture;
    ro::s_pdbOffTexture = fx_pdbOffTexture;
    ro::s_pdbOnLight = fx_pdbOnLight;
    ro::s_pdbOffLight = fx_pdbOffLight;
    ro::s_getGameStatus = fx_getGameStatus;
    ro::s_winSetDBBaseColorRGBF = fx_winSetBaseColor;
    ro::s_winSetSpecularS = fx_winSetSpecular;
    ro::s_matrixDecompose = fx_decompose;
    ro::s_vectorIsEquals = fx_isEquals;
    ro::s_quatAssign = fx_assign;
    ro::s_dalObjectAdd = fx_dalObjectAdd;
    ro::s_rendPdbDirectWithAttr = fx_rendPdb;
    ro::s_winScreenPtr = fx_winScreenPtr;
    ro::s_subObjSlot = fx_subObjSlot;
    ro::p_convTextureUse16 = &g_ctu16;
    ro::p_alVectorOne = g_one;
}

static void unbindAll() {
    namespace ro = rendobj_detail;
    ro::s_objCalcCoord = nullptr;
    ro::s_pdbOnTexture = nullptr;
    ro::s_pdbOffTexture = nullptr;
    ro::s_pdbOnLight = nullptr;
    ro::s_pdbOffLight = nullptr;
    ro::s_getGameStatus = nullptr;
    ro::s_winSetDBBaseColorRGBF = nullptr;
    ro::s_winSetSpecularS = nullptr;
    ro::s_matrixDecompose = nullptr;
    ro::s_vectorIsEquals = nullptr;
    ro::s_quatAssign = nullptr;
    ro::s_dalObjectAdd = nullptr;
    ro::s_rendPdbDirectWithAttr = nullptr;
    ro::s_winScreenPtr = nullptr;
    ro::s_subObjSlot = nullptr;
    ro::p_convTextureUse16 = nullptr;
    ro::p_alVectorOne = nullptr;
}

static void reset(int32_t coord, uint8_t ctu, int32_t st354) {
    g_r = Recorder();
    g_coord = coord;
    g_ctu16 = ctu;
    g_status354 = st354;
    g_isEqualsResult = 0;
    g_subObjToken = 0x12345678;
    g_screenToken = 0x40001000;
    std::memset(g_status, 0, sizeof(g_status));
    bindAll();
}

static gfx::TrainObjCtl makeObj() {
    gfx::TrainObjCtl o{};
    o.hWinGroup = 0x00040000;
    o.modelPtr = 0x00050000;
    o.datPtr = 0x00060000;
    o.worldMatrix[0] = 1.0f;
    o.worldMatrix[1] = 0.0f;
    o.worldMatrix[2] = 0.0f;
    o.worldMatrix[3] = 11.0f;  // posX
    o.worldMatrix[4] = 0.0f;
    o.worldMatrix[5] = 1.0f;
    o.worldMatrix[6] = 0.0f;
    o.worldMatrix[7] = 12.0f;  // posY
    o.worldMatrix[8] = 0.0f;
    o.worldMatrix[9] = 0.0f;
    o.worldMatrix[10] = 1.0f;
    o.worldMatrix[11] = 13.0f;  // posZ
    o.color[0] = 0.5f;
    o.color[1] = 0.25f;
    o.color[2] = 0.125f;
    o.color[3] = 0.75f;
    o.uvOffset[0] = 0.5f;
    o.uvOffset[1] = -0.25f;
    o.subHandle = 0x00070000;
    o.objectId = 0x00080000;
    o.light = 2.5f;
    o.modeIndex = 9;
    return o;
}

static bool evSeq(const std::vector<std::string>& want) {
    if (g_r.events.size() != want.size()) return false;
    for (size_t i = 0; i < want.size(); ++i)
        if (g_r.events[i] != want[i]) return false;
    return true;
}

// (a) The early-out path: objCalcCoord < 0 and [obj+0x118] != 0 → the
// minimal DALObjectCommand + DALObjectAdd, then return (NO rendPdb).
static void test_earlyOutMinimal() {
    reset(-1, 0, 0);
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0;
    impl__rendobj(o);
    Check(g_r.objCalcCalls == 1, "earlyOut: objCalcCoord called once");
    Check(evSeq({"DALObjectAdd"}), "earlyOut: exactly one event (DALObjectAdd)");
    Check(g_r.commands.size() == 1, "earlyOut: one command emitted");
    if (g_r.commands.size() == 1) {
        const gfx::DALObjectCommand& c = g_r.commands[0];
        Check(c.objectId == 0, "earlyOut: minimal objectId == 0");
        Check(c.subObjPtr == g_subObjToken, "earlyOut: minimal subObjPtr == token");
        Check(c.visible == 0, "earlyOut: minimal visible == 0");
        Check(c.texFlag == 0, "earlyOut: minimal texFlag == 0");
        Check(c.active == 0, "earlyOut: minimal active == 0");
        Check(c.flag58 == 0, "earlyOut: minimal flag58 == 0");
        Check(c.light == 0.0f, "earlyOut: minimal light == 0");
        Check(c.modeIndex == 3, "earlyOut: minimal modeIndex == 3");
        Check(c._reserved0x10 == 0 && c._reserved0x20 == 0 &&
                  c._reserved0x5C == 0,
              "earlyOut: unwritten words stay zero");
    }
    Check(g_r.rend.empty(), "earlyOut: no rendPdb");
    Check(g_r.onTextureArgs.empty() && g_r.offTextureArgs.empty() &&
              g_r.onLightArgs.empty() && g_r.offLightArgs.empty(),
          "earlyOut: no Pdb* side effects");
    Check(g_r.baseColor.empty() && g_r.specular.empty(),
          "earlyOut: no WinSet* calls");

    // (a2) The same early-out via the attr bit 29 gate (coord in bounds).
    reset(0, 0, 0);
    o = makeObj();
    o.flags = 0x20000000u;
    impl__rendobj(o);
    Check(evSeq({"DALObjectAdd"}), "earlyOut(bit29): minimal command via bit 29");
    Check(g_r.commands.size() == 1 && g_r.commands[0].modeIndex == 3,
          "earlyOut(bit29): modeIndex == 3");
    Check(g_r.rend.empty(), "earlyOut(bit29): no rendPdb");
}

// (b) NEGATIVE CONTROL: [obj+0x118]==0 and objCalcCoord < 0 → clean return:
// NO DALObjectAdd / rendPdb / Pdb* / WinSet* calls at all.
static void test_earlyReturnNegative() {
    reset(-1, 0, 0);
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0;
    o.subHandle = 0;
    impl__rendobj(o);
    Check(g_r.objCalcCalls == 1, "negReturn: objCalcCoord still called once");
    Check(g_r.events.empty(), "negReturn: ZERO events (clean return)");
    Check(g_r.commands.empty() && g_r.rend.empty(),
          "negReturn: no DALObjectAdd / rendPdb");
    Check(g_r.onTextureArgs.empty() && g_r.offTextureArgs.empty() &&
              g_r.onLightArgs.empty() && g_r.offLightArgs.empty(),
          "negReturn: no Pdb* calls");

    // The bit-29 variant of the same clean return.
    reset(3, 0, 0);
    o = makeObj();
    o.flags = 0x20000000u;
    o.subHandle = 0;
    impl__rendobj(o);
    Check(g_r.events.empty(), "negReturn(bit29): ZERO events");
}

// (c) The full path with attr bits 21+20+19+18+17 set: the exact Pdb order,
// the bit-clears, the ×0.25 (ctu==0), the plain base colour, the specular,
// the full command, and the 9-arg rendPdb tuple.
static void test_fullPath() {
    reset(7, 0, 0);  // coord in bounds, ConvTextureUse16 == 0
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0x3E0000u;  // bits 21,20,19,18,17
    impl__rendobj(o);

    // The seam-call order (the disasm order).
    Check(evSeq({"PdbOnTexture", "PdbOffTexture", "PdbOnLight", "PdbOffLight",
                 "WinSetDBBaseColorRGBF", "WinSetSpecularS", "Decompose",
                 "IsEquals", "Assign", "DALObjectAdd", "rendPdb"}),
          "full: exact seam order");

    // The Pdb args: [obj+0xd8] for all four.
    Check(g_r.onTextureArgs.size() == 1 && g_r.onTextureArgs[0] == 0x00060000u,
          "full: PdbOnTexture([0xd8])");
    Check(g_r.offTextureArgs.size() == 1 && g_r.offTextureArgs[0] == 0x00060000u,
          "full: PdbOffTexture([0xd8])");
    Check(g_r.onLightArgs.size() == 1 && g_r.onLightArgs[0] == 0x00060000u,
          "full: PdbOnLight([0xd8])");
    Check(g_r.offLightArgs.size() == 1 && g_r.offLightArgs[0] == 0x00060000u,
          "full: PdbOffLight([0xd8])");

    // The bit-clears: 21/20/19 cleared; 18 (0x40000) and 17 (0x20000) kept.
    Check(o.flags == 0x60000u,
          "full: flags == attr & ~0x380000 (bit 18 NOT cleared)");

    // The ×0.25 write-back (ctu == 0 → applies; RGB only).
    Check(o.color[0] == 0.125f && o.color[1] == 0.0625f &&
              o.color[2] == 0.03125f && o.color[3] == 0.75f,
          "full: color[0..2] *= 0.25 (color[3] untouched)");

    // The plain base colour (0x60000 & 0x80200000 == 0) with the
    // post-×0.25 values.
    Check(g_r.baseColor.size() == 1 && g_r.baseColor[0].r == 0.125f &&
              g_r.baseColor[0].g == 0.0625f && g_r.baseColor[0].b == 0.03125f,
          "full: WinSetDBBaseColorRGBF (post-×0.25 RGB)");

    // The specular (bit 17): [obj+0x110].
    Check(g_r.specular.size() == 1 && g_r.specular[0] == 0.5f,
          "full: WinSetSpecularS([0x110])");

    // ctu == 0 → the ×0.25 gate does NOT consult getGameStatus.
    Check(g_r.getGameStatusCalls == 0,
          "full: getGameStatus not called (ctu==0)");

    // The full command.
    Check(g_r.commands.size() == 1, "full: one command emitted");
    if (g_r.commands.size() == 1) {
        const gfx::DALObjectCommand& c = g_r.commands[0];
        Check(c.objectId == 0x00080000u, "full: objectId == [0x11c]");
        Check(c.light == 2.5f, "full: light == [0x120]");
        Check(c.modeIndex == 9, "full: modeIndex == [0x124]");
        Check(c.subObjPtr == g_subObjToken, "full: subObjPtr == token");
        Check(c.posX == 11.0f && c.posY == 12.0f && c.posZ == 13.0f,
              "full: pos == matrix[3]/[7]/[11]");
        Check(c.scaleX == 2.0f && c.scaleY == 3.0f && c.scaleZ == 4.0f,
              "full: scale field == Decompose out");
        Check(c.quatX == 0.1f && c.quatY == 0.2f && c.quatZ == 0.3f &&
                  c.quatW == 0.9f,
              "full: quat field == Assign'd Decompose quat");
        Check(c.color0 == 0.125f / 128.0f && c.color1 == 0.0625f / 128.0f &&
                  c.color2 == 0.03125f / 128.0f && c.color3 == 0.75f / 128.0f,
              "full: color0..3 == post-×0.25 color * 1/128");
        Check(c.visible == 1 && c.texFlag == 1 && c.active == 0,
              "full: visible/texFlag/active == 1/1/0");
        Check(c.flag58 == 1, "full: flag58 == 1 (IsEquals returned 0)");
        Check(c.screenPtr == g_screenToken, "full: screenPtr == token");
        Check(c.drawPrio == 0.0f && c.flag50 == 0 && c.useScale == 1,
              "full: colour-mode A (flag & 0x80300000 == 0)");
        Check(c.uvOffsetX == 0.5f && c.uvOffsetY == -0.25f,
              "full: uv pair == [0x110]/[0x114] (flag 0x60000 & 0x30000 != 0)");
    }

    // The Decompose/IsEquals/Assign arg checks.
    Check(g_r.decompose.size() == 1 && g_r.decompose[0].matrix == o.worldMatrix,
          "full: Decompose matrix arg == obj+0x80");
    Check(g_r.isEquals.size() == 1 && g_r.isEquals[0].a0 == 2.0f &&
              g_r.isEquals[0].a1 == 3.0f && g_r.isEquals[0].a2 == 4.0f,
          "full: IsEquals a-arg is the command scale field");
    Check(g_r.isEquals[0].b == g_one && g_r.isEquals[0].b0 == 1.0f &&
              g_r.isEquals[0].b1 == 1.0f && g_r.isEquals[0].b2 == 1.0f,
          "full: IsEquals b-arg is the ALVector::One fixture");
    Check(g_r.isEquals[0].eps == 0.0001f, "full: IsEquals eps == 0.0001f");
    Check(g_r.assign.size() == 1 && g_r.assign[0].s0 == 0.1f &&
              g_r.assign[0].s3 == 0.9f,
          "full: Assign src is the Decompose quat");

    // The 9-arg rendPdb tuple (r0-r3, s0-s2, the re-read attr, coord).
    Check(g_r.rend.size() == 1, "full: exactly one rendPdb");
    if (g_r.rend.size() == 1) {
        const Recorder::Rend& r = g_r.rend[0];
        Check(r.wg == 0x00040000u, "rend: r0 == [0x4]");
        Check(r.pdb == 0x00050000u, "rend: r1 == [0xd4]");
        Check(r.dat == 0x00060000u, "rend: r2 == [0xd8]");
        Check(r.world == o.worldMatrix, "rend: r3 == obj+0x80");
        Check(r.c3 == 0.75f, "rend: s0 == [0xf4]");
        Check(r.uv0 == 0.5f, "rend: s1 == [0x110]");
        Check(r.uv1 == -0.25f, "rend: s2 == [0x114]");
        Check(r.attr == 0x60000u,
              "rend: [sp+0] == the post-cascade re-read attr");
        Check(r.coord == 7, "rend: [sp+4] == the objCalcCoord result");
    }
    Check(g_r.winScreenCalls == 1 && g_r.winScreenArgs[0] == 0x00040000u,
          "full: winScreenPtr([0x4])");
    Check(g_r.subObjCalls == 1, "full: subObjSlot called once");
}

// (d) The (attr & 0x80300000) colour-mode B branch and the (attr & 0x30000)
// uv-pair branch, with the scaled base-colour path (bit 31 set).
static void test_colourModeBAndUVPair() {
    reset(0, 1, 1);  // ctu != 0, status354 == 1 (irrelevant: bit 18 not set)
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0x80330000u;  // bits 31,21,20 + the 0x30000 uv gate
    impl__rendobj(o);

    // The cascade: bit 21 then 20 fire and clear; 19/18 do not.
    Check(evSeq({"PdbOnTexture", "PdbOffTexture", "WinSetDBBaseColorRGBF",
                 "WinSetSpecularS", "Decompose", "IsEquals", "Assign",
                 "DALObjectAdd", "rendPdb"}),
          "modeB: seam order (no bit 19/18 Pdb; bit 17 → specular)");
    Check(o.flags == 0x80030000u, "modeB: flags == 0x80330000 & ~0x300000");
    Check(g_r.getGameStatusCalls == 0,
          "modeB: getGameStatus only in the bit-18 branch");
    Check(o.color[0] == 0.5f && o.color[1] == 0.25f && o.color[2] == 0.125f,
          "modeB: no ×0.25 (bit 18 not set)");

    // The scaled base colour: s = [0xf4] * 1/128; args = s * [0xe8..0xf0].
    const float sc = 0.75f * 0.0078125f;  // 0.005859375
    Check(g_r.baseColor.size() == 1 && g_r.baseColor[0].r == sc * 0.5f &&
              g_r.baseColor[0].g == sc * 0.25f &&
              g_r.baseColor[0].b == sc * 0.125f,
          "modeB: scaled base colour (s*color)");
    // The specular (bit 17 survives the cascade): [obj+0x110].
    Check(g_r.specular.size() == 1 && g_r.specular[0] == 0.5f,
          "modeB: WinSetSpecularS([0x110])");

    Check(g_r.commands.size() == 1, "modeB: one command");
    if (g_r.commands.size() == 1) {
        const gfx::DALObjectCommand& c = g_r.commands[0];
        Check(c.drawPrio == -1.0f && c.flag50 == 1 && c.useScale == 0,
              "modeB: colour-mode B (flag & 0x80300000 != 0)");
        Check(c.uvOffsetX == 0.5f && c.uvOffsetY == -0.25f,
              "modeB: uv pair == [0x110]/[0x114] (flag & 0x30000 != 0)");
        Check(c.color0 == 0.5f / 128.0f && c.color3 == 0.75f / 128.0f,
              "modeB: command colour == color * 1/128 (unmodified)");
    }
    Check(g_r.rend.size() == 1 && g_r.rend[0].attr == 0x80030000u,
          "modeB: rendPdb attr == the post-cascade re-read");
}

// (e) The PdbOffLight ×0.25 gate polarity — four sub-cases. Each also
// exercises the [0x118]==0 && [0x11c]==0 branch: NO full command (rendPdb
// only).
static void test_offLightQuarterGate() {
    struct Case {
        uint8_t ctu;
        int32_t st354;
        bool expectMul;
        int expectStatusCalls;
        const char* name;
    };
    const Case cases[] = {
        {0, 0, true, 0, "ctu==0"},       // fall through → ×0.25
        {1, 1, true, 1, "ctu!=0,st==1"},  // beq → ×0.25
        {1, 0, false, 1, "ctu!=0,st==0"}, // plain load
        {1, 2, false, 1, "ctu!=0,st==2"}, // plain load
    };
    for (const Case& k : cases) {
        reset(0, k.ctu, k.st354);
        gfx::TrainObjCtl o = makeObj();
        o.flags = 0x40000u;  // bit 18 only
        o.subHandle = 0;     // [0x118] == 0
        o.objectId = 0;      // [0x11c] == 0
        impl__rendobj(o);

        Check(evSeq({"PdbOffLight", "WinSetDBBaseColorRGBF", "rendPdb"}),
              (std::string(k.name) + ": seam order (no command)").c_str());
        Check(g_r.commands.empty(),
              (std::string(k.name) +
               ": no full command ([0x118]==0 && [0x11c]==0)")
                  .c_str());
        Check(g_r.getGameStatusCalls == k.expectStatusCalls,
              (std::string(k.name) + ": getGameStatus call count").c_str());
        if (k.expectMul) {
            Check(o.color[0] == 0.125f && o.color[1] == 0.0625f &&
                      o.color[2] == 0.03125f,
                  (std::string(k.name) + ": color *= 0.25").c_str());
        } else {
            Check(o.color[0] == 0.5f && o.color[1] == 0.25f &&
                      o.color[2] == 0.125f,
                  (std::string(k.name) + ": color untouched").c_str());
        }
        // The base colour uses the (post-gate) values; plain path (0x40000
        // & 0x80200000 == 0).
        Check(g_r.baseColor.size() == 1 &&
                  g_r.baseColor[0].r == (k.expectMul ? 0.125f : 0.5f) &&
                  g_r.baseColor[0].g == (k.expectMul ? 0.0625f : 0.25f) &&
                  g_r.baseColor[0].b == (k.expectMul ? 0.03125f : 0.125f),
              (std::string(k.name) + ": base colour").c_str());
        // The 0x40000 bit is NEVER cleared → the rendPdb attr keeps it.
        Check(g_r.rend.size() == 1 && g_r.rend[0].attr == 0x40000u &&
                  g_r.rend[0].coord == 0,
              (std::string(k.name) + ": rendPdb attr keeps bit 18").c_str());
    }
}

// (f) The fallback full command: [0x118]==0 but [0x11c]!=0 → the full
// command is still emitted (mode fields from the object), no sub-object
// slot call.
static void test_fallbackFullCmd() {
    reset(0, 0, 0);
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0;
    o.subHandle = 0;
    o.objectId = 5;
    o.light = 2.5f;
    o.modeIndex = 9;
    impl__rendobj(o);
    Check(evSeq({"WinSetDBBaseColorRGBF", "Decompose", "IsEquals", "Assign",
                 "DALObjectAdd", "rendPdb"}),
          "fallback: seam order (no Pdb cascade)");
    Check(g_r.subObjCalls == 1,
          "fallback: subObjSlot called once (path B merges at 0x20151e)");
    Check(g_r.commands.size() == 1, "fallback: one command");
    if (g_r.commands.size() == 1) {
        const gfx::DALObjectCommand& c = g_r.commands[0];
        Check(c.objectId == 5, "fallback: objectId == [0x11c]");
        Check(c.light == 2.5f, "fallback: light == [0x120]");
        Check(c.modeIndex == 9, "fallback: modeIndex == [0x124]");
        Check(c.subObjPtr == g_subObjToken,
              "fallback: subObjPtr == token (path B also stores &obj[0x118] at 0x201546)");
        Check(c.visible == 1 && c.texFlag == 1,
              "fallback: visible/texFlag == 1");
    }
    Check(g_r.rend.size() == 1, "fallback: rendPdb still runs");
}

// (g) The null-guard sanity: with every seam UNBOUND, a non-culled object
// with no attr bits and no mode fields must run to completion with ZERO
// observable side effects (every seam skipped, no crash).
static void test_unboundNullGuards() {
    unbindAll();
    gfx::TrainObjCtl o = makeObj();
    o.flags = 0;
    o.subHandle = 0;
    o.objectId = 0;
    impl__rendobj(o);  // must not touch any unbound seam
    Check(true, "unbound: impl__rendobj completed with all seams unbound");
    bindAll();  // restore for any later case
}

int main() {
    test_earlyOutMinimal();
    test_earlyReturnNegative();
    test_fullPath();
    test_colourModeBAndUVPair();
    test_offLightQuarterGate();
    test_fallbackFullCmd();
    test_unboundNullGuards();
    std::printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
