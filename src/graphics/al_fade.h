// src/graphics/al_fade.h — the ALFade + ALFadeImp classes: the AL framework's
// screen-fade scene node + its updater implementation.
//
// Source of truth: Ghidra program `dgf` (verified instruction-by-instruction
// against the disassembly; the decompiler's param_N usage confirms the
// vtable-slot param mapping):
//   ALFade::Destroy             0x2a3bd4
//   ALFade::GetFadeLength       0x2a3c0c
//   ALFade::SetFadeLength       0x2a3c5c
//   ALFade::GetFadeColor        0x2a3cac
//   ALFade::SetFadeColor        0x2a3d0c
//   ALFade::IsTerminated        0x2a3d54
//   ALFade::WaitTerminate       0x2a3d9c
//   ALFade::GetScene            0x2a3e08
//   ALFade::SetScene            0x2a3e50
//   ALFade::SetFamilyBits       0x2a3e8c
//   ALFade::GetFamilyBits       0x2a3ec4
//   ALFade::Sleep               0x2a3efc
//   ALFade::Awake               0x2a3f34
//   ALFade::IsSleep             0x2a3f6c
//   ALFade::IsTotalSleep        0x2a3fa8
//   ALFade::GetDrawPrio         0x2a3fe4
//   ALFade::SetDrawPrio         0x2a4024
//   ALFade::GetScreen           0x2a406c
//   ALFade::SetScreen           0x2a40b8
//   ALFadeImp::Init             0x2a3b3c
//   ALFadeImp::Exit             0x2a3ad8
//   ALFadeImp::~ALFadeImp       0x2a3af0
//   ALFadeImp::GetStaticSystemClassID 0x2a40f4
//   ALFadeImp::Entry            0x2a4114
//   ALFadeImp::ALFadeImp        0x2a4164 (basic) + 0x2a41a0 (full init)
//   ALFadeImp::CreateIn         0x2a4294
//   ALFadeImp::CreateOut        0x2a44ec
// (the _GLOBAL__sub_I_* init function is a static C++ initializer that only
//  calls ALFadeImp::Init; it is skipped — the port exposes Init directly.)
//
// ── Namespacing / conventions (matching al_node.h / dal_model.h) ──────────
// * All types live in dgf::gfx::al. The original is 32-bit ARM; the structs
//   are re-implemented 64-bit, the 32-bit field offsets kept in comments.
//   What is preserved is BEHAVIOUR (the control flow + the exact op sequence
//   + arguments), not the 32-bit layout.
// * The ALFade node's `imp` (@+0x00) is a 32-bit HANDLE (gen<<16|idx), NOT a
//   raw pointer. It is resolved through the shared ALUpdaterImp handle
//   manager (al_updater.h: low 16 bits = table index, high 16 = generation,
//   validated against the per-slot stored generation before dereferencing).
//   The resolved object is the ALFadeImp (which inherits ALUpdaterImp).
// * VTABLE calls go through VFuncO (slot = byteOff/4). The host / the
//   byte-exact test bind the vtables (recording fixtures).
// * External framework calls (the ALUpdaterImp base methods, the component
//   guard, the object factory, the system-class, the dedup pool, ...) are
//   SEAMS: declared here, defined by the host or the byte-exact test.
//
// ── The vtables (verified slot tables) ────────────────────────────────────
// The ALFADEIMP vtable (the imp_obj resolved from the handle; the slots the
// ALFade node methods + the named methods dispatch to):
//   0x10/4=4     (Exit: vtable[4](singleton))
//   0x60/4=24    (CreateIn/Out: vtable[24](imp, 0x44e480, out, -1) — Alpha prop)
//   0x10/4=4 ... (inherited ALUpdaterImp slots)
//   0xf4/4=61    SetScene(imp, sceneImp)
//   0xf8/4=62    SetFamilyBits(imp, bits)
//   0x120/4=72   (CreateIn/Out: imp->vtable[72](imp, srcDrawObj))
//   0x128/4=75   GetState(imp, 1) -> state obj
//   0x13c/4=77   (CreateIn/Out: srcDrawObj->vtable[77](srcDrawObj, imp))
//   0x140/4=76   (ctor: vtable[76](this,1); CreateIn/Out: srcDrawObj->vtable[76](srcDrawObj,1))
//   0x1a8/4=106  (CreateOut: imp->vtable[106](imp, s0))
//   0x194/4=101  SetDrawPrio(imp, int* prio)
//   0x19c/4=103  SetScreen(imp, screenImp)
//   0x1ac/4=107  SetFadeColor(imp, color)  (also srcDrawObj->vtable[107](srcDrawObj, this))
// The FADE COMPONENT vtable (the ALClass_FindComponent result, classID
// 0x564d5049; the GetFadeLength / SetFadeLength target):
//   0x130/4=76   GetFadeLength(comp)
//   0x134/4=77   SetFadeLength(comp, len)
// The SCENE / SCREEN HOLDER vtables (lazy init at slot 0):
//   sceneHolder  (imp->+0x38):            slot 0 = lazy init; sceneID  @+0x874
//   screenHolder (ModelMat->+0x18):       slot 0 = lazy init; screenID @+0x128
// The external DRAW vtables (CreateIn/Out dispatch on the source-draw objects):
//   srcDrawObj (ALFade_GetSrcDraw result): slots 76, 77, 4, 107; +0x70 = inner
//   inner = srcDrawObj->+0x70:            slots 31, 32
//   alphaResult (ALFade_AlphaProperty result): slot 87

