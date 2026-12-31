// al_fade_test.cpp — the byte-exact lock test for the ALFade + ALFadeImp port
// (src/graphics/al_fade.h).
//
// Defines the framework seams as RECORDING fixtures, binds the vtables, builds
// the ALFade node fixture (a 32-bit HANDLE -> the shared ALUpdaterImp handle
// manager -> the ALFadeImp), and asserts each of the 19 ALFade node methods'
// field accesses + return values + the named methods' (Init/Exit/dtor/
// GetStaticSystemClassID/CtorBasic) behaviour against the original (Ghidra
// program `dgf`).
//
// The seams are the REAL recording stand-ins (the byte-exact test's role); the
// host (al_seams_host.h) never meets this file (separate program, no ODR clash).

#include "../src/graphics/al_fade.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx::al;

// ══ Recording state ═════════════════════════════════════════════════════════
struct Rec {
    int    calls = 0;
    void*  a0 = nullptr;   // captured arg 0 (usually the object)
    void*  a1 = nullptr;   // captured arg 1
    int32_t ai = 0;        // captured int arg
};

// The ALUpdaterImp base-method seams (ALFade's Sleep/Awake/IsTotalSleep/Destroy
// node methods TAIL-CALL these).
static Rec rSleep, rAwake, rIsTotalSleep, rDestroy;
// The component guard.
static Rec rFindComp;
static ALFadeComponent* g_findCompResult = nullptr;
// The ALFadeImp vtable slots the node methods dispatch to.
static Rec rVt4, rVt61, rVt62, rVt75, rVt101, rVt103, rVt107;
static ALFadeState* g_stateResult = nullptr;   // what vtable[75] (GetState) returns
static int32_t      g_setDrawPrioVal = 0;      // *prio captured by vtable[101]
// The fade-component vtable slots.
static Rec rComp76, rComp77;
static int32_t g_compLenResult = 0;            // what comp->vtable[76] returns
// The scene / screen holder lazy-init (vtable[0]).
static int rSceneLazy = 0, rScreenLazy = 0;
// The named-method framework seams.
static Rec rBaseCtor, rBaseDtor, rFactory, rSystemClassCreate;
static Rec rInitCreateComp, rInitRegister, rRegister;
static void* g_factoryResult = nullptr;        // what ALObjectFactory returns
static void* g_systemClassResult = nullptr;    // what ALSystemClass_Create returns
// The wait/yield function (WaitTerminate).
static int g_waitCalls = 0;

// ══ Vtable slot functions (recording) ═══════════════════════════════════════
static void vt4(ALFadeImp* imp) { rVt4.calls++; rVt4.a0 = imp; }
static void vt61(ALFadeImp* imp, const void* arg) {
    rVt61.calls++; rVt61.a0 = imp; rVt61.a1 = const_cast<void*>(arg);
}
static void vt62(ALFadeImp* imp, int32_t bits) {
    rVt62.calls++; rVt62.a0 = imp; rVt62.ai = bits;
}
static ALFadeState* vt75(ALFadeImp* imp, int32_t a) {
    rVt75.calls++; rVt75.a0 = imp; rVt75.ai = a; return g_stateResult;
}
static void vt101(ALFadeImp* imp, int32_t* prio) {
    rVt101.calls++; rVt101.a0 = imp; rVt101.a1 = prio;
    g_setDrawPrioVal = (prio != nullptr) ? *prio : 0;
}
static void vt103(ALFadeImp* imp, const void* arg) {
    rVt103.calls++; rVt103.a0 = imp; rVt103.a1 = const_cast<void*>(arg);
}
static void vt107(ALFadeImp* imp, const void* color) {
    rVt107.calls++; rVt107.a0 = imp; rVt107.a1 = const_cast<void*>(color);
}
static int32_t comp76(ALFadeComponent* comp) {
    rComp76.calls++; rComp76.a0 = comp; return g_compLenResult;
}
static void comp77(ALFadeComponent* comp, int32_t len) {
    rComp77.calls++; rComp77.a0 = comp; rComp77.ai = len;
}
static void sceneLazy(ALSceneHolder* h) { rSceneLazy++; h->sceneID = 0x5555; }
static void screenLazy(ALScreenHolder* h) { rScreenLazy++; h->screenID = 0x7777; }

