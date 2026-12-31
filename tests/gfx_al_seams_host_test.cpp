// gfx_al_seams_host_test.cpp — the LIVE host seam implementations
// (src/graphics/al_seams_host.h): each seam exercised against known inputs
// and asserted against the original's observable behaviour (the 32-bit
// engine's semantics the port preserves), then the ported DALModel*
// functions run end-to-end on host-built objects: build -> draw -> retain ->
// GC.
//
// The seams are the real host definitions (not the byte-exact test's
// recording stand-ins); the assertions here are the behavioural contract the
// host render relies on.

#include "../src/graphics/al_seams_host.h"

#include <cstdio>
#include <stdexcept>

using namespace dgf;
using namespace dgf::gfx::al;
// The dgf::gfx (non-al) names the test drives:
using dgf::gfx::DALModelAdd;
using dgf::gfx::DALModelDrawStart;
using dgf::gfx::DALModelExecCommand;
using dgf::gfx::DALModelGetLast;
using dgf::gfx::DALModelCommand;
using dgf::gfx::VFuncO;
using dgf::gfx::g_modelMap;
using dgf::gfx::g_useModelMap;
using dgf::gfx::g_modelDestroyList;
using dgf::gfx::modelCommandCount;
using dgf::gfx::g_one;

static bool feq(const float* a, const float* b, int n) {
    for (int i = 0; i < n; i++)
        if (a[i] != b[i]) return false;
    return true;
}
// The lazy-init screen for test_screen (a vtable[0] that resolves the ID).
static uint32_t lazyScreenCalls = 0;
static void lazyScreenInit(Screen* s) { ++lazyScreenCalls; s->id = 42; }


// ── 1. SetScreen / GetScreen (0x251ee4 / 0x251ec4) ─────────────────────────
static void test_screen() {
    hostReset();
    // null safety (the port's guard; the original assumes the holder exists)
    if (ALNode_GetScreen(nullptr) != 0)
        throw std::runtime_error("GetScreen(nullptr) != 0");
    ALNode bare{};
    if (ALNode_GetScreen(&bare) != 0)
        throw std::runtime_error("GetScreen(no imp) != 0");
    // a real node, no screen attached yet
    HostModelNode* n = hostCreateNode(1);
    if (ALNode_GetScreen(&n->node) != 0)
        throw std::runtime_error("GetScreen(no holder) != 0");
    // a screen with an ID
    Screen scr;
    scr.vtable = hostScreenVT();
    scr.id = 7;
    ALNode_SetScreen(&n->node, &scr);
    if (ALNode_GetScreen(&n->node) != 7)
        throw std::runtime_error("GetScreen != 7 after SetScreen");
    // the lazy-init path: ID 0 + a vtable[0] that resolves the ID
    static void* lazyVT[128] = {};
    if (lazyVT[0] == nullptr)
        lazyVT[0] = reinterpret_cast<void*>(&lazyScreenInit);
    Screen scr2;
    scr2.vtable = lazyVT;
    scr2.id = 0;
    lazyScreenCalls = 0;
    ALNode_SetScreen(&n->node, &scr2);
    if (ALNode_GetScreen(&n->node) != 42)
        throw std::runtime_error("lazy init did not resolve the ID");
    if (lazyScreenCalls != 1)
        throw std::runtime_error("lazy init call count != 1");
    if (ALNode_GetScreen(&n->node) != 42)
        throw std::runtime_error("second GetScreen != 42");
    if (lazyScreenCalls != 1)
        throw std::runtime_error("lazy init re-ran for a non-zero ID");
    std::printf("[PASS] SetScreen/GetScreen: id + lazy init\n");
}

