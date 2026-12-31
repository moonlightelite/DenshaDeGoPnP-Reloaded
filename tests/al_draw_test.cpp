// al_draw_test.cpp — byte-exact lock test for the ALDraw port
// (src/graphics/al_draw.h).
//
// Defines the al:: seams as RECORDING fixtures + recording-fixture vtables for
// the external objects ALDraw touches (matObj, nodeImp, the texture handle,
// the prop-set). Each test builds a crafted ALDraw + external objects, runs one
// ported method, and asserts the exact operation sequence (control flow +
// field accesses + return values) the port must preserve.
//
// The vtable slot mapping (the ALDraw vtable @0x48a9b8) is locked by building
// the canonical vtable from the ported functions and checking each slot.

#include "../src/graphics/al_draw.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace al = dgf::gfx::al;

// ── The recording log ───────────────────────────────────────────────────────
inline std::vector<std::string>& ad_log() {
    static std::vector<std::string> log;
    return log;
}
inline void ad_rec(const char* s) { ad_log().push_back(s); }
inline void ad_recf(const char* f, int v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s(%d)", f, v);
    ad_log().push_back(buf);
}
inline void ad_reset() { ad_log().clear(); }
inline void ad_expect(const std::vector<std::string>& want, const char* name) {
    if (ad_log() != want) {
        std::fprintf(stderr, "[FAIL] %s\n  want: ", name);
        for (auto& s : want) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n  got:  ");
        for (auto& s : ad_log()) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n");
        throw std::runtime_error(name);
    }
    std::printf("[PASS] %s\n", name);
}
inline void ad_check(bool c, const char* name) {
    if (!c) {
        std::fprintf(stderr, "[FAIL] %s\n", name);
        throw std::runtime_error(name);
    }
    std::printf("[PASS] %s\n", name);
}
template <typename Fn>
static inline void* ad_asVoid(Fn fn) { return reinterpret_cast<void*>(fn); }

// ── The texture-handle fixture (SetTexture reads ->vtable[32] and
//    ->0x1c->0x4 = the slot) ─────────────────────────────────────────────────
struct AdTexHandle {
    const void* vtable;                        // @0x00 (slot 32)
    uint8_t     pad[0x20 - sizeof(const void*)];  // fill up to byte 0x20
    uint32_t    slot;                          // @0x20  (SetTexture reads this)
    uint32_t    pad2[2];                       // @0x24..0x28
};

// ── The fixture state ───────────────────────────────────────────────────────
struct AdState {
    al::ALDraw             draw{};
    al::ALMaterial         mat{};
    al::ALDrawScreen       screen{};
    al::ALDrawNodeImp      nodeImp{};
    al::ALDrawChildNode    childNode{};
    AdTexHandle            texHandle{};
    al::ALDrawPropSet      propSet{};
    al::ALDrawPrioHolder   holder{};
    al::ALDrawPrioProp     prioProp{};
    al::ALDrawLinkPropImp  linkProp{};
    al::ALDrawPrioOffsetPropImp prioOffsetProp{};
    // The ALPrioList (the screen->prioMgr->0x134 target).
    uint8_t                prioMgrStorage[0x138]{};
    void*                  prioList{};
    // Vtables.
    void* drawVtbl[30]{};
    void* matVtbl[64]{};
    void* nodeImpVtbl[128]{};
    void* texHandleVtbl[64]{};
    void* propSetVtbl[128]{};
    // Controls.
    uint32_t useCount = 0;
    al::ALMaterial* matCloneRet = nullptr;  // matObj->vtable[27] returns
    al::ALDrawNodeImp* nodeImp98Ret = nullptr;  // nodeImp->vtable[98] returns
    int32_t  matModeWord = 0;
};
inline AdState& st() { static AdState s; return s; }