#pragma once

#include <cstdint>
#include <cstddef>

#include "object_exec.h"   // dgf::gfx::VFuncO (the vtable dispatch helper)
#include "al_node.h"       // al::{ModelMat, MatStateS, Screen}
#include "al_updater.h"    // al::ALUpdaterImp (the shared handle manager)

namespace dgf {
namespace gfx {
namespace al {

// ══ Structs ═══════════════════════════════════════════════════════════════

// ALFade — the screen-fade scene node. imp @+0x00 is a 32-bit HANDLE (the
// gen<<16|idx packed by the ALUpdaterImp handle manager), not a raw pointer.
struct ALFade {
    uint32_t imp = 0;  // @+0x00 (the handle)
};

// The fade component (the ALClass_FindComponent result for classID
// 0x564d5049). GetFadeLength / SetFadeLength dispatch to its vtable.
struct ALFadeComponent {
    const void* vtable = nullptr;  // @+0x00
};

// The "state" object returned by GetState (ALFadeImp vtable slot 75).
// GetFadeColor reads its ModelMat (@+0x70).
struct ALFadeState {
    const void* vtable = nullptr;   // @+0x00
    ModelMat*   modelMat = nullptr; // @+0x70
};

// The scene holder (imp->+0x38). GetScene reads its sceneID (@+0x874) and
// lazy-inits via vtable[0].
struct ALSceneHolder {
    const void* vtable = nullptr;  // @+0x00 (lazy init at slot 0)
    uint32_t    sceneID = 0;       // @+0x874
};

// The screen holder (ModelMat->screenHolder @+0x18). GetScreen reads its
// screenID (@+0x128) and lazy-inits via vtable[0].
struct ALScreenHolder {
    const void* vtable = nullptr;  // @+0x00 (lazy init at slot 0)
    uint32_t    screenID = 0;      // @+0x128
};

// ALFadeImp — the screen-fade updater implementation. It IS the model node's
// implementation (an ALNodeImp: modelMat @+0x70, ...) and the handle-manager
// owner (an ALUpdaterImp: the handle is @+0x90 in the 32-bit layout; the port
// inherits ALUpdaterImp::handle). The vtable is the object's first word in the
// 32-bit layout (@+0x00); the port re-abstracts it as a named field after the
// base (the behaviour — resolve the handle, then dispatch to the vtable slot —
// is what is preserved).
struct ALFadeImp : public ALUpdaterImp {
    const void* vtable = nullptr;    // @+0x00 (the ALFadeImp vtable)
    uint32_t  state = 0;             // @+0x14 (bit1=IsSleep; bits 7-9,30,11-14)
    void*     sceneHolder = nullptr; // @+0x38
    void*     owner = nullptr;       // @+0x3c
    int32_t   familyBits = 0;        // @+0x40
    uint32_t  id = 0;                // @+0x58
    void*     compList = nullptr;    // @+0x68 (the component list head)
    ModelMat* modelMat = nullptr;    // @+0x70
    // handle: inherited from ALUpdaterImp (@+0x90 in the 32-bit layout).
};

// The ALFade class statics (32-bit @0x73737aac).
struct ALFadeStatic {
    uint32_t  useCount = 0;          // @+0x00
    void*     singleton = nullptr;   // @+0x04
    uint32_t  exitFlag = 0;          // @+0x08 (Exit clears it)
    void*     systemClass = nullptr; // @+0x0c
    void*     dedupBase = nullptr;   // @+0x18 (the dedup pool base pointer)
    int32_t   dedupStride = 0;       // @+0x1c (the dedup pool stride)
    int32_t   dedupCount = 0;        // @+0x20 (the dedup pool count)
};
inline ALFadeStatic g_alFadeStatic;  // 0x73737aac

// The GetFadeColor default colour pointers (returned when there is no custom
// colour). The 32-bit addresses are preserved as the return values.
inline const void* g_alFadeDefaultColor  = reinterpret_cast<const void*>(0x7312cc);
inline const void* g_alFadeNoCustomColor = reinterpret_cast<const void*>(0x7311f0);

// The wait/yield function pointer (WaitTerminate tail-calls *(0x733458)).
inline void (*g_alWaitFunc)() = nullptr;  // 0x733458

// The class-descriptor pointer. The ORIGINAL dereferences 0x61e5fc and passes
// the VALUE to SystemClass_Create + InitRegister; the port models that value
// as a bindable global (the test sets it to a fixture pointer).
inline void* g_alFadeClassDescPtr = nullptr;  // *(0x61e5fc)

// The component-arg globals. The original passes *(0x7200fd14) [Init] and
// *(0x7200fd0c) [full ctor] to the component-init calls; the port models them
// as bindable globals (the test sets them).
inline void* g_alFadeCompArgInit = nullptr;  // *(0x7200fd14)
inline void* g_alFadeCompArgCtor = nullptr;  // *(0x7200fd0c)

// The default source draw (*(0x7300116c)) + the drawList global
// (*(0x73008110)) + the CreateOut divisor (*(0x7200edd0)) + the dedup pool
// pointer (the literal at 0x2a4290). All bindable (the test sets them).
inline void*     g_alFadeDefaultSrcDraw = nullptr;  // *(0x7300116c)
inline void*     g_alFadeDrawListGlobal = nullptr;  // *(0x73008110)
inline int32_t   g_alFadeOutDivisor     = 0;        // *(0x7200edd0)
inline void*     g_alFadeDedupPool      = nullptr;  // the 0x2a4290 literal

// The vtables (bound by the host / the byte-exact test).
inline const void* g_alFadeImpVtable    = nullptr;  // the ALFadeImp vtable
inline const void* g_alFadeDrawListVtable = nullptr; // the drawList vtable

// The CreateOut alpha-prop float (the vldr s0,[pc,#0xa0] literal at 0x2a4778).
// UNCERTAINTY: the literal value is not read from the binary; the test binds it.
inline float     g_alFadeOutAlphaFloat  = 1.0f;

// ══ Seams (declared here; defined in the host or the byte-exact test) ═════

// The ALUpdaterImp base-class methods (ALFade's Sleep/Awake/IsTotalSleep/
// Destroy node methods TAIL-CALL these). 0x24b938 / 0x24b974 / 0x24bfec /
// 0x24a374. The base-class state logic + their vtable calls live in the
// ALUpdaterImp class (not ALFade/ALFadeImp), so the port models them as seams.
inline void      ALUpdaterImp_Sleep(ALUpdaterImp* imp);
inline void      ALUpdaterImp_Awake(ALUpdaterImp* imp);
inline uint32_t  ALUpdaterImp_IsTotalSleep(ALUpdaterImp* imp);
inline void      ALUpdaterImp_Destroy(ALUpdaterImp* imp);
// The ALUpdaterImp base ctor (0x25754c) / base dtor (0x251bf4).
inline void ALUpdaterImp_BaseCtor(ALUpdaterImp* imp);
inline void ALUpdaterImp_BaseDtor(ALUpdaterImp* imp);

// ALClass_FindComponent(imp, classID, skip) — search imp's component list for
// a component of classID (skipping `skip` from the head). Returns the
// component (with its own vtable @+0) or nullptr. 0x255248.
inline ALFadeComponent* ALClass_FindComponent(const void* imp, uint32_t classID,
                                              uint32_t skip);

// The object factory (0x2b3938): (size, classDesc, classInfo, code) -> object.
inline void* ALObjectFactory(uint32_t size, uint32_t classDesc,
                             uint32_t classInfo, uint32_t code);
// SystemClass_Create (0x226ec8): create the system class for `desc`.
inline void* ALSystemClass_Create(void* desc);

// The named-method framework calls (the exact args are preserved).
inline void ALFade_InitCreateComp(void* comp, void* arg);            // 0x23bb54
inline void ALFade_InitRegister(void* systemClass, uint32_t code,
                                void* desc, uint32_t a, uint32_t b); // 0x375bd8
inline void ALFade_RegisterWithSystem(ALFadeImp* self, int32_t flag,
                                      const void* a3, int32_t a4);  // 0x250d30
inline void ALFade_InitStep1(void* imp, uint32_t code, void* arg5,
                             void* compArg);                         // 0x256fdc
inline void ALFade_InitStep2(void* imp, int32_t a);                  // 0x257648
inline void ALFade_InitStep3(void* imp, void* argBlock);             // 0x250914
inline void ALFade_SetScreenImp(void* imp, void* screenImp);         // 0x251688
inline void* ALFade_GetDrawCtx(void* imp);                           // 0x2d067c
inline void* ALFade_GetSrcDraw(void* imp);                           // 0x2f8544
inline void  ALFade_SetupSrcDraw(void* inner, int32_t a, void* rect,
                                 void* c1, void* c2);                // 0x2f9100
inline void* ALFade_AlphaProperty(void* imp, uint32_t alpha, uint32_t code,
                                  int32_t len, float s0, uint32_t stackArg); // 0x2b9b40
inline void  ALFade_LinkObjects(void* a, void* b);                   // 0x254ef8
inline void  ALFade_DrawListInit(void* obj, void* global, void* block,
                                 uint32_t a);                        // 0x2b85cc
inline void  ALFade_DrawListCreate();                                // 0x2bcad0
inline void  ALFade_CtorDedupInsert(void* pool, int32_t index, void* imp); // 0x246528
inline void* ALFade_CtorDedupAdd(void* pool);                        // 0x246028
inline uint32_t ALFade_EntryStep1(void* systemClass);                // 0x252070
inline void  ALFade_EntryRegister(void* systemClass, uint32_t a, uint32_t b,
                                  uint32_t c, uint32_t* block);      // 0x226f0c

// ══ ALFade node methods (the public API) ══════════════════════════════════
// Every method first resolves the imp handle through the ALUpdaterImp handle
// manager (al_updater.h). A null / stale handle resolves to nullptr.

// ALFade::Destroy (0x2a3bd4): resolve; if found, TAIL-CALL ALUpdaterImp::Destroy.
inline void ALFade_Destroy(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALUpdaterImp_Destroy(up);
}

// ALFade::GetFadeLength (0x2a3c0c): comp = FindComponent(imp, 0x564d5049, 0);
// TAIL-CALL comp->vtable[76](comp). Returns 0 if no imp / no comp.
inline int32_t ALFade_GetFadeLength(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    ALFadeComponent* comp = ALClass_FindComponent(up, 0x564d5049, 0);
    if (comp == nullptr) return 0;
    return VFuncO<int32_t (*)(ALFadeComponent*)>(comp->vtable, 76)(comp);
}

// ALFade::SetFadeLength (0x2a3c5c): comp = FindComponent(imp, 0x564d5049, 0);
// TAIL-CALL comp->vtable[77](comp, len).
inline void ALFade_SetFadeLength(ALFade* node, int32_t len) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeComponent* comp = ALClass_FindComponent(up, 0x564d5049, 0);
    if (comp == nullptr) return;
    VFuncO<void (*)(ALFadeComponent*, int32_t)>(comp->vtable, 77)(comp, len);
}

// ALFade::GetFadeColor (0x2a3cac):
//   no imp            -> g_alFadeDefaultColor (0x7312cc)
//   imp, no custom    -> g_alFadeNoCustomColor (0x7311f0)
//   imp, custom (S->flags bit 2) -> (void*)(S->customColor + 0x10)
// state = imp->vtable[75](imp,1); S = state->modelMat->S (MatStateS).
inline const void* ALFade_GetFadeColor(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return g_alFadeDefaultColor;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    ALFadeState* state =
        VFuncO<ALFadeState* (*)(ALFadeImp*, int32_t)>(imp->vtable, 75)(imp, 1);
    MatStateS* S = state->modelMat->S;  // ModelMat->+0x14
    if ((S->flags & 0x4u) != 0u) {  // bit 2 (0x2a3cf8: lsls #29 -> N = bit 2)
        return reinterpret_cast<const void*>(
            reinterpret_cast<const char*>(S->customColor) + 0x10);
    }
    return g_alFadeNoCustomColor;
}

// ALFade::SetFadeColor (0x2a3d0c): imp->vtable[75](imp,1) [GetState], then
// TAIL-CALL imp->vtable[107](imp, color).
inline void ALFade_SetFadeColor(ALFade* node, const void* color) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    VFuncO<void* (*)(ALFadeImp*, int32_t)>(imp->vtable, 75)(imp, 1);  // GetState
    VFuncO<void (*)(ALFadeImp*, const void*)>(imp->vtable, 107)(imp, color);
}

// ALFade::IsTerminated (0x2a3d54): comp = FindComponent(imp, 0x564d5049, 0);
// return (comp == 0) ? 1 : 0. (The original computes `clz(comp) >> 5`, which
// is 1 iff comp == 0.) No imp -> 1.
inline int32_t ALFade_IsTerminated(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 1;
    ALFadeComponent* comp = ALClass_FindComponent(up, 0x564d5049, 0);
    return (comp == nullptr) ? 1 : 0;
}

// ALFade::WaitTerminate (0x2a3d9c): loop { comp = FindComponent(imp,
// 0x564d5049, 0); if (!comp) return; g_alWaitFunc(); re-resolve the handle
// (the imp may have been cleared) }.
inline void ALFade_WaitTerminate(ALFade* node) {
    for (;;) {
        ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
        if (up == nullptr) return;
        ALFadeComponent* comp = ALClass_FindComponent(up, 0x564d5049, 0);
        if (comp == nullptr) return;  // terminated
        if (g_alWaitFunc != nullptr) g_alWaitFunc();  // *(0x733458)
    }
}

// ALFade::GetScene (0x2a3e08): holder = imp->sceneHolder (@+0x38);
// sceneID = holder->+0x874; if 0, holder->vtable[0](holder) [lazy init] and
// re-read. No imp -> 0.
inline uint32_t ALFade_GetScene(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    ALSceneHolder* holder = static_cast<ALSceneHolder*>(imp->sceneHolder);
    uint32_t sceneID = holder->sceneID;
    if (sceneID == 0) {
        VFuncO<void (*)(ALSceneHolder*)>(holder->vtable, 0)(holder);  // lazy init
        sceneID = holder->sceneID;
    }
    return sceneID;
}

// ALFade::SetScene (0x2a3e50): TAIL-CALL imp->vtable[61](imp, scene->imp).
// `scene` is a node-like object whose imp is @+0x04 (the ALNode convention).
inline void ALFade_SetScene(ALFade* node, void* scene) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    const void* sceneImp = *reinterpret_cast<void**>(static_cast<char*>(scene) + 4);
    VFuncO<void (*)(ALFadeImp*, const void*)>(imp->vtable, 61)(imp, sceneImp);
}

