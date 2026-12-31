// gfx_object_exec_test.cpp — byte-exact test for the DALObjectExecCommand
// consumer (src/graphics/object_exec.h).
//
// The seams (object_exec.h) are defined here as RECORDING fixtures: each vtable
// call and static function appends a token to a global log. The test pushes
// crafted DALObjectCommand entries, runs DALObjectExecCommand(), and asserts the
// exact sequence of operations — the byte-exact contract (control flow + the
// sequence of operations and their arguments) the port must preserve.
//
// The scene-graph objects are built with the port's 64-bit layout structs
// (NodeImpl, VecObj, MatState, ALModel, ALModelImp, MeshList, MeshInner,
// Loadable, ALMaterialExec) so the field mapping is exercised end-to-end.

#include "../src/graphics/object_exec.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dgf::gfx;

// ── The recording log ───────────────────────────────────────────────────────
static std::vector<std::string> g_log;
static void rec(const char* s) { g_log.push_back(s); }
static void resetLog() { g_log.clear(); }

// Store a function pointer in a `void*` vtable slot (VFuncO reads it back).
template <typename Fn>
static void* asVoid(Fn fn) { return reinterpret_cast<void*>(fn); }

// ── The scene-graph test objects ────────────────────────────────────────────
// The slot: a host `void*` holding the NodeHandle* (N). resolveCmdSlot returns
// &g_slot; the test sets g_slot = &g_handle (or 0) before running the consumer.
static NodeHandle g_handle;     // the node handle (N)
static NodeImpl   g_node;       // the NodeImpl (N->nodeimpl)
static VecObj   g_vec;        // vecObj (position/scale)
static MatState   g_matstate;   // matState
static MatStateS  g_mats;       // the state word (matState->S)
static UpdaterCtx g_ctx;        // the updater ctx (nodeimpl->ctx)
static void*      g_slot = nullptr;  // the host slot (holds &g_handle or 0)

// Model / mesh objects (for GetModel / GetFirstModel / the mesh walks).
static ALModel    g_model;
static ALModelImp g_modelimp;
static MeshList   g_list;
static MeshInner  g_inner;
static Loadable   g_loadable;     // AssembleTry result (content = node handle)
static Loadable   g_loadable2;    // GetFirstModel result (content = model)
static ALMaterialExec g_material;
static float      g_texture[8] = {0};  // a dummy texture (tex+4 = tex impl)
static float      g_uvcur[2]   = {0, 0};
static float      g_scale[3]   = {1, 1, 1};
static int        g_modelCount = 0;
static int        g_meshCount  = 0;
static uint32_t   g_modelTagRet = 0x2020444du;  // sentinel by default
static int        g_isEqualsRet = 1;            // scale == One by default
static int        g_alphaRet    = 0;            // IsUseAlpha by default

// ── Vtable fixture functions (each records its call) ────────────────────────
// NodeImpl vtable slots (from object_exec.h's table):
//   16 Attach  69 GetModelCount  71 GetFirstModel  74 GetModel
//   80 ShowHide  101 SetDrawPrio  107 SetBaseColor  111 SetObjFlag0
//   112 SetUseScale  118 InvalidateMaterial  122 SetUVOffset  123 GetUVOffset
static void      nodeAttach(NodeImpl*, uint32_t)        { rec("Attach"); }
static int32_t   nodeGetModelCount(NodeImpl*)           { rec("GetModelCount"); return g_modelCount; }
static Loadable* nodeGetFirstModel(NodeImpl*, uint32_t) { rec("GetFirstModel"); return &g_loadable2; }
static Loadable* nodeGetModel(NodeImpl*, int32_t)       { rec("GetModel"); return &g_loadable2; }
static void      nodeShowHide(NodeImpl*, int32_t v)     { rec(v ? "ShowHide(1)" : "ShowHide(0)"); }
static void      nodeSetDrawPrio(NodeImpl*, int32_t*)   { rec("SetDrawPrio"); }
static void      nodeSetBaseColor(NodeImpl*, const float*) { rec("SetBaseColor"); }
static void      nodeSetObjFlag0(NodeImpl*, int32_t)    { rec("SetObjFlag0"); }
static void      nodeSetUseScale(NodeImpl*, uint8_t)    { rec("SetUseScale"); }
static void      nodeInvalidateMaterial(NodeImpl*)      { rec("InvalidateMaterial"); }
static void      nodeSetUVOffset(NodeImpl*, const float*, int32_t) { rec("SetUVOffset"); }
static float*    nodeGetUVOffset(NodeImpl*)             { rec("GetUVOffset"); return g_uvcur; }
// VecObj vtable (Invalidate slot 4, GetScale slot 15).
static void      vecInvalidate(VecObj*)               { rec("VecInvalidate"); }
static float*    vecGetScale(VecObj*)                 { rec("GetScale"); return g_scale; }
// ALModel vtable (GetMaterialTag slot 11).
static uint32_t  modelGetMaterialTag(ALModel*)          { rec("GetMaterialTag"); return g_modelTagRet; }
// Loadable vtable (Load slot 0).
static void      loadableLoad(Loadable* h)              { rec("Load"); if (h == &g_loadable) h->content = &g_handle; else h->content = &g_model; }
// MeshInner vtable (GetMeshCount slot 15).
static int32_t   innerGetMeshCount(MeshInner*)          { rec("GetMeshCount"); return g_meshCount; }
// ALMaterialExec vtable (Begin 3, End 4, SetTexMode 18, SetBlend 19, SetModeIndex 26).
static void      matBegin(ALMaterialExec*)                  { rec("MatBegin"); }
static void      matEnd(ALMaterialExec*)                    { rec("MatEnd"); }
static void      matSetTexMode(ALMaterialExec*, int32_t v)  { rec(v ? "SetTexMode(1)" : "SetTexMode(0)"); }
static void      matSetBlend(ALMaterialExec*, int32_t)      { rec("SetBlend"); }
static void      matSetModeIndex(ALMaterialExec*, int32_t)  { rec("SetModeIndex"); }
// MeshList vtable (UpdateLight slot 34).
static void      listUpdateLight(MeshList*)             { rec("UpdateLight"); }