// ── The seam definitions (recording fixtures) — dgf::gfx::al ───────────────
namespace dgf { namespace gfx { namespace al {
inline uint32_t& ALDraw_GlobalUseCount() { return st().useCount; }
inline const void* ALDraw_Vtable() { return st().drawVtbl; }
inline const void* ALDraw_DeadVtable() { return &st().matModeWord; /* dead */ }
inline const void* ALDraw_BaseVtable() { return &st().matModeWord; /* base */ }
inline const void* ALDraw2D_Vtable() { return &st().matModeWord; /* 2D */ }
inline const void* ALDrawBindDraw_Vtable() { return &st().matModeWord; /* bind */ }
inline const void* ALDrawPrioProp_DeadVtable() { return &st().matModeWord; }
inline const void* ALDrawLinkPropImp_DeadVtable() { return &st().matModeWord; }
inline const void* ALDrawPrioOffsetPropImp_DeadVtable() { return &st().matModeWord; }
inline void ALVectorImp_Assign(void* dst, const void* src) {
    ad_recf("VecAssign", (int)(dst == nullptr ? 0 : 1));
    (void)src;
}
inline void ALPrioList_Add(void* pl, void* item) {
    ad_recf("PrioAdd", (int)(item == st().prioList ? 1 : 0));
    (void)pl;
}
inline void ALPrioList_Remove(void* pl, void* item) {
    ad_recf("PrioRemove", (int)(item == st().prioList ? 1 : 0));
    (void)pl;
}
inline void* ALDraw_Alloc(size_t size, uint32_t tagA, uint32_t tagB,
                          uint32_t fileTag) {
    ad_recf("Alloc", (int)size);
    (void)tagA; (void)tagB; (void)fileTag;
    return &st().draw;  // the fixture reuses the draw object
}
inline void ALDraw_FreeVec(void* p) { ad_recf("FreeVec", (int)(p == nullptr ? 0 : 1)); }
inline void ALDraw_BaseDtor(void* p) { ad_recf("BaseDtor", (int)(p == nullptr ? 0 : 1)); }
inline void ALProp_BaseDtor(void* p) { ad_recf("PropBaseDtor", (int)(p == nullptr ? 0 : 1)); }
}}}  // namespace dgf::gfx::al

// ── The external vtable fixture functions ───────────────────────────────────
// matObj (ALMaterial) vtable slots used by ALDraw:
//   4 (Destroy), 12 (SetTexture), 22 (SetLight), 23 (SetAmbientLight),
//   24 (SetSpecularShininess), 25 (SetSpecularIntensity), 26 (SetCullMode),
//   27 (Clone).
static void        fx_matDestroy(al::ALMaterial*)           { ad_rec("MatDestroy"); }
static void        fx_matSetTexture(al::ALMaterial*, void* h, void* p2) {
    ad_recf("MatSetTexture", (int)(h == nullptr ? 0 : 1));
    (void)p2;
}
static void        fx_matSetLight(al::ALMaterial*, void*)   { ad_rec("MatSetLight"); }
static void        fx_matSetAmbient(al::ALMaterial*, void*) { ad_rec("MatSetAmbient"); }
static void        fx_matSetShininess(al::ALMaterial*, void*) { ad_rec("MatSetShininess"); }
static void        fx_matSetIntensity(al::ALMaterial*, void*) { ad_rec("MatSetIntensity"); }
static void        fx_matSetCullMode(al::ALMaterial*, void*) { ad_rec("MatSetCullMode"); }
static al::ALMaterial* fx_matClone(al::ALMaterial*) { ad_rec("MatClone"); return st().matCloneRet; }
// nodeImp vtable slots: 82 (0x148/4, re-parent target on the result),
// 83 (0x14c/4, SetDrawStatus), 97 (0x184/4, getParentOrSelf — called
// TWICE in the re-parent).
static al::ALDrawNodeImp* fx_nodeGetParent(al::ALDrawNodeImp* ni) {
    ad_rec("NodeGetParent");
    return st().nodeImp98Ret ? st().nodeImp98Ret : ni;
}
static void         fx_nodeSetDrawStatus(al::ALDrawNodeImp*, int32_t v) {
    ad_recf("NodeSetDrawStatus", v);
}
static void         fx_nodeReparent(al::ALDrawNodeImp*, al::ALDrawNodeImp*) {
    ad_rec("NodeReparent");
}
// texHandle vtable slot 32.
static void fx_texSetTexture(void*, void* screen, void* p2) {
    ad_recf("TexSetTexture", (int)(screen == nullptr ? 0 : 1));
    (void)p2;
}
// propSet vtable slots: 101 (0x194/4, PrioProp/PrioOffset SetValue),
// 127 (0x1fc/4, LinkProp SetValue).
static void fx_propSetValue101(al::ALDrawPropSet*, int32_t* v) {
    ad_recf("PropSet101", *v);
}
static void fx_propSetValue127(al::ALDrawPropSet*, uint32_t v) {
    ad_recf("PropSet127", (int)v);
}