// ALFade::SetFamilyBits (0x2a3e8c): TAIL-CALL imp->vtable[62](imp, bits).
inline void ALFade_SetFamilyBits(ALFade* node, int32_t bits) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    VFuncO<void (*)(ALFadeImp*, int32_t)>(imp->vtable, 62)(imp, bits);
}

// ALFade::GetFamilyBits (0x2a3ec4): return imp->familyBits (@+0x40). No imp -> 0.
inline int32_t ALFade_GetFamilyBits(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    return imp->familyBits;
}

// ALFade::Sleep (0x2a3efc): TAIL-CALL ALUpdaterImp::Sleep (0x24b938).
inline void ALFade_Sleep(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALUpdaterImp_Sleep(up);
}

// ALFade::Awake (0x2a3f34): TAIL-CALL ALUpdaterImp::Awake (0x24b974).
inline void ALFade_Awake(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALUpdaterImp_Awake(up);
}

// ALFade::IsSleep (0x2a3f6c): return (imp->state bit 1). No imp -> 0.
inline int32_t ALFade_IsSleep(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    return (imp->state >> 1) & 1u;
}

// ALFade::IsTotalSleep (0x2a3fa8): TAIL-CALL ALUpdaterImp::IsTotalSleep
// (0x24bfec). No imp -> 0.
inline uint32_t ALFade_IsTotalSleep(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    return ALUpdaterImp_IsTotalSleep(up);
}