// ── Build the vtables (arrays of function pointers) ─────────────────────────
#define VTABLE_SIZE 128
static void* g_nodeVtbl[VTABLE_SIZE];
static void* g_vecVtbl[VTABLE_SIZE];
static void* g_modelVtbl[VTABLE_SIZE];
static void* g_loadableVtbl[VTABLE_SIZE];
static void* g_innerVtbl[VTABLE_SIZE];
static void* g_materialVtbl[VTABLE_SIZE];
static void* g_listVtbl[VTABLE_SIZE];

static void buildVtables() {
    std::memset(g_nodeVtbl, 0, sizeof g_nodeVtbl);
    std::memset(g_vecVtbl, 0, sizeof g_vecVtbl);
    std::memset(g_modelVtbl, 0, sizeof g_modelVtbl);
    std::memset(g_loadableVtbl, 0, sizeof g_loadableVtbl);
    std::memset(g_innerVtbl, 0, sizeof g_innerVtbl);
    std::memset(g_materialVtbl, 0, sizeof g_materialVtbl);
    std::memset(g_listVtbl, 0, sizeof g_listVtbl);
    g_nodeVtbl[16]  = asVoid(nodeAttach);
    g_nodeVtbl[69]  = asVoid(nodeGetModelCount);
    g_nodeVtbl[71]  = asVoid(nodeGetFirstModel);
    g_nodeVtbl[74]  = asVoid(nodeGetModel);
    g_nodeVtbl[80]  = asVoid(nodeShowHide);
    g_nodeVtbl[101] = asVoid(nodeSetDrawPrio);
    g_nodeVtbl[107] = asVoid(nodeSetBaseColor);
    g_nodeVtbl[111] = asVoid(nodeSetObjFlag0);
    g_nodeVtbl[112] = asVoid(nodeSetUseScale);
    g_nodeVtbl[118] = asVoid(nodeInvalidateMaterial);
    g_nodeVtbl[122] = asVoid(nodeSetUVOffset);
    g_nodeVtbl[123] = asVoid(nodeGetUVOffset);
    g_vecVtbl[4]    = asVoid(vecInvalidate);
    g_vecVtbl[15]   = asVoid(vecGetScale);
    g_modelVtbl[11] = asVoid(modelGetMaterialTag);
    g_loadableVtbl[0] = asVoid(loadableLoad);
    g_innerVtbl[15]   = asVoid(innerGetMeshCount);
    g_materialVtbl[3]  = asVoid(matBegin);
    g_materialVtbl[4]  = asVoid(matEnd);
    g_materialVtbl[18] = asVoid(matSetTexMode);
    g_materialVtbl[19] = asVoid(matSetBlend);
    g_materialVtbl[26] = asVoid(matSetModeIndex);
    g_listVtbl[34]     = asVoid(listUpdateLight);
}