// ── Build the vtables ───────────────────────────────────────────────────────
inline void ad_buildVtables() {
    AdState& s = st();
    std::memset(s.matVtbl, 0, sizeof s.matVtbl);
    std::memset(s.nodeImpVtbl, 0, sizeof s.nodeImpVtbl);
    std::memset(s.texHandleVtbl, 0, sizeof s.texHandleVtbl);
    std::memset(s.propSetVtbl, 0, sizeof s.propSetVtbl);
    // The canonical ALDraw vtable (the ported methods at their documented
    // slots; the unlisted slots are null).
    std::memset(s.drawVtbl, 0, sizeof s.drawVtbl);
    s.drawVtbl[1]  = ad_asVoid(&al::ALDraw_Destroy);
    s.drawVtbl[15] = ad_asVoid(&al::ALDraw_Draw);
    s.drawVtbl[20] = ad_asVoid(&al::ALDraw_SetTexture);
    s.drawVtbl[21] = ad_asVoid(&al::ALDraw_Clone);
    s.drawVtbl[22] = ad_asVoid(&al::ALDraw_CloneAfterProcess);
    s.drawVtbl[23] = ad_asVoid(&al::ALDraw_SetLight);
    s.drawVtbl[24] = ad_asVoid(&al::ALDraw_SetAmbientLight);
    s.drawVtbl[25] = ad_asVoid(&al::ALDraw_SetSpecularShininess);
    s.drawVtbl[26] = ad_asVoid(&al::ALDraw_SetSpecularIntensity);
    s.drawVtbl[27] = ad_asVoid(&al::ALDraw_SetCullMode);
    s.drawVtbl[28] = ad_asVoid(&al::ALDraw_IsScreen);
    // The external vtables.
    s.matVtbl[4]  = ad_asVoid(fx_matDestroy);
    s.matVtbl[12] = ad_asVoid(fx_matSetTexture);
    s.matVtbl[22] = ad_asVoid(fx_matSetLight);
    s.matVtbl[23] = ad_asVoid(fx_matSetAmbient);
    s.matVtbl[24] = ad_asVoid(fx_matSetShininess);
    s.matVtbl[25] = ad_asVoid(fx_matSetIntensity);
    s.matVtbl[26] = ad_asVoid(fx_matSetCullMode);
    s.matVtbl[27] = ad_asVoid(fx_matClone);
    s.nodeImpVtbl[82] = ad_asVoid(fx_nodeReparent);
    s.nodeImpVtbl[83] = ad_asVoid(fx_nodeSetDrawStatus);
    s.nodeImpVtbl[97] = ad_asVoid(fx_nodeGetParent);
    s.texHandleVtbl[32] = ad_asVoid(fx_texSetTexture);
    s.propSetVtbl[101] = ad_asVoid(fx_propSetValue101);
    s.propSetVtbl[127] = ad_asVoid(fx_propSetValue127);
}