// ALFade::GetDrawPrio (0x2a3fe4): NOTE the original ABI is (out, node) — r0 is
// the out pointer, r1 the node. *out = (imp->modelMat->drawPrioIdx) << 4, or 0
// if no imp. drawPrioIdx is the ushort @ModelMat+0x06 (not modelled in
// al_node.h's minimal ModelMat, so read at the 32-bit offset, cf. al_model_draw.h).
inline void ALFade_GetDrawPrio(int32_t* out, ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) { *out = 0; return; }
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    const uint16_t prioIdx = *reinterpret_cast<const uint16_t*>(
        reinterpret_cast<const char*>(imp->modelMat) + 0x6);
    *out = static_cast<int32_t>(prioIdx) << 4;
}

// ALFade::SetDrawPrio (0x2a4024): the original ABI is (node, int* value) — it
// dereferences `value`, then CALLS imp->vtable[101](imp, &localCopy) with a
// pointer to a stack copy of *value.
inline void ALFade_SetDrawPrio(ALFade* node, int32_t* value) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    int32_t local = *value;  // 0x2a4054: r2 = *(r1); the value is copied
    VFuncO<void (*)(ALFadeImp*, int32_t*)>(imp->vtable, 101)(imp, &local);
}

// ALFade::GetScreen (0x2a406c): holder = imp->modelMat->screenHolder (@+0x18);
// screenID = holder->+0x128; if 0, holder->vtable[0](holder) [lazy init] and
// re-read. No imp -> 0.
inline uint32_t ALFade_GetScreen(ALFade* node) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return 0;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    ALScreenHolder* holder =
        static_cast<ALScreenHolder*>(imp->modelMat->screenHolder);
    uint32_t screenID = holder->screenID;
    if (screenID == 0) {
        VFuncO<void (*)(ALScreenHolder*)>(holder->vtable, 0)(holder);  // lazy init
        screenID = holder->screenID;
    }
    return screenID;
}