// ══ Vtables (128 entries; only the slots the port dispatches to are bound) ══
static void* g_impVT[128] = {};
static void* g_compVT[128] = {};
static void* g_sceneVT[2]  = {};
static void* g_screenVT[2] = {};
static bool  g_vtBound = false;
static void bindVT() {
    if (g_vtBound) return;
    g_impVT[4]   = reinterpret_cast<void*>(&vt4);
    g_impVT[61]  = reinterpret_cast<void*>(&vt61);
    g_impVT[62]  = reinterpret_cast<void*>(&vt62);
    g_impVT[75]  = reinterpret_cast<void*>(&vt75);
    g_impVT[101] = reinterpret_cast<void*>(&vt101);
    g_impVT[103] = reinterpret_cast<void*>(&vt103);
    g_impVT[107] = reinterpret_cast<void*>(&vt107);
    g_compVT[76] = reinterpret_cast<void*>(&comp76);
    g_compVT[77] = reinterpret_cast<void*>(&comp77);
    g_sceneVT[0] = reinterpret_cast<void*>(&sceneLazy);
    g_screenVT[0] = reinterpret_cast<void*>(&screenLazy);
    g_vtBound = true;
}

// ══ Seams (recording fixtures; the port declares them `inline` in al_fade.h) ═
namespace dgf { namespace gfx { namespace al {
inline void ALUpdaterImp_Sleep(ALUpdaterImp* imp) { rSleep.calls++; rSleep.a0 = imp; }
inline void ALUpdaterImp_Awake(ALUpdaterImp* imp) { rAwake.calls++; rAwake.a0 = imp; }
inline uint32_t ALUpdaterImp_IsTotalSleep(ALUpdaterImp* imp) {
    rIsTotalSleep.calls++; rIsTotalSleep.a0 = imp; return 0xABCD;
}
inline void ALUpdaterImp_Destroy(ALUpdaterImp* imp) { rDestroy.calls++; rDestroy.a0 = imp; }
inline void ALUpdaterImp_BaseCtor(ALUpdaterImp* imp) { rBaseCtor.calls++; rBaseCtor.a0 = imp; }
inline void ALUpdaterImp_BaseDtor(ALUpdaterImp* imp) { rBaseDtor.calls++; rBaseDtor.a0 = imp; }
inline ALFadeComponent* ALClass_FindComponent(const void* imp, uint32_t, uint32_t) {
    rFindComp.calls++; rFindComp.a0 = const_cast<void*>(imp); return g_findCompResult;
}
inline void* ALObjectFactory(uint32_t, uint32_t, uint32_t, uint32_t) {
    rFactory.calls++; return g_factoryResult;
}
inline void* ALSystemClass_Create(void* desc) {
    rSystemClassCreate.calls++; rSystemClassCreate.a0 = desc; return g_systemClassResult;
}
inline void ALFade_InitCreateComp(void* comp, void* arg) {
    rInitCreateComp.calls++; rInitCreateComp.a0 = comp; rInitCreateComp.a1 = arg;
}
inline void ALFade_InitRegister(void* systemClass, uint32_t, void* desc,
                                uint32_t, uint32_t) {
    rInitRegister.calls++; rInitRegister.a0 = systemClass; rInitRegister.a1 = desc;
}
inline void ALFade_RegisterWithSystem(ALFadeImp* self, int32_t flag,
                                      const void* a3, int32_t) {
    rRegister.calls++; rRegister.a0 = self; rRegister.a1 = const_cast<void*>(a3);
    rRegister.ai = flag;
}
inline void ALFade_InitStep1(void*, uint32_t, void*, void*) {}
inline void ALFade_InitStep2(void*, int32_t) {}
inline void ALFade_InitStep3(void*, void*) {}
inline void ALFade_SetScreenImp(void*, void*) {}
inline void* ALFade_GetDrawCtx(void* imp) { return reinterpret_cast<void*>(imp); }
inline void* ALFade_GetSrcDraw(void* imp) { return reinterpret_cast<void*>(imp); }
inline void ALFade_SetupSrcDraw(void*, int32_t, void*, void*, void*) {}
inline void* ALFade_AlphaProperty(void*, uint32_t, uint32_t, int32_t, float, uint32_t) {
    return nullptr;
}
inline void ALFade_LinkObjects(void*, void*) {}
inline void ALFade_DrawListInit(void*, void*, void*, uint32_t) {}
inline void ALFade_DrawListCreate() {}
inline void ALFade_CtorDedupInsert(void*, int32_t, void*) {}
inline void* ALFade_CtorDedupAdd(void*) { return nullptr; }
inline uint32_t ALFade_EntryStep1(void*) { return 0; }
inline void ALFade_EntryRegister(void*, uint32_t, uint32_t, uint32_t, uint32_t*) {}
}}}  // namespace dgf::gfx::al