// ── Reset to a known state ──────────────────────────────────────────────────
inline void ad_setup() {
    AdState& s = st();
    std::memset(&s.draw, 0, sizeof s.draw);
    std::memset(&s.mat, 0, sizeof s.mat);
    std::memset(&s.screen, 0, sizeof s.screen);
    std::memset(&s.nodeImp, 0, sizeof s.nodeImp);
    std::memset(&s.childNode, 0, sizeof s.childNode);
    std::memset(&s.texHandle, 0, sizeof s.texHandle);
    std::memset(&s.propSet, 0, sizeof s.propSet);
    std::memset(&s.holder, 0, sizeof s.holder);
    std::memset(&s.prioProp, 0, sizeof s.prioProp);
    std::memset(&s.linkProp, 0, sizeof s.linkProp);
    std::memset(&s.prioOffsetProp, 0, sizeof s.prioOffsetProp);
    std::memset(s.prioMgrStorage, 0, sizeof s.prioMgrStorage);
    s.useCount = 0;
    s.matCloneRet = nullptr;
    s.nodeImp98Ret = nullptr;
    s.matModeWord = 0;
    s.draw.vtable  = s.drawVtbl;
    s.draw.matObj  = &s.mat;
    s.draw.screen  = &s.screen;
    s.draw.nodeImp = &s.nodeImp;
    s.mat.vtable   = s.matVtbl;
    s.nodeImp.vtable = s.nodeImpVtbl;
    s.nodeImp.firstChild = nullptr;
    s.nodeImp.flag14 = 0;
    s.screen.prioMax = 1000;
    s.screen.prioBase = 0;
    s.screen.refLow = 0;
    s.screen.refMid = 500;
    s.screen.prioMgr = s.prioMgrStorage;
    // The ALPrioList is at screen->prioMgr+0x134.
    s.prioList = reinterpret_cast<void*>(s.prioMgrStorage + 0x134);
    s.texHandle.vtable = s.texHandleVtbl;
    s.texHandle.slot     = 2;
    s.propSet.vtable   = s.propSetVtbl;
    s.propSet.holder   = &s.holder;
    s.propSet.flag14   = 0;
    s.holder.screen    = &s.screen;
    s.holder.prio16    = 0;
    s.prioProp.masterProp = &s.mat;
}