// ALFade::SetScreen (0x2a40b8): TAIL-CALL imp->vtable[103](imp, screen->imp).
// `screen` is a node-like object whose imp is @+0x04.
inline void ALFade_SetScreen(ALFade* node, void* screen) {
    ALUpdaterImp* up = ALUpdaterImp::resolve(node->imp);
    if (up == nullptr) return;
    ALFadeImp* imp = static_cast<ALFadeImp*>(up);
    const void* screenImp = *reinterpret_cast<void**>(static_cast<char*>(screen) + 4);
    VFuncO<void (*)(ALFadeImp*, const void*)>(imp->vtable, 103)(imp, screenImp);
}

// ══ ALFadeImp named methods ═══════════════════════════════════════════════

// ALFadeImp::Init (0x2a3b3c): the lazy class-init (idempotent). Creates the
// 44-byte fade component + the system class on first call.
inline void ALFadeImp_Init() {
    if (g_alFadeStatic.singleton != nullptr) return;  // already inited
    void* comp = ALObjectFactory(0x2c, 0x445298, 0x48a858, 0x227);  // 0x2b3938
    ALFade_InitCreateComp(comp, g_alFadeCompArgInit);  // 0x23bb54, *(0x7200fd14)
    g_alFadeStatic.singleton = comp;
    if (g_alFadeStatic.systemClass == nullptr) {
        g_alFadeStatic.systemClass =
            ALSystemClass_Create(g_alFadeClassDescPtr);  // 0x226ec8
    }
    ALFade_InitRegister(g_alFadeStatic.systemClass, 0x2a489d,
                        g_alFadeClassDescPtr, 0, 0);  // 0x375bd8
}