// ── 2. GetBaseDrawPrio (0x256cc8): the 4 depth-range branches ──────────────
static void test_basedrawprio() {
    hostReset();
    HostModelNode* n = hostCreateNode(1);
    auto& s = n->state;
    // default (all zero): idx=0, a=b=0 -> idx <= a+b -> base = 0
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0)
        throw std::runtime_error("default base != 0");
    // branch 1 (near): idx < a-b
    s.depthNear = 0x2000;
    s.depthBase = 0x5000;
    s.depthA = 0x1000;
    s.depthB = 0x200;
    s.prioIdx = 0x010;  // idx = 0x100 < 0xE00 (a-b)
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0x2000)
        throw std::runtime_error("branch 1 (near) failed");
    // branch 2 (base - b): a-b <= idx < a
    s.depthA = 0x2000;
    s.depthB = 0x100;
    s.prioIdx = 0x1F8;  // idx = 0x1F80: 0x1F00 <= 0x1F80 < 0x2000
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0x4F00)
        throw std::runtime_error("branch 2 (base-b) failed");
    // branch 3 (base): a <= idx <= a+b
    s.depthA = 0x1000;
    s.depthB = 0x200;
    s.prioIdx = 0x100;  // idx = 0x1000: 0x1000 <= 0x1000 <= 0x1200
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0x5000)
        throw std::runtime_error("branch 3 (base) failed");
    // branch 4 (round): idx > a+b, r = 0xFF000 - (a+b) positive
    s.depthA = 0x100;
    s.depthB = 0x100;
    s.prioIdx = 0x030;  // idx = 0x300 > 0x200 (a+b)
    // sum = 0x200, r = 0xFEE00 -> 0x200 + (0xFEE00 >> 1) = 0x200 + 0x7F700
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0x7F900)
        throw std::runtime_error("branch 4 (round, r >= 0) failed");
    // branch 4 with r negative (a+b > 0xFF000): the original's unsigned sign
    // extract + arithmetic shift (verified @0x256cf0)
    s.depthA = 0xFF800;
    s.depthB = 0x100;
    s.prioIdx = 0xFFA0;  // idx = 0xFFA00 > 0xFF900 (a+b)
    // sum = 0xFF900, r = 0xFF000 - 0xFF900 = -0x900 -> (r + 1) s>> 1 = -0x480
    if (ALNodeImp_GetBaseDrawPrio(&n->imp) != 0xFF480)
        throw std::runtime_error("branch 4 (round, r < 0) failed");
    // unknown node -> 0
    if (ALNodeImp_GetBaseDrawPrio(nullptr) != 0)
        throw std::runtime_error("unknown node base != 0");
    std::printf("[PASS] GetBaseDrawPrio: all 4 branches + negative-r rounding\n");
}