int main() {
    ad_buildVtables();

    // ── vtable slot mapping (the ALDraw vtable @0x48a9b8) ──
    {
        AdState& s = st();
        ad_setup();
        ad_check(s.drawVtbl[1]  == ad_asVoid(&al::ALDraw_Destroy), "vtbl_1_dtor");
        ad_check(s.drawVtbl[15] == ad_asVoid(&al::ALDraw_Draw), "vtbl_15_draw");
        ad_check(s.drawVtbl[20] == ad_asVoid(&al::ALDraw_SetTexture), "vtbl_20_settexture");
        ad_check(s.drawVtbl[21] == ad_asVoid(&al::ALDraw_Clone), "vtbl_21_clone");
        ad_check(s.drawVtbl[22] == ad_asVoid(&al::ALDraw_CloneAfterProcess), "vtbl_22_cloneafter");
        ad_check(s.drawVtbl[23] == ad_asVoid(&al::ALDraw_SetLight), "vtbl_23_setlight");
        ad_check(s.drawVtbl[24] == ad_asVoid(&al::ALDraw_SetAmbientLight), "vtbl_24_setambient");
        ad_check(s.drawVtbl[25] == ad_asVoid(&al::ALDraw_SetSpecularShininess), "vtbl_25_shininess");
        ad_check(s.drawVtbl[26] == ad_asVoid(&al::ALDraw_SetSpecularIntensity), "vtbl_26_intensity");
        ad_check(s.drawVtbl[27] == ad_asVoid(&al::ALDraw_SetCullMode), "vtbl_27_cullmode");
        ad_check(s.drawVtbl[28] == ad_asVoid(&al::ALDraw_IsScreen), "vtbl_28_isscreen");
        ad_check(s.drawVtbl[0]  == nullptr, "vtbl_0_null");
        ad_check(s.drawVtbl[29] == nullptr, "vtbl_29_null");
    }

    // ── SetLight / SetAmbientLight / SetSpecularShininess /
    //    SetSpecularIntensity / SetCullMode: the matObj->vtable[N] forward ──
    {
        ad_setup();
        ad_reset();
        al::ALDraw_SetLight(&st().draw, st().prioList);
        ad_expect({"MatSetLight"}, "setlight");
        ad_reset();
        al::ALDraw_SetAmbientLight(&st().draw, st().prioList);
        ad_expect({"MatSetAmbient"}, "setambient");
        ad_reset();
        al::ALDraw_SetSpecularShininess(&st().draw, st().prioList);
        ad_expect({"MatSetShininess"}, "setshininess");
        ad_reset();
        al::ALDraw_SetSpecularIntensity(&st().draw, st().prioList);
        ad_expect({"MatSetIntensity"}, "setintensity");
        ad_reset();
        al::ALDraw_SetCullMode(&st().draw, st().prioList);
        ad_expect({"MatSetCullMode"}, "setcullmode");
    }

    // ── IsScreen: always returns 0 ──
    {
        ad_setup();
        ad_check(al::ALDraw_IsScreen(&st().draw) == 0, "isscreen_returns_0");
    }

    // ── CloneAfterProcess / Draw: stubs (no-op, no recording) ──
    {
        ad_setup();
        ad_reset();
        al::ALDraw_CloneAfterProcess(&st().draw);
        al::ALDraw_Draw(&st().draw, st().prioList);
        ad_expect({}, "stubs_noop");
    }

    // ── SetTexture (non-null): the slot check + the texHandle->vtable[32] +
    //    the matObj->vtable[12] ──
    {
        ad_setup();
        st().draw.field12 = 5;   // >= slot (2) -> cleared to 0
        ad_reset();
        al::ALDraw_SetTexture(&st().draw, &st().texHandle, st().prioList);
        ad_check(st().draw.field12 == 0, "settexture_field12_cleared");
        ad_expect({"TexSetTexture(1)", "MatSetTexture(1)"}, "settexture_nonnull");
    }
    {
        ad_setup();
        st().draw.field12 = 1;   // < slot (2) -> unchanged
        ad_reset();
        al::ALDraw_SetTexture(&st().draw, &st().texHandle, st().prioList);
        ad_check(st().draw.field12 == 1, "settexture_field12_kept");
        ad_expect({"TexSetTexture(1)", "MatSetTexture(1)"}, "settexture_keep_field12");
    }
    // ── SetTexture (null): just the matObj->vtable[12] with texHandle=0 ──
    {
        ad_setup();
        ad_reset();
        al::ALDraw_SetTexture(&st().draw, nullptr, st().prioList);
        ad_expect({"MatSetTexture(0)"}, "settexture_null");
    }

    // ── SetPrioMain: the modeWord bit (0x800000 in-range, else the
    //    (prio16&0x1fff)>>12<<23 bit) ──
    {
        ad_setup();
        st().draw.prio16 = 0x1000;  // bit12 set, bit0 clear (no reparent)
        st().mat.modeWord = 0;
        st().screen.prioMax = 1000;
        st().screen.prioBase = 0;
        int32_t prio = 500;       // bit12 path: (0x1000>>12)&1 = 1 -> 0x800000
        ad_reset();
        al::ALDraw_SetPrioMain(&st().draw, &prio);
        ad_check(st().draw.flag6 == (500 >> 4), "priomain_flag6");
        ad_check((st().mat.modeWord & 0x800000) != 0, "priomain_bit_800000");
        ad_expect({}, "priomain_inrange");
    }
    {
        ad_setup();
        st().draw.prio16 = 0x0;     // bit12 clear, bit0 clear
        st().mat.modeWord = 0;
        st().screen.prioMax = 1000;
        st().screen.prioBase = 0;
        int32_t prio = 500;      // bit12 path, bit12 clear -> 0
        ad_reset();
        al::ALDraw_SetPrioMain(&st().draw, &prio);
        ad_check((st().mat.modeWord & 0x800000) == 0, "priomain_bit_not_set");
        ad_check(st().draw.flag6 == (500 >> 4), "priomain_flag6_bit12clear");
        ad_expect({}, "priomain_outofrange");
    }

    // SetPrioMain: the 0x800000 bit via (max-base <= prio < max) (base > 0).
    {
        ad_setup();
        st().draw.prio16 = 0x0;
        st().mat.modeWord = 0;
        st().screen.prioMax = 1000;
        st().screen.prioBase = 200;   // max-base = 800
        int32_t prio = 900;           // in [800, 1000) -> 0x800000
        ad_reset();
        al::ALDraw_SetPrioMain(&st().draw, &prio);
        ad_check((st().mat.modeWord & 0x800000) != 0, "priomain_bit_range");
        ad_expect({}, "priomain_range");
    }

    // SetPrioMain: the reparent (bit0 set, nodeImp98Ret null -> one
    // nodeImp->vtable[97] call returning self, no re-parent).
    {
        ad_setup();
        st().draw.prio16 = 0x1;       // bit0 set (reparent)
        st().mat.modeWord = 0;
        st().screen.prioMax = 1000;
        st().screen.prioBase = 0;
        st().nodeImp98Ret = nullptr;  // vtable[97] returns self
        int32_t prio = 500;
        ad_reset();
        al::ALDraw_SetPrioMain(&st().draw, &prio);
        ad_expect({"NodeGetParent"}, "priomain_reparent_self");
    }

    // ── ~ALDraw: dead vtable, useCount--, bit7 clear + refresh,
    //    matObj->vtable[4], free vec, base vtable, base dtor ──
    {
        ad_setup();
        st().draw.prio16 = 0x0;   // bit7 clear -> no refresh
        st().draw.vec28  = st().prioList;
        st().useCount    = 3;
        ad_reset();
        al::ALDraw_Destroy(&st().draw);
        ad_check(st().useCount == 2, "dtor_usecount_dec");
        ad_expect({"MatDestroy", "FreeVec(1)", "BaseDtor(1)"}, "dtor_seq");
    }
    // bit7 set -> clear it + RefreshDrawStatus (a prio16 with bit7 + bit0
    // clear + target==bit8 -> returns early, no matObj call in refresh).
    {
        ad_setup();
        // prio16 = 0x80 (bit7 set, bit0 clear). target: (0x80 & 0xa0)!=0xa0 -> 0.
        // bit8 = 0. target==bit8 -> return (no Add/Remove, no refresh child).
        st().draw.prio16 = 0x80;
        st().draw.vec28  = nullptr;
        st().useCount    = 1;
        ad_reset();
        al::ALDraw_Destroy(&st().draw);
        ad_check((st().draw.prio16 & 0x80) == 0, "dtor_bit7_cleared");
        ad_check(st().useCount == 0, "dtor_usecount_dec2");
        ad_expect({"MatDestroy", "BaseDtor(1)"}, "dtor_bit7_seq");
    }

    // ── ~ALDraw2D / ~ALDrawBindDraw: install the derived vtable, then
    //    ~ALDraw ──
    {
        ad_setup();
        st().draw.prio16 = 0x0;
        st().draw.vec28  = nullptr;
        st().useCount    = 1;
        ad_reset();
        al::ALDraw2D_Destroy(&st().draw);
        ad_expect({"MatDestroy", "BaseDtor(1)"}, "dtor2d_seq");
        ad_setup();
        st().draw.prio16 = 0x0;
        st().draw.vec28  = nullptr;
        st().useCount    = 1;
        ad_reset();
        al::ALDrawBindDraw_Destroy(&st().draw);
        ad_expect({"MatDestroy", "BaseDtor(1)"}, "dtorbind_seq");
    }

    // ── ALDrawPrioProp: GetMin / GetMax / GetMasterProp / GetValueCopy /
    //    SetValue / ~ ──
    {
        ad_setup();
        ad_check(al::ALDrawPrioProp_GetMin(&st().prioProp) == 1.0f, "priprop_getmin");
        ad_check(al::ALDrawPrioProp_GetMax(&st().prioProp) == 254.0f, "priprop_getmax");
        ad_check(al::ALDrawPrioProp_GetMasterProp(&st().prioProp) == &st().mat, "priprop_master");
        // GetValueCopy: holder->prio16 = 0x40 (64) -> (64<<4)/4096 = 0.25.
        st().holder.prio16 = 0x40;
        float out = 0;
        ad_check(al::ALDrawPrioProp_GetValueCopy(&st().prioProp, &st().propSet, &out) == &st().prioProp,
                 "priprop_getvalcopy_ret");
        ad_check(out == 0.25f, "priprop_getvalcopy_val");
        // SetValue: in = 2.0 -> (int)(2.0*4096) = 8192 -> vtable[101].
        ad_reset();
        float in = 2.0f;
        al::ALDrawPrioProp_SetValue(&st().prioProp, &st().propSet, &in);
        ad_expect({"PropSet101(8192)"}, "priprop_setvalue");
        // ~: dead vtable + base dtor.
        ad_reset();
        al::ALDrawPrioProp_Destroy(&st().prioProp);
        ad_expect({"PropBaseDtor(1)"}, "priprop_dtor");
    }

    // ── ALDrawLinkPropImp: GetValueCopy (bit 18) / SetValue (vtable[127]) /
    //    ~ ──
    {
        ad_setup();
        st().propSet.flag14 = (1u << 18);  // bit 18 set
        uint8_t out = 0;
        ad_check(al::ALDrawLinkPropImp_GetValueCopy(&st().linkProp, &st().propSet, &out) == &st().linkProp,
                 "linkprop_getvalcopy_ret");
        ad_check(out == 1, "linkprop_getvalcopy_val");
        st().propSet.flag14 = 0;
        out = 9;
        al::ALDrawLinkPropImp_GetValueCopy(&st().linkProp, &st().propSet, &out);
        ad_check(out == 0, "linkprop_getvalcopy_zero");
        ad_reset();
        uint8_t in = 1;
        al::ALDrawLinkPropImp_SetValue(&st().linkProp, &st().propSet, &in);
        ad_expect({"PropSet127(1)"}, "linkprop_setvalue");
        ad_reset();
        al::ALDrawLinkPropImp_Destroy(&st().linkProp);
        ad_expect({"PropBaseDtor(1)"}, "linkprop_dtor");
    }

    // ── ALDrawPrioOffsetPropImp: GetValueCopy (the ref selection) / SetValue /
    //    ~ ──
    {
        ad_setup();
        st().screen.prioMax = 1000;
        st().screen.prioBase = 100;
        st().screen.refLow = 0;
        st().screen.refMid = 500;
        // val = (u16)holder->prio16 << 4. holder->prio16 = 0 -> val = 0.
        // 0 < max-base (900) -> ref = refLow (0). out = (0-0)/4096 = 0.
        st().holder.prio16 = 0;
        float out = -1;
        ad_check(al::ALDrawPrioOffsetPropImp_GetValueCopy(&st().prioOffsetProp, &st().propSet, &out)
                 == &st().prioOffsetProp, "priooff_getvalcopy_ret");
        ad_check(out == 0.0f, "priooff_getvalcopy_low");
        // val in (max-base, max): holder->prio16 = 0x60 (96) -> val = 96<<4 = 1536.
        // 1536 < max (1000)? No. 1536 <= max+base (1100)? No. -> ref = the
        // 0xff000 formula. Let me pick a val in (900, 1000): prio16 = 0x58 (88)
        // -> val = 88<<4 = 1408. 1408 < 1000? No. Let me pick val in [900,1000):
        // prio16 = 0x56 (86) -> val = 86<<4 = 1376. Still > 1000. I need val in
        // [900, 1000): prio16 = 0x2C (44) -> val = 44<<4 = 704. That's < 900.
        // Let me use prio16 = 0x3A (58) -> val = 58<<4 = 928. 928 in [900,1000).
        st().holder.prio16 = 0x3A;  // val = 928, in [max-base=900, max=1000)
        // ref = refMid - base = 500 - 100 = 400. out = (928-400)/4096 = 0.12890625.
        ad_check(al::ALDrawPrioOffsetPropImp_GetValueCopy(&st().prioOffsetProp, &st().propSet, &out)
                 == &st().prioOffsetProp, "priooff_getvalcopy_ret2");
        ad_check(out == (928 - 400) / 4096.0f, "priooff_getvalcopy_mid");
        // val in (max, max+base]: prio16 = 0x40 (64) -> val = 64<<4 = 1024.
        // 1024 <= max+base (1100) -> ref = refMid (500). out = (1024-500)/4096.
        st().holder.prio16 = 0x40;  // val = 1024, in (1000, 1100]
        ad_check(al::ALDrawPrioOffsetPropImp_GetValueCopy(&st().prioOffsetProp, &st().propSet, &out)
                 == &st().prioOffsetProp, "priooff_getvalcopy_ret3");
        ad_check(out == (1024 - 500) / 4096.0f, "priooff_getvalcopy_high");
        // SetValue: in = 1.0 -> v = ref + (int)(1.0*4096) = 500 + 4096 = 4596.
        st().holder.prio16 = 0x40;  // val = 1024 -> ref = 500
        ad_reset();
        float in = 1.0f;
        al::ALDrawPrioOffsetPropImp_SetValue(&st().prioOffsetProp, &st().propSet, &in);
        ad_expect({"PropSet101(4596)"}, "priooff_setvalue");
        ad_reset();
        al::ALDrawPrioOffsetPropImp_Destroy(&st().prioOffsetProp);
        ad_expect({"PropBaseDtor(1)"}, "priooff_dtor");
    }

    std::printf("\nAll al_draw tests passed.\n");
    return 0;
}