// ALFadeImp::Exit (0x2a3ad8): singleton->vtable[4](singleton); exitFlag = 0.
inline void ALFadeImp_Exit() {
    ALFadeImp* singleton = static_cast<ALFadeImp*>(g_alFadeStatic.singleton);
    VFuncO<void (*)(ALFadeImp*)>(singleton->vtable, 4)(singleton);
    g_alFadeStatic.exitFlag = 0;
}

// ALFadeImp::~ALFadeImp (0x2a3af0): reset the vtable; useCount--; base dtor.
inline void ALFadeImp_Dtor(ALFadeImp* self) {
    self->vtable = g_alFadeImpVtable;  // the reset (base) vtable
    g_alFadeStatic.useCount--;
    ALUpdaterImp_BaseDtor(self);
}

// ALFadeImp::GetStaticSystemClassID (0x2a40f4): return the system class,
// creating it (0x226ec8) on first use.
inline void* ALFadeImp_GetStaticSystemClassID() {
    if (g_alFadeStatic.systemClass != nullptr)
        return g_alFadeStatic.systemClass;
    g_alFadeStatic.systemClass = ALSystemClass_Create(g_alFadeClassDescPtr);
    return g_alFadeStatic.systemClass;
}

// ALFadeImp::Entry (0x2a4114): ensure the system class, then register the
// update func / prio with the system class.
inline void ALFadeImp_Entry() {
    void* systemClass = g_alFadeStatic.systemClass;
    if (systemClass == nullptr) {
        systemClass = ALSystemClass_Create(g_alFadeClassDescPtr);  // 0x226ec8
        g_alFadeStatic.systemClass = systemClass;
    }
    uint32_t x = ALFade_EntryStep1(systemClass);  // 0x252070
    uint32_t block[4] = {x, 0, 0, 0};
    ALFade_EntryRegister(systemClass, 0x2a3b3d, 0x2a3ad9, 0, block);  // 0x226f0c
}

// ALFadeImp::ALFadeImp (0x2a4164, the basic ctor): base ctor + stamp the
// vtable + handle = 0 + useCount++ + RegisterWithSystem.
inline ALFadeImp* ALFadeImp_CtorBasic(ALFadeImp* self) {
    ALUpdaterImp_BaseCtor(self);          // 0x25754c
    self->handle = 0;                     // @+0x90 (inherited ALUpdaterImp::handle)
    self->vtable = g_alFadeImpVtable;     // @+0x00
    g_alFadeStatic.useCount++;            // useCount = useCount + 1
    ALFade_RegisterWithSystem(self, 1,
        reinterpret_cast<void*>(g_alFadeStatic.useCount), 0); // 0x250d30
    return self;
}