// The wait/yield function (WaitTerminate tail-calls *(0x733458) = g_alWaitFunc).
static void testWaitFunc() {
    ++g_waitCalls;
    if (g_waitCalls >= 2) g_findCompResult = nullptr;  // exit the loop after 2 iters
}

// ══ Fixture ═════════════════════════════════════════════════════════════════
static ALFadeImp      g_imp;
static ModelMat       g_modelMat;
static MatStateS      g_matS;
static ALFadeState    g_state;
static ALSceneHolder  g_sceneHolder;
static ALScreenHolder g_screenHolder;
static ALFadeComponent g_comp;
static ALFade         g_node;

static void clearRecording() {
    rSleep = rAwake = rIsTotalSleep = rDestroy = Rec{};
    rFindComp = Rec{}; g_findCompResult = nullptr;
    rVt4 = rVt61 = rVt62 = rVt75 = rVt101 = rVt103 = rVt107 = Rec{};
    g_stateResult = nullptr; g_setDrawPrioVal = 0;
    rComp76 = rComp77 = Rec{}; g_compLenResult = 0;
    rSceneLazy = rScreenLazy = 0;
    rBaseCtor = rBaseDtor = rFactory = rSystemClassCreate = Rec{};
    rInitCreateComp = rInitRegister = rRegister = Rec{};
    g_factoryResult = nullptr; g_systemClassResult = nullptr;
    g_waitCalls = 0; g_alWaitFunc = nullptr;
}

// Build the ALFade node fixture: a fresh handle -> the handle manager -> the
// ALFadeImp, with its vtable + modelMat + scene/screen holders bound.
static void resetFixture() {
    bindVT();
    ALUpdaterImp::resetHandleManager();
    clearRecording();
    g_alFadeStatic = ALFadeStatic{};   // clean class statics
    g_imp.vtable = g_impVT;
    g_imp.sceneHolder = &g_sceneHolder;
    g_imp.owner = nullptr;
    g_imp.familyBits = 0;
    g_imp.state = 0;
    g_imp.id = 0;
    g_imp.compList = nullptr;
    g_imp.modelMat = &g_modelMat;
    g_modelMat.vtable = nullptr;
    g_modelMat.S = &g_matS;
    g_modelMat.screenHolder = &g_screenHolder;
    g_matS.w = 0; g_matS.texHolder = nullptr; g_matS.flags = 0; g_matS.customColor = nullptr;
    g_state.vtable = nullptr;
    g_state.modelMat = &g_modelMat;
    g_sceneHolder.vtable = g_sceneVT;
    g_sceneHolder.sceneID = 0;
    g_screenHolder.vtable = g_screenVT;
    g_screenHolder.screenID = 0;
    g_comp.vtable = g_compVT;
    g_node.imp = ALUpdaterImp::allocate(&g_imp);
}

// ══ 1. Struct layout (the 64-bit re-implementation) ═════════════════════════
static void test_struct_layout() {
    static_assert(sizeof(ALFade) == sizeof(uint32_t), "ALFade is the 4-byte handle");
    static_assert(offsetof(ALFade, imp) == 0, "ALFade.imp @+0x00");
    static_assert(offsetof(ALUpdaterImp, handle) == 0, "ALUpdaterImp::handle is first");
    // ALFadeImp IS an ALUpdaterImp (the handle manager owner): the node methods
    // resolve node->imp to an ALUpdaterImp* and downcast to ALFadeImp*.
    ALFadeImp* asUpdater = reinterpret_cast<ALFadeImp*>(&g_imp);
    (void)asUpdater;
    printf("[PASS] struct_layout\n");
}