// ── The seam definitions (recording fixtures) — in dgf::gfx to match the
//    declarations in object_exec.h. ──────────────────────────────────────────
namespace dgf { namespace gfx {
inline void** resolveCmdSlot(uint32_t) { rec("resolveSlot"); return &g_slot; }
inline Loadable* seamAssembleTry(int, uint32_t, int) { rec("AssembleTry"); return &g_loadable; }
inline ALMaterialExec* seamGetMeshMaterial(const void*, int) { rec("GetMeshMaterial"); return &g_material; }
inline void* seamGetTexture(ALMaterialExec**, int) { rec("GetTexture"); return &g_texture; }
inline int seamIsUseAlpha(const void*) { rec("IsUseAlpha"); return g_alphaRet; }
inline void seamSetScale(NodeImpl*, const float*) { rec("SetScale"); }
inline void seamSetScaleF(NodeImpl*, float) { rec("SetScaleF"); }
inline void seamSetQuat(NodeImpl*, const float*) { rec("SetQuat"); }
inline void seamVecAssign(float* dst, const float* src) { rec("VecAssign"); std::memcpy(dst, src, sizeof(float) * 3); }
inline int seamVecIsEquals(const void*, const void*) { rec("IsEquals"); return g_isEqualsRet; }
inline void seamGetBaseDrawPrio(NodeImpl*, int32_t* out) { rec("GetBaseDrawPrio"); *out = 100; }
inline void seamSetScreen(const void*, void*) { rec("SetScreen"); }
inline void seamDestroy(NodeImpl*) { rec("Destroy"); }
inline void seamMatSetUVOffset(ALMaterialExec*, const float*, int) { rec("MatSetUVOffset"); }
}}  // namespace dgf::gfx

// ── Scene-graph setup (reset to a known state before each test) ─────────────
static void setupScene() {
    g_handle.nodeimpl = &g_node;
    g_node.vtable     = g_nodeVtbl;
    g_node.id         = 0;
    g_node.ctx        = &g_ctx;
    g_node.vec        = &g_vec;
    g_node.matState   = &g_matstate;
    g_vec.vtable      = g_vecVtbl;
    g_vec.data[0]     = g_vec.data[1] = g_vec.data[2] = 0;
    g_vec.linked      = nullptr;
    g_vec.flags       = 0;
    g_matstate.flag16 = 0;
    g_matstate.S      = &g_mats;
    g_mats.w          = 0;
    g_mats.flags      = 0;
    g_mats.customColor = nullptr;
    g_ctx.quiescent   = 1;  // quiescent (no Destroy)
    g_slot            = &g_handle;  // the slot holds the node handle (or 0)
    g_model.vtable    = g_modelVtbl;
    g_model.sub       = &g_modelimp;
    g_modelimp.meshList = &g_list;
    g_list.vtable     = g_listVtbl;
    g_list.flag16     = 0;
    g_list.inner      = &g_inner;
    g_inner.vtable    = g_innerVtbl;
    g_loadable.vtable = g_loadableVtbl;
    g_loadable.content = &g_handle;   // AssembleTry → node handle (not 0, no Load)
    g_loadable2.vtable = g_loadableVtbl;
    g_loadable2.content = &g_model;   // GetFirstModel → model (not 0, no Load)
    g_material.vtable = g_materialVtbl;
    g_material.modeWord = 0;
    g_uvcur[0] = g_uvcur[1] = 0;
    g_scale[0] = g_scale[1] = g_scale[2] = 1;
    g_modelCount = 0;
    g_meshCount  = 0;
    g_modelTagRet = 0x2020444du;
    g_isEqualsRet = 1;
    g_alphaRet    = 0;
}

// ── A helper: push one command and run the consumer ─────────────────────────
static void runCmd(const DALObjectCommand& c) {
    resetLog();
    auto& list = objectCommandList();
    list.clear();
    list.push_back(c);
    dgf::gfx::DALObjectExecCommand();
    if (!list.empty())
        throw std::runtime_error("consumer did not clear the list");
}
static void expect(const std::vector<std::string>& want, const char* name) {
    if (g_log != want) {
        std::fprintf(stderr, "[FAIL] %s\n  want: ", name);
        for (auto& s : want) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n  got:  ");
        for (auto& s : g_log) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n");
        throw std::runtime_error(name);
    }
    std::printf("[PASS] %s\n", name);
}

// ── Test 1: REMOVE (active != 0) → Destroy + *slot=0 + continue ─────────────
static void test_remove() {
    buildVtables();
    setupScene();
    g_ctx.quiescent = 0;  // not quiescent → Destroy is allowed
    DALObjectCommand c{};
    c.active    = 1;
    c.subObjPtr = 0x100;
    runCmd(c);
    expect({"resolveSlot", "Destroy"}, "remove: active=1 → Destroy + clear");
    if (g_slot != nullptr) throw std::runtime_error("remove: slot not cleared");
}