// ALFadeImp::ALFadeImp (0x2a41a0, the full-init ctor): InitStep1/2/3
// + SetScreenImp (if arg3) + vtable[76] + the dedup pool (replace or add).
// NOTE: the full ctor does NOT call the ALUpdaterImp base ctor (0x25754c);
// Args: (this, arg2 [ptr to the pColor value], arg3 [screenImp], arg4, arg5).
inline ALFadeImp* ALFadeImp_CtorFull(ALFadeImp* self, void* arg2, void* arg3,
                                     uint32_t arg4, void* arg5) {
    ALFade_InitStep1(self, arg4, arg5, g_alFadeCompArgCtor);  // 0x256fdc
    self->handle = 0;
    self->vtable = g_alFadeImpVtable;
    g_alFadeStatic.useCount++;
    ALFade_RegisterWithSystem(self, 1, self->vtable,
                              static_cast<int32_t>(g_alFadeStatic.useCount)); // 0x250d30
    ALFade_InitStep2(self, 1);            // 0x257648
    uint32_t block = *static_cast<uint32_t*>(arg2);  // *arg2
    ALFade_InitStep3(self, &block);       // 0x250914
    void* screen = arg3;
    if (screen != nullptr) {
        ALFade_SetScreenImp(self, arg3);  // 0x251688
    } else {
        screen = g_alFadeDefaultSrcDraw;  // *(0x7300116c)
    }
    VFuncO<void (*)(ALFadeImp*, int32_t)>(self->vtable, 76)(self, 1);  // 0x2a420e
    // The dedup pool: search for an existing imp with the same (prioIdx<<4,
    // screen); if found, replace (insert + destroy the old), else add new.
    int32_t count = g_alFadeStatic.dedupCount;
    if (count != 0) {
        char* base = static_cast<char*>(g_alFadeStatic.dedupBase);
        int32_t stride = g_alFadeStatic.dedupStride;
        for (int32_t index = 0; index < count; index++) {
            void* oldImp = *reinterpret_cast<void**>(base + stride * index);
            ModelMat* oldMat =
                reinterpret_cast<ModelMat*>(
                    reinterpret_cast<char*>(oldImp) + 0x70);
            const uint16_t oldPrioIdx = *reinterpret_cast<const uint16_t*>(
                reinterpret_cast<const char*>(oldMat) + 0x6);
            if (static_cast<uint32_t>(block) !=
                (static_cast<uint32_t>(oldPrioIdx) << 4))
                continue;
            void* oldScreen = *reinterpret_cast<void**>(
                reinterpret_cast<char*>(oldMat) + 0x18);
            if (screen != oldScreen) continue;
            ALFade_CtorDedupInsert(g_alFadeDedupPool, index, self);  // 0x246528
            ALUpdaterImp_Destroy(static_cast<ALUpdaterImp*>(oldImp)); // 0x24a374
            return self;
        }
    }
    void* slot = ALFade_CtorDedupAdd(g_alFadeDedupPool);  // 0x246028
    *reinterpret_cast<void**>(slot) = self;  // str r8,[r0,#0x0]
    return self;
}