// ══ 2. Vtable binding (the slots the port dispatches to) ════════════════════
static void test_vtable_binding() {
    resetFixture();
    if (g_imp.vtable != reinterpret_cast<const void*>(g_impVT))
        throw std::runtime_error("imp vtable not bound");
    if (g_impVT[61] != reinterpret_cast<void*>(&vt61))   throw std::runtime_error("vt[61]");
    if (g_impVT[62] != reinterpret_cast<void*>(&vt62))   throw std::runtime_error("vt[62]");
    if (g_impVT[75] != reinterpret_cast<void*>(&vt75))   throw std::runtime_error("vt[75]");
    if (g_impVT[101] != reinterpret_cast<void*>(&vt101)) throw std::runtime_error("vt[101]");
    if (g_impVT[103] != reinterpret_cast<void*>(&vt103)) throw std::runtime_error("vt[103]");
    if (g_impVT[107] != reinterpret_cast<void*>(&vt107)) throw std::runtime_error("vt[107]");
    if (g_compVT[76] != reinterpret_cast<void*>(&comp76)) throw std::runtime_error("comp[76]");
    if (g_compVT[77] != reinterpret_cast<void*>(&comp77)) throw std::runtime_error("comp[77]");
    if (g_sceneVT[0] != reinterpret_cast<void*>(&sceneLazy)) throw std::runtime_error("scene[0]");
    if (g_screenVT[0] != reinterpret_cast<void*>(&screenLazy)) throw std::runtime_error("screen[0]");
    printf("[PASS] vtable_binding\n");
}

// ══ 3. Destroy (0x2a3bd4) ═══════════════════════════════════════════════════
static void test_destroy() {
    resetFixture();
    ALFade nullNode{};
    ALFade_Destroy(&nullNode);
    if (rDestroy.calls != 0) throw std::runtime_error("Destroy(null handle): called");
    ALFade_Destroy(&g_node);
    if (rDestroy.calls != 1) throw std::runtime_error("Destroy: not called once");
    if (rDestroy.a0 != reinterpret_cast<void*>(&g_imp))
        throw std::runtime_error("Destroy: wrong imp");
    printf("[PASS] Destroy\n");
}

// ══ 4. Get/SetFadeLength (0x2a3c0c / 0x2a3c5c) ══════════════════════════════
static void test_fadelen() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_GetFadeLength(&nullNode) != 0) throw std::runtime_error("GetFadeLength(null) != 0");
    ALFade_SetFadeLength(&nullNode, 5);
    if (rFindComp.calls != 0) throw std::runtime_error("null: FindComponent called");
    // imp, no comp -> 0 / no vtable call
    g_findCompResult = nullptr;
    if (ALFade_GetFadeLength(&g_node) != 0) throw std::runtime_error("GetFadeLength(no comp) != 0");
    if (rFindComp.calls != 1) throw std::runtime_error("FindComponent calls != 1");
    ALFade_SetFadeLength(&g_node, 7);
    if (rComp77.calls != 0) throw std::runtime_error("no comp: vtable[77] called");
    // imp, comp -> the component vtable
    g_findCompResult = &g_comp;
    g_compLenResult = 123;
    if (ALFade_GetFadeLength(&g_node) != 123) throw std::runtime_error("GetFadeLength != 123");
    if (rComp76.calls != 1 || rComp76.a0 != reinterpret_cast<void*>(&g_comp))
        throw std::runtime_error("GetFadeLength: comp->vtable[76] wrong");
    ALFade_SetFadeLength(&g_node, 42);
    if (rComp77.calls != 1 || rComp77.a0 != reinterpret_cast<void*>(&g_comp) ||
        rComp77.ai != 42)
        throw std::runtime_error("SetFadeLength: comp->vtable[77] wrong");
    printf("[PASS] Get/SetFadeLength\n");
}