// ── Test 2: HIDE (objectId!=0, id match, texFlag!=0, visible=0) → ShowHide(0)
// PROCESS: resolveSlot, id==objectId → COMMON_GATE: texFlag!=0 → COMMON:
// visible==0 → HIDE: resolveSlot, ShowHide(0).
static void test_hide() {
    buildVtables();
    setupScene();
    g_node.id = 42;  // match the command's objectId
    DALObjectCommand c{};
    c.objectId  = 42;
    c.visible   = 0;
    c.texFlag   = 1;
    c.subObjPtr = 0x100;
    runCmd(c);
    expect({"resolveSlot", "resolveSlot", "ShowHide(0)"},
           "hide: visible=0 → ShowHide(0)");
}

// ── Test 3: SHOW (visible=1, flag58=1, S->w bit15=0, flag50=0, colour+uv
// unchanged) → ShowHide(1) + SetScale + VecAssign + VecInvalidate + SetQuat +
// SetUseScale + GetUVOffset(UV) + GetUVOffset(UVY).
static void test_show() {
    buildVtables();
    setupScene();
    g_node.id = 42;
    g_mats.w  = 0;  // bit15=0 (no DRAWPRIO), >>28=0 (no InvalidateMaterial)
    DALObjectCommand c{};
    c.objectId  = 42;
    c.visible   = 1;
    c.texFlag   = 1;
    c.flag58    = 1;
    c.flag50    = 0;
    c.color0 = c.color1 = c.color2 = c.color3 = 1.0f;  // == g_white (no change)
    c.uvOffsetX = c.uvOffsetY = 0;                      // uv==0 (no change)
    c.subObjPtr = 0x100;
    runCmd(c);
    expect({"resolveSlot", "resolveSlot", "ShowHide(1)", "SetScale",
            "VecAssign", "VecInvalidate", "SetQuat", "SetUseScale",
            "GetUVOffset", "GetUVOffset"},
           "show: visible=1 → ShowHide(1)+SetScale+Assign+Invalidate+Quat+UseScale+UV");
}

// ── Test 4: INSERT (objectId!=0, *slot==0, objectId in range, screenPtr=0,
// texFlag=0, modeIndex=3) → AssembleTry + resolveSlot + Attach + SetObjFlag0,
// then COMMON_GATE (texFlag==0 → tail).
static void test_insert() {
    buildVtables();
    setupScene();
    g_slot = nullptr;  // *slot == 0 → PROCESS goes to INSERT
    DALObjectCommand c{};
    c.objectId  = 0x530040;  // in [0x530030, 0x5300a0] → SetObjFlag0
    c.subObjPtr = 0x100;
    c.screenPtr = 0;
    c.texFlag   = 0;
    c.modeIndex = 3;          // → COMMON_GATE (not MODE)
    runCmd(c);
    expect({"resolveSlot", "AssembleTry", "resolveSlot", "Attach", "SetObjFlag0"},
           "insert: slot=0 → AssembleTry+Attach+SetObjFlag0");
    if (g_slot != &g_handle) throw std::runtime_error("insert: slot not set to N");
}
// ── Test 5: DRAWPRIO (S->w bit15 set) → GetBaseDrawPrio + SetDrawPrio(&prio)
// + SetScreen + SetUseScale.  The raw 0x19a8cc stores `prio` at sp+0x28 and
// 0x19a8d0 calls SetDrawPrio(nodeimpl, &prio) — by pointer.
static void test_drawprio() {
    buildVtables();
    setupScene();
    g_node.id = 42;
    g_mats.w  = 0x8000;  // bit15 set → DRAWPRIO
    DALObjectCommand c{};
    c.objectId  = 42;
    c.visible   = 1;
    c.texFlag   = 1;
    c.flag58    = 1;
    c.drawPrio  = 1.0f;
    c.screenPtr = 0x1234;
    c.flag50    = 0;
    c.color0 = c.color1 = c.color2 = c.color3 = 1.0f;  // == g_white (no change)
    c.uvOffsetX = c.uvOffsetY = 0;                      // uv==0 (no change)
    c.subObjPtr = 0x100;
    runCmd(c);
    expect({"resolveSlot", "resolveSlot", "ShowHide(1)", "SetScale",
            "VecAssign", "VecInvalidate", "SetQuat",
            "GetBaseDrawPrio", "SetDrawPrio", "SetScreen", "SetUseScale",
            "GetUVOffset", "GetUVOffset"},
           "drawprio: S->w bit15 → GetBaseDrawPrio+SetDrawPrio(&prio)+SetScreen+UseScale");
}

int main() {
    test_remove();
    test_hide();
    test_show();
    test_insert();
    test_drawprio();
    std::printf("[PASS] all object_exec tests\n");
    return 0;
}