// ── CreateIn / CreateOut (0x2a4294 / 0x2a44ec) ─────────────────────────────
// Both share the same body; they differ in: the factory 4th arg (0x1eb In /
// 0x20f Out), CreateOut's extra imp->vtable[106](imp, s0) call, and the
// drawList +0x3c value (In: fadeLength+2; Out: round(16/(divisor>>12))+fadeLength).
namespace detail {
// The shared CreateIn/Out body. `factoryCode` is the 4th factory arg.
// `isOut` selects the CreateOut-specific vtable[106] call. `drawListEnd`
// computes the drawList +0x3c value.
inline ALFadeImp* alFadeCreateBody(ALFadeImp* self, void* drawList,
                                   int32_t fadeLength, const void* pColor,
                                   void* srcDraw, uint32_t factoryCode,
                                   bool isOut,
                                   int32_t (*drawListEnd)(int32_t len)) {
    uint32_t pColorVal = *static_cast<const uint32_t*>(pColor);  // ldr r3,[r3]
    void* drawCtx = ALFade_GetDrawCtx(self);                     // 0x2d067c
    ALFadeImp* imp = static_cast<ALFadeImp*>(
        ALObjectFactory(0x94, 0x455770, 0x48a858, factoryCode)); // 0x2b3938
    ALFadeImp_CtorFull(imp, &pColorVal, srcDraw, 0x254f1, drawCtx); // 0x2a41a0
    if (srcDraw == nullptr) srcDraw = g_alFadeDefaultSrcDraw;      // *(0x7300116c)
    void* srcDrawObj = ALFade_GetSrcDraw(imp);                     // 0x2f8544
    void* inner = *reinterpret_cast<void**>(
        reinterpret_cast<char*>(srcDrawObj) + 0x70);               // +0x70
    VFuncO<void (*)(void*)>(*reinterpret_cast<const void* const**>(inner), 31)(inner);
    // The 4-int16 rect (srcDraw+0xa0..+0xa6) -> floats, with the flag-gated
    // adjust (if byte+0xe4 && !byte+0xe5: buf[0]-=s8, buf[1]-=s9,
    // buf[1+1]+=s10, buf[3]+=s11 from srcDraw+0x110..+0x11c).
    float rect[4];
    const char* s = static_cast<const char*>(srcDraw);
    rect[0] = static_cast<float>(*reinterpret_cast<const int16_t*>(s + 0xa0));
    rect[1] = static_cast<float>(*reinterpret_cast<const int16_t*>(s + 0xa2));
    rect[2] = static_cast<float>(*reinterpret_cast<const int16_t*>(s + 0xa4));
    rect[3] = static_cast<float>(*reinterpret_cast<const int16_t*>(s + 0xa6));
    if (s[0xe4] != 0 && s[0xe5] == 0) {
        const float* d = reinterpret_cast<const float*>(s + 0x110);
        rect[0] -= d[0];
        rect[1] -= d[1];
        rect[2] += d[2];
        rect[3] += d[3];
    }
    ALFade_SetupSrcDraw(inner, 1, rect,
                        reinterpret_cast<void*>(0x730012dc),
                        reinterpret_cast<void*>(0x73001324));      // 0x2f9100
    VFuncO<void (*)(void*)>(*reinterpret_cast<const void* const**>(inner), 32)(inner);
    VFuncO<void (*)(void*, int32_t)>(
        *reinterpret_cast<const void* const**>(srcDrawObj), 76)(srcDrawObj, 1);
    VFuncO<void (*)(void*, void*)>(
        *reinterpret_cast<const void* const**>(srcDrawObj), 77)(srcDrawObj, imp);
    VFuncO<void (*)(ALFadeImp*, void*)>(imp->vtable, 72)(imp, srcDrawObj);
    VFuncO<void (*)(void*)>(
        *reinterpret_cast<const void* const**>(srcDrawObj), 4)(srcDrawObj);
    VFuncO<void (*)(void*, void*)>(
        *reinterpret_cast<const void* const**>(srcDrawObj), 107)(srcDrawObj, self);
    // The conditional Alpha property.
    if (fadeLength != 0) {
        if (isOut)  // CreateOut only: imp->vtable[106](imp, s0)
            VFuncO<void (*)(ALFadeImp*, float)>(imp->vtable, 106)(imp,
                                                                  g_alFadeOutAlphaFloat);
        uint32_t alphaOut = 0;  // sp+0xc: the vtable[24] out-param
        VFuncO<void (*)(ALFadeImp*, void*, uint32_t*, int32_t)>(imp->vtable, 24)(
            imp, reinterpret_cast<void*>(0x44e480), &alphaOut, -1);  // Alpha prop
        void* result = ALFade_AlphaProperty(imp, alphaOut, 0x494c,
                                            fadeLength, 1.0f, 1);  // 0x2b9b40
        uint32_t slot = 0x20000;  // [sp+0xc] = 0x20000 (the slot is re-used)
        VFuncO<void (*)(void*, uint32_t*, uint32_t)>(
            *reinterpret_cast<const void* const**>(result), 87)(
            result, &slot, 0x20000);
        ALFade_LinkObjects(imp, result);  // 0x254ef8
    }
    // The conditional draw list.
    if (drawList != nullptr) {
        void* global = g_alFadeDrawListGlobal;  // *(0x73008110)
        if (global == nullptr) ALFade_DrawListCreate();  // 0x2bcad0
        int32_t end = drawListEnd(fadeLength);
        void* listObj =
            ALObjectFactory(0x44, 0x44fe4c, 0x48a858, 0x673);  // 0x2b3938
        ALFade_DrawListInit(listObj, g_alFadeDrawListGlobal, nullptr, 0xe0000);
        char* lo = static_cast<char*>(listObj);
        uint8_t b = static_cast<uint8_t>(lo[0x30]);
        b = static_cast<uint8_t>((b & ~0x10u) | 0x10u);  // set bit 4
        lo[0x30] = static_cast<char>(b);
        *reinterpret_cast<void**>(lo + 0x3c) = reinterpret_cast<void*>(end);
        *reinterpret_cast<void**>(lo + 0x40) = nullptr;
        *reinterpret_cast<void**>(lo + 0x00) =
            const_cast<void*>(g_alFadeDrawListVtable);
        ALFade_LinkObjects(imp, listObj);  // 0x254ef8
    }
    return imp;
}
}  // namespace detail

// ALFadeImp::CreateIn (0x2a4294).
inline ALFadeImp* ALFadeImp_CreateIn(ALFadeImp* self, void* drawList,
                                     int32_t fadeLength, const void* pColor,
                                     void* srcDraw) {
    return detail::alFadeCreateBody(self, drawList, fadeLength, pColor, srcDraw,
                                    0x1eb, false,
                                    [](int32_t len) { return len + 2; });
}

// ALFadeImp::CreateOut (0x2a44ec).
inline ALFadeImp* ALFadeImp_CreateOut(ALFadeImp* self, void* drawList,
                                      int32_t fadeLength, const void* pColor,
                                      void* srcDraw) {
    return detail::alFadeCreateBody(self, drawList, fadeLength, pColor, srcDraw,
                                    0x20f, true,
                                    [](int32_t len) {
                                        // round(16.0f / (g_alFadeOutDivisor >> 12)) + len
                                        float d = static_cast<float>(
                                            g_alFadeOutDivisor >> 12);
                                        float x = 16.0f / d;
                                        x += (x < 0.0f) ? -0.5f : 0.5f;  // ite mi/pl
                                        return static_cast<int32_t>(x) + len;
                                    });
}

}}}  // namespace dgf::gfx::al