// ══ 5. Get/SetFadeColor (0x2a3cac / 0x2a3d0c) ═══════════════════════════════
static void test_fadecolor() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_GetFadeColor(&nullNode) != g_alFadeDefaultColor)
        throw std::runtime_error("GetFadeColor(null) != default (0x7312cc)");
    // imp, no custom colour -> the no-custom colour
    g_stateResult = &g_state;
    g_matS.flags = 0;
    if (ALFade_GetFadeColor(&g_node) != g_alFadeNoCustomColor)
        throw std::runtime_error("GetFadeColor(no custom) != noCustom (0x7311f0)");
    // imp, custom (S->flags bit 2) -> (void*)(S->customColor + 0x10)
    static float customColors[8] = {};
    g_matS.customColor = customColors;
    g_matS.flags = 0x4u;
    const void* expect = reinterpret_cast<const void*>(
        reinterpret_cast<const char*>(customColors) + 0x10);
    if (ALFade_GetFadeColor(&g_node) != expect)
        throw std::runtime_error("GetFadeColor(custom) != customColor+0x10");
    // SetFadeColor: GetState (vtable[75]) + TAIL-CALL vtable[107](imp, color)
    rVt75 = Rec{}; rVt107 = Rec{};
    static int dummyColor = 0;
    ALFade_SetFadeColor(&g_node, &dummyColor);
    if (rVt75.calls != 1) throw std::runtime_error("SetFadeColor: GetState not called");
    if (rVt107.calls != 1 || rVt107.a1 != &dummyColor)
        throw std::runtime_error("SetFadeColor: vtable[107] wrong");
    // no imp -> neither is called
    rVt75 = Rec{}; rVt107 = Rec{};
    ALFade_SetFadeColor(&nullNode, &dummyColor);
    if (rVt75.calls != 0 || rVt107.calls != 0)
        throw std::runtime_error("SetFadeColor(null): called");
    printf("[PASS] Get/SetFadeColor\n");
}

// ══ 6. IsTerminated (0x2a3d54) ══════════════════════════════════════════════
static void test_isterminated() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_IsTerminated(&nullNode) != 1) throw std::runtime_error("IsTerminated(null) != 1");
    g_findCompResult = nullptr;
    if (ALFade_IsTerminated(&g_node) != 1) throw std::runtime_error("IsTerminated(no comp) != 1");
    g_findCompResult = &g_comp;
    if (ALFade_IsTerminated(&g_node) != 0) throw std::runtime_error("IsTerminated(comp) != 0");
    printf("[PASS] IsTerminated\n");
}

// ══ 7. WaitTerminate (0x2a3d9c) ═════════════════════════════════════════════
static void test_waitterminate() {
    resetFixture();
    ALFade nullNode{};
    ALFade_WaitTerminate(&nullNode);
    if (g_waitCalls != 0) throw std::runtime_error("WaitTerminate(null): wait called");
    // imp, no comp -> returns immediately (no wait)
    g_findCompResult = nullptr;
    ALFade_WaitTerminate(&g_node);
    if (g_waitCalls != 0) throw std::runtime_error("WaitTerminate(no comp): wait called");
    // imp, comp -> loop: wait + re-resolve; the test's wait fn clears the comp
    // after the 2nd call so the loop exits (the original loops on re-resolve).
    g_alWaitFunc = testWaitFunc;
    g_findCompResult = &g_comp;
    ALFade_WaitTerminate(&g_node);
    if (g_waitCalls != 2) throw std::runtime_error("WaitTerminate(comp): wait != 2");
    printf("[PASS] WaitTerminate\n");
}

// ══ 8. GetScene (0x2a3e08) ══════════════════════════════════════════════════
static void test_getscene() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_GetScene(&nullNode) != 0) throw std::runtime_error("GetScene(null) != 0");
    g_sceneHolder.sceneID = 0x1234;
    if (ALFade_GetScene(&g_node) != 0x1234) throw std::runtime_error("GetScene != 0x1234");
    if (rSceneLazy != 0) throw std::runtime_error("GetScene: lazy for non-zero ID");
    // sceneID 0 -> lazy init (vtable[0]) + re-read
    g_sceneHolder.sceneID = 0;
    rSceneLazy = 0;
    if (ALFade_GetScene(&g_node) != 0x5555) throw std::runtime_error("GetScene(lazy) != 0x5555");
    if (rSceneLazy != 1) throw std::runtime_error("GetScene: lazy not called");
    printf("[PASS] GetScene\n");
}