// ── 3. SetQuat (0x2554bc): quat store + the shared flag byte ───────────────
static void test_setquat() {
    hostReset();
    HostModelNode* n = hostCreateNode(1);
    const float q[4] = {0.1f, 0.2f, 0.3f, 0.9f};
    ALNodeImp_SetQuat(&n->imp, q);
    // the quat is stored
    if (!feq(n->state.quat, q, 4))
        throw std::runtime_error("SetQuat did not store the quat");
    // first call: bit 1 of the flag byte was clear -> Invalidate ran
    if (!n->state.transformDirty)
        throw std::runtime_error("first SetQuat did not Invalidate");
    // flags |= 0x22 (bits 1|5) on the SAME byte ExecCommand writes (0x21)
    if (n->imp.vec->flags != 0x22)
        throw std::runtime_error("flag byte != 0x22 after first SetQuat");
    // the linked vec: (0 & 0xbf) | 0x40
    if (n->imp.vec->linked->flags != 0x40)
        throw std::runtime_error("linked flags != 0x40");
    // second call: bit 1 now set -> no new Invalidate
    n->state.transformDirty = false;
    const float q2[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    ALNodeImp_SetQuat(&n->imp, q2);
    if (n->state.transformDirty)
        throw std::runtime_error("second SetQuat re-invalidated");
    if (n->imp.vec->flags != 0x22)
        throw std::runtime_error("flag byte changed on the second SetQuat");
    if (!feq(n->state.quat, q2, 4))
        throw std::runtime_error("second SetQuat did not store the quat");
    // null safety
    ALNodeImp_SetQuat(nullptr, q);
    ALNodeImp_SetQuat(&n->imp, nullptr);
    std::printf("[PASS] SetQuat: quat store + shared flag byte + linked flags\n");
}

// ── 4. SetScale / SetScaleF (0x252cd0 / 0x252ae8) + GetScale (slot 15) ─────
static void test_scale() {
    hostReset();
    HostModelNode* n = hostCreateNode(1);
    const float sc[3] = {2.0f, 3.0f, 4.0f};
    ALNodeImp_SetScale(&n->imp, sc);
    // GetScale through the vec vtable (slot 0x3c/4 = 15) reads the scale back
    float* cur = VFuncO<float* (*)(ALVector*)>(n->imp.vec->vtable, 0x3c / 4)(n->imp.vec);
    if (!feq(cur, sc, 3))
        throw std::runtime_error("GetScale != SetScale value");
    ALNodeImp_SetScaleF(&n->imp, 5.0f);
    const float sc2[3] = {5.0f, 5.0f, 5.0f};
    if (!feq(cur, sc2, 3))
        throw std::runtime_error("GetScale != SetScaleF value");
    // null safety
    ALNodeImp_SetScale(nullptr, sc);
    ALNodeImp_SetScaleF(nullptr, 1.0f);
    ALNodeImp_SetScale(&n->imp, nullptr);
    std::printf("[PASS] SetScale/SetScaleF + GetScale readback\n");
}

// ── 5. IsEquals (0x281c88): strict per-component equality ──────────────────
static void test_isequals() {
    hostReset();
    const float a[3] = {1.0f, 2.0f, 3.0f};
    const float b[3] = {1.0f, 2.0f, 3.0f};
    const float c[3] = {1.0f, 2.0f, 3.5f};
    const float d[3] = {1.5f, 2.0f, 3.0f};
    const float one[3] = {1.0f, 1.0f, 1.0f};
    if (ALVectorImp_IsEquals(a, b) != 1)
        throw std::runtime_error("IsEquals(equal) != 1");
    if (ALVectorImp_IsEquals(a, c) != 0)
        throw std::runtime_error("IsEquals(diff last) != 0");
    if (ALVectorImp_IsEquals(a, d) != 0)
        throw std::runtime_error("IsEquals(diff first) != 0");
    // the ExecCommand's comparison against the process g_one
    if (ALVectorImp_IsEquals(one, g_one) != 1)
        throw std::runtime_error("IsEquals(one, g_one) != 1");
    if (ALVectorImp_IsEquals(a, g_one) != 0)
        throw std::runtime_error("IsEquals(a, g_one) != 0");
    std::printf("[PASS] IsEquals: strict per-component\n");
}

// ── 6. GetMeshMaterial (0x32d2cc): the u-th material of the model ──────────
static void test_getmeshmaterial() {
    hostReset();
    HostBlueprint bp;
    bp.meshCount = 2;
    bp.materialCount = 3;
    hostRegisterModel(0x100, bp);
    HostModelNode* n = hostCreateNode(0x100);
    ALModelImp* model = &n->def->model;
    for (int u = 0; u < 3; u++)
        if (ALModelImp_GetMeshMaterial(model, u) != &n->def->mats[u])
            throw std::runtime_error("GetMeshMaterial wrong index");
    std::printf("[PASS] GetMeshMaterial: matArray indexing\n");
}

// ── 7. GetTexture (0x2a6650): direct T0 + the holder lazy init ─────────────
static void test_gettexture() {
    hostReset();
    HostTexture* tex6 = hostRegisterTexture(6);
    HostBlueprint bp;
    bp.meshCount = 1;
    bp.materialCount = 2;
    bp.matTexID = {0, 6};  // mat0 unbound; mat1 bound to texture 6
    hostRegisterModel(0x200, bp);
    HostModelNode* n = hostCreateNode(0x200);
    ALMaterial* m0 = &n->def->mats[0];
    ALMaterial* m1 = &n->def->mats[1];
    // mat1: holder currentTex null -> lazy init resolves the bound texID
    if (ALMaterial_GetTexture(m1, 0) != &tex6->t0)
        throw std::runtime_error("GetTexture lazy init did not resolve the bound texID");
    // now the direct T0 path (the holder holds the texture)
    if (ALMaterial_GetTexture(m1, 0) != &tex6->t0)
        throw std::runtime_error("GetTexture direct T0 failed");
    // mat0: unbound (texID 0) -> the lazy init leaves it null
    if (ALMaterial_GetTexture(m0, 0) != nullptr)
        throw std::runtime_error("GetTexture on an unbound material != null");
    std::printf("[PASS] GetTexture: direct T0 + lazy init + unbound\n");
}

// ── 8. SetTexture (0x2a666c): the imp extraction + the virtual setter ──────
static void test_settexture() {
    hostReset();
    HostTexture* tex5 = hostRegisterTexture(5, true);
    HostBlueprint bp;
    bp.meshCount = 1;
    bp.materialCount = 1;
    bp.matTexID = {0};
    hostRegisterModel(0x300, bp);
    HostModelNode* n = hostCreateNode(0x300);
    ALMaterial* m = &n->def->mats[0];
    ALMaterial_SetTexture(m, &tex5->t0);
    // imp = tex->imp, passed to the virtual setter (mat->vtable[12])
    if (n->def->matState[0].currentImp != &tex5->imp)
        throw std::runtime_error("SetTexture did not extract the imp");
    // the material's slot-0 holder now holds the T0 (GetTexture reads it back)
    if (n->def->matHolders[0].currentTex != &tex5->t0)
        throw std::runtime_error("SetTexture did not set the holder T0");
    if (ALMaterial_GetTexture(m, 0) != &tex5->t0)
        throw std::runtime_error("GetTexture did not read back SetTexture");
    // a null texture -> a null imp
    ALMaterial_SetTexture(m, nullptr);
    if (n->def->matState[0].currentImp != nullptr)
        throw std::runtime_error("SetTexture(null) did not null the imp");
    std::printf("[PASS] SetTexture: imp extraction + holder T0\n");
}

// ── 9. IsUseAlpha (0x29a5b4): bit 6 of the imp's flag byte ─────────────────
static void test_isusealpha() {
    hostReset();
    HostTexture* ta = hostRegisterTexture(11, true);
    HostTexture* tn = hostRegisterTexture(12, false);
    if (ta->imp.IsUseAlpha() != 1)
        throw std::runtime_error("IsUseAlpha(alpha) != 1");
    if (tn->imp.IsUseAlpha() != 0)
        throw std::runtime_error("IsUseAlpha(no alpha) != 0");
    std::printf("[PASS] IsUseAlpha: bit 6\n");
}

// ── 10. CreateTry (0x29a130): the registry lookup + the not-ready result ───
static void test_createtry() {
    hostReset();
    HostTexture* tex9 = hostRegisterTexture(9);
    // a registered texture returns its ready result (texture = the T0)
    TexResult* r = ALTextureImp_CreateTry(9);
    if (r->texture != &tex9->t0)
        throw std::runtime_error("CreateTry(registered) != the T0");
    // repeated calls return the same (stable) result object
    if (ALTextureImp_CreateTry(9) != r)
        throw std::runtime_error("CreateTry is not stable");
    // an unknown ID -> a not-ready result (texture null); the lazy load
    // (result vtable[0]) is a host no-op (no archive stream in the host)
    TexResult* r2 = ALTextureImp_CreateTry(123);
    if (r2->texture != nullptr)
        throw std::runtime_error("CreateTry(unknown) is ready");
    VFuncO<void (*)(TexResult*)>(r2->vtable, 0)(r2);
    if (r2->texture != nullptr)
        throw std::runtime_error("lazy load made an unknown texture ready");
    std::printf("[PASS] CreateTry: registry lookup + not-ready result\n");
}

// ── 11. AssembleTry (0x2a9414) + Destroy (0x24a374) ────────────────────────
static void test_assembletry_destroy() {
    hostReset();
    HostBlueprint bp;
    bp.meshCount = 2;
    bp.materialCount = 1;
    bp.matTexID = {0};
    hostRegisterModel(0x400, bp);
    // AssembleTry: a fresh node instance per call (the reuse is
    // DALModelDraw's job)
    Loadable* la = ALAssemble_AssembleTry(0, 0x400, false);
    if (la->node == nullptr)
        throw std::runtime_error("AssembleTry node == null");
    ALNode* A = static_cast<ALNode*>(la->node);
    ALNodeImp* impA = A->imp;  // captured before the destroy (A goes away)
    HostModelNode* nA = hostNodeOfImp(impA);
    if (nA == nullptr || nA->meshCount != 2)
        throw std::runtime_error("AssembleTry node not registered");
    HostModelDef* defA = nA->def;
    // Destroy recycles the node (the host removes it from the node list)
    ALUpdaterImp_Destroy(impA);
    if (hostNodeCount(0x400) != 0)
        throw std::runtime_error("Destroy did not recycle the node");
    if (hostNodeOfImp(impA) != nullptr)
        throw std::runtime_error("Destroy left the reverse map entry");
    // a second AssembleTry -> a working instance sharing the model def
    // (the original's pool may hand back the same recycled instance —
    // validity + shared def are the contract, not pointer inequality)
    Loadable* lb = ALAssemble_AssembleTry(0, 0x400, false);
    ALNode* B = static_cast<ALNode*>(lb->node);
    HostModelNode* nB = hostNodeOfImp(B->imp);
    if (nB == nullptr || nB->meshCount != 2)
        throw std::runtime_error("second AssembleTry not registered");
    if (nB->def != defA)
        throw std::runtime_error("AssembleTry did not share the model def");
    std::printf("[PASS] AssembleTry/Destroy: instances + shared def + recycle\n");
}

// ── 12. End-to-end DAL pipeline: build -> draw -> retain -> GC ─────────────
static void test_dal_pipeline() {
    hostReset();
    // The port's process-global defaults apply: g_nodeType (0x2020444d)
    // matches the blueprint's materialTag; g_convTextureUse16 == 0 -> the
    // colour path is the plain SetBaseColor (no light multiplication).
    HostTexture* tex5 = hostRegisterTexture(5, true);
    HostTexture* tex6 = hostRegisterTexture(6, false);
    HostBlueprint bp;
    bp.meshCount = 2;
    bp.materialCount = 2;
    bp.matTexID = {5, 6};
    hostRegisterModel(0x440140, bp);

    // ── Frame 1: build + draw (colour / position / quat) ───────────────────
    DALModelCommand c1{};
    c1.modelDataPtr = 0x440140;
    c1.posX = 1.0f; c1.posY = 2.0f; c1.posZ = 3.0f;
    c1.quatX = 0.1f; c1.quatY = 0.2f; c1.quatZ = 0.3f; c1.quatW = 0.9f;
    c1.colorR = 0.5f; c1.colorG = 0.6f; c1.colorB = 0.7f; c1.colorA = 0.8f;
    DALModelAdd(c1);
    DALModelDrawStart();
    DALModelExecCommand();

    const size_t me = g_modelMap.find(0x440140);
    if (me == ModelMapPool::NOTFOUND || g_modelMap.at(me).nodes.size() != 1)
        throw std::runtime_error("frame1: model not retained with 1 node");
    ALNode* node = g_modelMap.at(me).nodes[0];
    HostModelNode* n = hostNodeOfImp(node->imp);
    if (n == nullptr)
        throw std::runtime_error("frame1: host node not registered");
    if (!n->state.visible)
        throw std::runtime_error("frame1: ShowHide(1) did not run");
    const float col[4] = {0.5f, 0.6f, 0.7f, 0.8f};
    if (!feq(n->state.baseColor, col, 4))
        throw std::runtime_error("frame1: base colour not set");
    const float pos[3] = {1.0f, 2.0f, 3.0f};
    if (!feq(n->imp.vec->data, pos, 3))
        throw std::runtime_error("frame1: position not stored");
    const float quat[4] = {0.1f, 0.2f, 0.3f, 0.9f};
    if (!feq(n->state.quat, quat, 4))
        throw std::runtime_error("frame1: quat not stored");
    // the flag byte: the position path (0x21) + SetQuat (0x22) share it
    if (n->imp.vec->flags != 0x23)
        throw std::runtime_error("frame1: flag byte != 0x23");
    if (n->imp.vec->linked->flags != 0x40)
        throw std::runtime_error("frame1: linked flags != 0x40");
    if (!n->state.transformDirty)
        throw std::runtime_error("frame1: the Invalidate calls did not run");
    if (n->state.modelTexImp != nullptr)
        throw std::runtime_error("frame1: model texture set without a texID");
    // DALModelInit ran: mat0 (tex 5, alpha) -> texMode 1 + blend 0x80;
    // mat1 (tex 6, no alpha) -> texMode 0; both SetModeIndex(2)
    HostModelDef& def = hostModelDef(0x440140);
    if (def.matState[0].texMode != 1 || def.matState[0].blend != 0x80)
        throw std::runtime_error("frame1: mat0 texMode/blend wrong");
    if (def.matState[1].texMode != 0 || def.matState[1].blend != 0)
        throw std::runtime_error("frame1: mat1 texMode/blend wrong");
    if (def.matState[0].modeIndex != 2 || def.matState[1].modeIndex != 2)
        throw std::runtime_error("frame1: SetModeIndex(2) did not run");
    if (def.matHolders[0].currentTex != &tex5->t0 ||
        def.matHolders[1].currentTex != &tex6->t0)
        throw std::runtime_error("frame1: DALModelInit did not bind the textures");
    // the last-model store + the refcount + the consumed queue
    if (DALModelGetLast() != reinterpret_cast<uintptr_t>(node))
        throw std::runtime_error("frame1: DALModelGetLast != the drawn node");
    const size_t ue = g_useModelMap.find(0x440140);
    if (ue == UseModelMapPool::NOTFOUND || g_useModelMap.at(ue).refCount != 1)
        throw std::runtime_error("frame1: refCount != 1");
    if (modelCommandCount() != 0)
        throw std::runtime_error("frame1: the command queue was not consumed");
    std::printf("[PASS] DAL frame 1: build + draw (colour/pos/quat/flags)\n");

    // ── Frame 2: reuse + the flag4C material gate + the texID path ─────────
    DALModelCommand c2{};
    c2.modelDataPtr = 0x440140;
    c2.posX = 4.0f; c2.posY = 5.0f; c2.posZ = 6.0f;
    c2.quatX = 0.0f; c2.quatY = 0.0f; c2.quatZ = 0.0f; c2.quatW = 1.0f;
    c2.colorR = 1.0f; c2.colorG = 1.0f; c2.colorB = 1.0f; c2.colorA = 1.0f;
    c2.flag4C = 1;
    c2.flag48 = 5;
    DALModelAdd(c2);
    DALModelDrawStart();
    DALModelExecCommand();

    if (g_modelMap.at(me).nodes[0] != node)
        throw std::runtime_error("frame2: the node was not reused");
    // white == g_white -> no SetBaseColor (the base colour is unchanged)
    if (!feq(n->state.baseColor, col, 4))
        throw std::runtime_error("frame2: the unchanged colour was re-set");
    // flag52 == 0 and the current scale == g_one -> no SetScaleF
    const float one3[3] = {1.0f, 1.0f, 1.0f};
    if (!feq(n->state.scale, one3, 3))
        throw std::runtime_error("frame2: the scale was changed");
    const float pos2[3] = {4.0f, 5.0f, 6.0f};
    if (!feq(n->imp.vec->data, pos2, 3))
        throw std::runtime_error("frame2: the position was not updated");
    if (n->imp.vec->flags != 0x23)
        throw std::runtime_error("frame2: the flag byte regressed");
    // the flag4C gate (1 != the stored 0): InvalidateMaterial + the modeWord
    // top nibble + SetMode(flag4C != 1 = 0)
    if (!n->state.matInvalid)
        throw std::runtime_error("frame2: InvalidateMaterial did not run");
    if (def.mats[0].modeWord != 0x10000000u || def.mats[1].modeWord != 0x10000000u)
        throw std::runtime_error("frame2: the modeWord top nibble was not set");
    if (def.matState[0].mode != 0 || def.matState[1].mode != 0)
        throw std::runtime_error("frame2: SetMode(0) did not run");
    // draw-prio: the zero depth range -> base 0; flag4C == 1 -> base - 0x1000
    if (n->state.drawPrio != -0x1000)
        throw std::runtime_error("frame2: drawPrio != base - 0x1000");
    // the texID path: model SetTexture + per-material SetTexture + the
    // alpha check (tex 5 uses alpha -> texMode 1 + blend 0x80 on both)
    if (n->state.modelTexImp != &tex5->imp)
        throw std::runtime_error("frame2: the model texture was not set");
    if (def.matState[0].currentImp != &tex5->imp ||
        def.matState[1].currentImp != &tex5->imp)
        throw std::runtime_error("frame2: the material textures were not set");
    if (def.matHolders[0].currentTex != &tex5->t0 ||
        def.matHolders[1].currentTex != &tex5->t0)
        throw std::runtime_error("frame2: the material holders were not updated");
    if (def.matState[0].texMode != 1 || def.matState[0].blend != 0x80 ||
        def.matState[1].texMode != 1 || def.matState[1].blend != 0x80)
        throw std::runtime_error("frame2: the alpha texMode/blend were not set");
    if (!tex5->finalized)
        throw std::runtime_error("frame2: the texture finalize did not run");
    std::printf("[PASS] DAL frame 2: reuse + flag4C gate + texID path\n");

    // ── Frame 3: retention (refcount 1 -> nothing marked) ──────────────────
    DALModelDrawStart();
    DALModelExecCommand();
    if (g_modelMap.at(me).nodes.size() != 1)
        throw std::runtime_error("frame3: the retained node was destroyed");
    if (g_useModelMap.at(g_useModelMap.find(0x440140)).refCount != 0)
        throw std::runtime_error("frame3: the refcount was not zeroed");
    std::printf("[PASS] DAL frame 3: retention (no GC)\n");

    // ── Frame 4: GC (refcount 0 -> marked -> destroyed -> model removed) ───
    DALModelDrawStart();
    if (g_modelDestroyList.size() != 2 ||
        g_modelDestroyList[0] != 0x440140 || g_modelDestroyList[1] != 0)
        throw std::runtime_error("frame4: wrong destroy list");
    DALModelExecCommand();
    if (g_modelMap.find(0x440140) != ModelMapPool::NOTFOUND)
        throw std::runtime_error("frame4: the model was not removed");
    if (g_useModelMap.find(0x440140) != UseModelMapPool::NOTFOUND)
        throw std::runtime_error("frame4: the use-map entry was not removed");
    if (hostNodeCount(0x440140) != 0)
        throw std::runtime_error("frame4: the host node list was not emptied");
    std::printf("[PASS] DAL frame 4: GC (destroy + model removal)\n");
}

int main() {
    test_screen();
    test_basedrawprio();
    test_setquat();
    test_scale();
    test_isequals();
    test_getmeshmaterial();
    test_gettexture();
    test_settexture();
    test_isusealpha();
    test_createtry();
    test_assembletry_destroy();
    test_dal_pipeline();
    std::printf("All gfx_al_seams_host_test passed.\n");
    return 0;
}