// ══ 9. SetScene (0x2a3e50) ══════════════════════════════════════════════════
static void test_setscene() {
    resetFixture();
    // `scene` is a node-like object whose imp is @+0x04 (the ALNode convention)
    uint8_t sceneBuf[12] = {};
    uint64_t sceneImp = 0x12345678;
    memcpy(sceneBuf + 4, &sceneImp, 8);
    ALFade_SetScene(&g_node, sceneBuf);
    if (rVt61.calls != 1 || rVt61.a1 != reinterpret_cast<void*>(sceneImp))
        throw std::runtime_error("SetScene: vtable[61] wrong");
    ALFade nullNode{};
    ALFade_SetScene(&nullNode, sceneBuf);
    if (rVt61.calls != 1) throw std::runtime_error("SetScene(null): called");
    printf("[PASS] SetScene\n");
}

// ══ 10. Set/GetFamilyBits (0x2a3e8c / 0x2a3ec4) ═════════════════════════════
static void test_familybits() {
    resetFixture();
    ALFade_SetFamilyBits(&g_node, 0x88);
    if (rVt62.calls != 1 || rVt62.ai != 0x88) throw std::runtime_error("SetFamilyBits wrong");
    ALFade nullNode{};
    ALFade_SetFamilyBits(&nullNode, 1);
    if (rVt62.calls != 1) throw std::runtime_error("SetFamilyBits(null): called");
    // GetFamilyBits: the imp's field @+0x40
    if (ALFade_GetFamilyBits(&nullNode) != 0) throw std::runtime_error("GetFamilyBits(null) != 0");
    g_imp.familyBits = 0x42;
    if (ALFade_GetFamilyBits(&g_node) != 0x42) throw std::runtime_error("GetFamilyBits != 0x42");
    printf("[PASS] Set/GetFamilyBits\n");
}

// ══ 11. Sleep / Awake (0x2a3efc / 0x2a3f34) ═════════════════════════════════
static void test_sleep_awake() {
    resetFixture();
    ALFade nullNode{};
    ALFade_Sleep(&nullNode);
    ALFade_Awake(&nullNode);
    if (rSleep.calls != 0 || rAwake.calls != 0) throw std::runtime_error("Sleep/Awake(null)");
    ALFade_Sleep(&g_node);
    ALFade_Awake(&g_node);
    if (rSleep.calls != 1 || rSleep.a0 != reinterpret_cast<void*>(&g_imp))
        throw std::runtime_error("Sleep wrong");
    if (rAwake.calls != 1 || rAwake.a0 != reinterpret_cast<void*>(&g_imp))
        throw std::runtime_error("Awake wrong");
    printf("[PASS] Sleep/Awake\n");
}

// ══ 12. IsSleep (0x2a3f6c) ══════════════════════════════════════════════════
static void test_issleep() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_IsSleep(&nullNode) != 0) throw std::runtime_error("IsSleep(null) != 0");
    g_imp.state = 0;
    if (ALFade_IsSleep(&g_node) != 0) throw std::runtime_error("IsSleep(state=0) != 0");
    g_imp.state = (1u << 1);   // bit 1
    if (ALFade_IsSleep(&g_node) != 1) throw std::runtime_error("IsSleep(bit1) != 1");
    g_imp.state = (1u << 2);   // bit 2 only
    if (ALFade_IsSleep(&g_node) != 0) throw std::runtime_error("IsSleep(bit2) != 0");
    printf("[PASS] IsSleep\n");
}

// ══ 13. IsTotalSleep (0x2a3fa8) ═════════════════════════════════════════════
static void test_istotalsleep() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_IsTotalSleep(&nullNode) != 0) throw std::runtime_error("IsTotalSleep(null) != 0");
    uint32_t v = ALFade_IsTotalSleep(&g_node);
    if (rIsTotalSleep.calls != 1) throw std::runtime_error("IsTotalSleep: seam not called");
    if (v != 0xABCD) throw std::runtime_error("IsTotalSleep: wrong return");
    printf("[PASS] IsTotalSleep\n");
}

// ══ 14. Get/SetDrawPrio (0x2a3fe4 / 0x2a4024) ═══════════════════════════════
static void test_drawprio() {
    resetFixture();
    // GetDrawPrio ABI is (out, node); it reads the ushort @modelMat+0x06 (the
    // 32-bit offset, which in the 64-bit layout falls in the vtable field).
    // Use a raw buffer so offset 6 is set cleanly.
    alignas(uint64_t) uint8_t matBuf[32] = {};
    g_imp.modelMat = reinterpret_cast<ModelMat*>(matBuf);
    uint16_t prio = 0x5A;
    memcpy(matBuf + 6, &prio, 2);
    int32_t out = -1;
    ALFade_GetDrawPrio(&out, &g_node);
    if (out != (static_cast<int32_t>(prio) << 4)) throw std::runtime_error("GetDrawPrio != prio<<4");
    ALFade nullNode{};
    ALFade_GetDrawPrio(&out, &nullNode);
    if (out != 0) throw std::runtime_error("GetDrawPrio(null) != 0");
    // SetDrawPrio ABI is (node, int* value): it copies *value and CALLS
    // vtable[101](imp, &localCopy).
    int32_t prioVal = 0x12;
    ALFade_SetDrawPrio(&g_node, &prioVal);
    if (rVt101.calls != 1 || rVt101.a1 == nullptr)
        throw std::runtime_error("SetDrawPrio: vtable[101] wrong");
    if (g_setDrawPrioVal != 0x12) throw std::runtime_error("SetDrawPrio: *value != 0x12");
    ALFade_SetDrawPrio(&nullNode, &prioVal);
    if (rVt101.calls != 1) throw std::runtime_error("SetDrawPrio(null): called");
    printf("[PASS] Get/SetDrawPrio\n");
}

// ══ 15. GetScreen (0x2a406c) ════════════════════════════════════════════════
static void test_getscreen() {
    resetFixture();
    ALFade nullNode{};
    if (ALFade_GetScreen(&nullNode) != 0) throw std::runtime_error("GetScreen(null) != 0");
    g_screenHolder.screenID = 0x999;
    if (ALFade_GetScreen(&g_node) != 0x999) throw std::runtime_error("GetScreen != 0x999");
    if (rScreenLazy != 0) throw std::runtime_error("GetScreen: lazy for non-zero ID");
    g_screenHolder.screenID = 0;
    rScreenLazy = 0;
    if (ALFade_GetScreen(&g_node) != 0x7777) throw std::runtime_error("GetScreen(lazy) != 0x7777");
    if (rScreenLazy != 1) throw std::runtime_error("GetScreen: lazy not called");
    printf("[PASS] GetScreen\n");
}

// ══ 16. SetScreen (0x2a40b8) ════════════════════════════════════════════════
static void test_setscreen() {
    resetFixture();
    uint8_t screenBuf[12] = {};
    uint64_t screenImp = 0xCAFEBABE;
    memcpy(screenBuf + 4, &screenImp, 8);
    ALFade_SetScreen(&g_node, screenBuf);
    if (rVt103.calls != 1 || rVt103.a1 != reinterpret_cast<void*>(screenImp))
        throw std::runtime_error("SetScreen: vtable[103] wrong");
    ALFade nullNode{};
    ALFade_SetScreen(&nullNode, screenBuf);
    if (rVt103.calls != 1) throw std::runtime_error("SetScreen(null): called");
    printf("[PASS] SetScreen\n");
}

// ══ 17. GetStaticSystemClassID (0x2a40f4) ═══════════════════════════════════
static void test_getstaticsystemclassid() {
    resetFixture();
    g_alFadeStatic.systemClass = nullptr;
    g_systemClassResult = reinterpret_cast<void*>(0x1111);
    void* v = ALFadeImp_GetStaticSystemClassID();
    if (v != g_systemClassResult) throw std::runtime_error("GetStaticSystemClassID: not created");
    if (rSystemClassCreate.calls != 1) throw std::runtime_error("GetStaticSystemClassID: create != 1");
    // cached: no second create
    rSystemClassCreate = Rec{};
    v = ALFadeImp_GetStaticSystemClassID();
    if (v != g_systemClassResult) throw std::runtime_error("GetStaticSystemClassID: cached mismatch");
    if (rSystemClassCreate.calls != 0) throw std::runtime_error("GetStaticSystemClassID: re-created");
    printf("[PASS] GetStaticSystemClassID\n");
}

// ══ 18. Init (0x2a3b3c) ═════════════════════════════════════════════════════
static void test_init() {
    resetFixture();
    g_alFadeStatic.singleton = nullptr;
    g_alFadeStatic.systemClass = nullptr;
    g_factoryResult = reinterpret_cast<void*>(0x2222);
    g_systemClassResult = reinterpret_cast<void*>(0x3333);
    g_alFadeCompArgInit = reinterpret_cast<void*>(0x4444);
    g_alFadeClassDescPtr = reinterpret_cast<void*>(0x5555);
    ALFadeImp_Init();
    if (g_alFadeStatic.singleton != g_factoryResult)
        throw std::runtime_error("Init: singleton != factory result");
    if (rFactory.calls != 1) throw std::runtime_error("Init: factory != 1");
    if (rInitCreateComp.calls != 1 || rInitCreateComp.a1 != g_alFadeCompArgInit)
        throw std::runtime_error("Init: InitCreateComp wrong");
    if (rSystemClassCreate.calls != 1) throw std::runtime_error("Init: SystemClass_Create != 1");
    if (rInitRegister.calls != 1) throw std::runtime_error("Init: InitRegister != 1");
    // idempotent: the 2nd call does nothing
    rFactory = Rec{}; rInitCreateComp = Rec{}; rSystemClassCreate = Rec{}; rInitRegister = Rec{};
    ALFadeImp_Init();
    if (rFactory.calls != 0 || rInitRegister.calls != 0)
        throw std::runtime_error("Init: not idempotent");
    printf("[PASS] Init\n");
}

// ══ 19. CtorBasic (0x2a4164) ════════════════════════════════════════════════
static void test_ctorbasic() {
    resetFixture();
    static ALFadeImp imp{};
    g_alFadeImpVtable = reinterpret_cast<const void*>(g_impVT);
    g_alFadeStatic.useCount = 5;
    ALFadeImp_CtorBasic(&imp);
    if (rBaseCtor.calls != 1) throw std::runtime_error("CtorBasic: BaseCtor != 1");
    if (imp.handle != 0) throw std::runtime_error("CtorBasic: handle != 0");
    if (imp.vtable != g_alFadeImpVtable) throw std::runtime_error("CtorBasic: vtable not set");
    if (g_alFadeStatic.useCount != 6) throw std::runtime_error("CtorBasic: useCount != 6");
    if (rRegister.calls != 1 || rRegister.ai != 1)
        throw std::runtime_error("CtorBasic: RegisterWithSystem wrong");
    printf("[PASS] CtorBasic\n");
}

// ══ 20. Exit (0x2a3ad8) + ~ALFadeImp (0x2a3af0) ═════════════════════════════
static void test_exit_dtor() {
    resetFixture();
    // Exit: singleton->vtable[4](singleton); exitFlag = 0
    g_alFadeStatic.singleton = &g_imp;
    g_imp.vtable = g_impVT;
    g_alFadeStatic.exitFlag = 1;
    ALFadeImp_Exit();
    if (rVt4.calls != 1 || rVt4.a0 != reinterpret_cast<void*>(&g_imp))
        throw std::runtime_error("Exit: vtable[4] wrong");
    if (g_alFadeStatic.exitFlag != 0) throw std::runtime_error("Exit: exitFlag != 0");
    // dtor: vtable = base; useCount--; base dtor
    rBaseDtor = Rec{};
    g_alFadeImpVtable = reinterpret_cast<const void*>(g_impVT);
    static ALFadeImp imp{};
    imp.vtable = reinterpret_cast<const void*>(&vt107);  // a non-base vtable
    g_alFadeStatic.useCount = 3;
    ALFadeImp_Dtor(&imp);
    if (imp.vtable != g_alFadeImpVtable) throw std::runtime_error("dtor: vtable not reset");
    if (g_alFadeStatic.useCount != 2) throw std::runtime_error("dtor: useCount != 2");
    if (rBaseDtor.calls != 1) throw std::runtime_error("dtor: BaseDtor != 1");
    printf("[PASS] Exit/dtor\n");
}

int main() {
    test_struct_layout();
    test_vtable_binding();
    test_destroy();
    test_fadelen();
    test_fadecolor();
    test_isterminated();
    test_waitterminate();
    test_getscene();
    test_setscene();
    test_familybits();
    test_sleep_awake();
    test_issleep();
    test_istotalsleep();
    test_drawprio();
    test_getscreen();
    test_setscreen();
    test_getstaticsystemclassid();
    test_init();
    test_ctorbasic();
    test_exit_dtor();
    printf("\nAll al_fade tests passed.\n");
    return 0;
}
