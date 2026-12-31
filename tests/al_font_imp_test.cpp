// gfx_al_font_imp_test.cpp — byte-exact lock test for ALFontImp
// (src/graphics/al_font_imp.h): the AL framework font implementation (the
// glyph/character cache + the font metrics), re-implemented 64-bit.
//
// The seams (al_font_imp.h, in dgf::gfx::al) are defined here as RECORDING
// fixtures: each seam call and vtable dispatch appends a token to a global log.
// The tests build a crafted ALFontImp (vtable bound to recording-fixture
// arrays), run one method, and assert the exact operation sequence / field
// accesses / return values — the byte-exact contract the port must preserve.
//
// What is locked:
//  * the vtable slot constants (byte-offset/4)
//  * the constructor field-init layout
//  * the refcount (AddRef / Release)
//  * the glyph-cache free list (InitFontChar / GetFreeChar / UseFontChar /
//    AddRefChar / FreeChar / AddFreeChar)
//  * the metrics (GetBounds / GetWidth / GetHalfSpaceWidth / GetStringWidth /
//    IsUsable)
//  * UseFilter, CreateIntf, SetName/SetID, SetDefault, GetStaticSystemClassID,
//    the log-level stubs, PreloadLetter16, AddReleaseIcon, MakeFixBounds,
//    GetDemandStream, and the ~ALFontImp (D1) resource-cleanup order

#include "../src/graphics/al_font_imp.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dgf::gfx;
namespace al = dgf::gfx::al;

// ── The recording log ───────────────────────────────────────────────────────
static inline std::vector<std::string>& f_log() {
    static std::vector<std::string> log;
    return log;
}
static inline void rec(const char* s) { f_log().push_back(s); }
static inline void recf(const char* f, int v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s(%d)", f, v);
    f_log().push_back(buf);
}
static inline void reset_log() { f_log().clear(); }
static inline void expect(const std::vector<std::string>& want, const char* name) {
    if (f_log() != want) {
        std::fprintf(stderr, "[FAIL] %s\n  want: ", name);
        for (auto& s : want) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n  got:  ");
        for (auto& s : f_log()) std::fprintf(stderr, "%s ", s.c_str());
        std::fprintf(stderr, "\n");
        throw std::runtime_error(name);
    }
    std::printf("[PASS] %s\n", name);
}

// Store a function pointer in a `void*` vtable slot (VFuncO reads it back).
template <typename Fn>
static inline void* asVoid(Fn fn) { return reinterpret_cast<void*>(fn); }

// ── The state ───────────────────────────────────────────────────────────────
struct FontState {
    al::ALFontImp    font{};
    al::ALFontImp    font2{};   // for SetDefault (the "old" default)
    al::ALTextureImp texA{};
    al::ALTextureImp texB{};
    al::ALNodeImp    node{};
    al::ALUpdaterImp updater{};
    al::IconEntry    arrayAddBuf{};   // the s_arrayBaseAdd return buffer
    // Vtables (function-pointer arrays; VFuncO indexes by slot).
    void* fontVtbl[64]{};
    void* font2Vtbl[64]{};
    void* texVtbl[64]{};
    void* nodeVtbl[64]{};
    void* updVtbl[64]{};
    void* objVtbl[64]{};    // image/codeconv (Release slot 4)
    void* intfVtbl[64]{};   // the ALFont interface wrapper (dtor slot 1)
    // The char-table buffer (InitFontChar).
    std::vector<al::ALFontChar> charBuf;
    // The CreateIntf 8-byte wrapper buffer.
    void* intfBuf[2]{};
    // Controls (the test sets these before running).
    al::ALTextureImp* texReturn   = nullptr;  // GetTexture (slot 14) returns
    int16_t           widthRet    = 0;        // GetWidthNoArg (slot 20) returns
    uint32_t          parentTag   = 0;        // GetParent (slot 29) -> &parentTag
    int32_t           texUsable   = 0;        // s_texIsUsable returns
    uint16_t          bX = 0, bY = 0, bW = 0, bH = 0;  // s_texGetBounds fills
    int32_t           makeCharRet = -1;       // MakeChar (slot 15) returns
    uint32_t          sysClassRet = 0;        // s_sysGetClassID returns
    uint32_t          texGetW = 0, texGetH = 0;  // texture vtable 14/15
    void*             allocRet    = nullptr;  // s_fontAlloc returns
    void*             allocArrRet = nullptr;  // s_fontAllocArray returns
    uint32_t          udivRet     = 0;        // s_udiv returns
    uint32_t          setBoundsCount = 0;     // s_texSetBoundsCopy count
    // New seams (GetDemandStream / dtor).
    void*             shareFindRet   = nullptr; // s_shareListFind returns
    void*             streamCreateRet = nullptr;// s_streamCreateTry returns
    // Dtor-test objects (image/codeconv with a valid Release slot; icon array).
    al::ALImageImp    imgObj{};
    al::ALFontCodeConv ccObj{};
    al::IconEntry     iconBuf[4]{};
    // Recorded arguments.
    std::string lastName;
};
static inline FontState& st() { static FontState s; return s; }

// ── Font-vtable fixture functions ───────────────────────────────────────────
static al::ALTextureImp* ftx_GetTexture(const al::ALFontImp*) { rec("GetTexture"); return st().texReturn; }
static int16_t           ftx_GetWidthNoArg(const al::ALFontImp*) { rec("GetWidthNoArg"); return st().widthRet; }
static void*             ftx_GetParent(const al::ALFontImp*) { rec("GetParent"); return &st().parentTag; }
static int32_t           ftx_MakeChar(const al::ALFontImp*) { rec("MakeChar"); return st().makeCharRet; }
static void              ftx_FreeChar(al::ALFontImp*, uint32_t id) { recf("FreeChar", (int)id); }
static void              ftx_AddRef(const al::ALFontImp* f) { rec("AddRef"); f->AddRef(); }
static void              ftx_Release(const al::ALFontImp* f) { rec("Release"); f->Release(); }

// Release-slot fixtures (the dtor + the block-end destructors dereference
// vtable[4] on the texture / image / codeconv objects).
static void ftx_TexRelease(al::ALTextureImp*)   { rec("TexRelease"); }
static void ftx_ObjRelease(void*)               { rec("ObjRelease"); }
static void ftx_IntfRelease(void*)              { rec("IntfRelease"); }

// Texture vtable fixture (ALTextureImp @0x453320): SetMinFilter 33, SetMagFilter 34,
// GetWidth 14, GetHeight 15.
static void     ftx_SetMinFilter(al::ALTextureImp*, int32_t v) { recf("SetMinFilter", v); }
static void     ftx_SetMagFilter(al::ALTextureImp*, int32_t v) { recf("SetMagFilter", v); }
static uint32_t ftx_GetTexW(al::ALTextureImp*, uint32_t)      { rec("TexGetWidth"); return st().texGetW; }
static uint32_t ftx_GetTexH(al::ALTextureImp*, uint32_t)      { rec("TexGetHeight"); return st().texGetH; }

// Node vtable fixture (ALNodeImp @0x44d530): AddRef 3, Release 4, SetScene 61.
static void ftx_NodeAddRef(al::ALNodeImp*)     { rec("NodeAddRef"); }
static void ftx_NodeRelease(al::ALNodeImp*)    { rec("NodeRelease"); }
static void ftx_NodeSetScene(al::ALNodeImp*, void*) { rec("NodeSetScene"); }

// Updater vtable fixture (ALUpdaterImp): SetUserData 16, SetScene 61.
static void ftx_UpdSetUserData(al::ALUpdaterImp*, void*) { rec("UpdSetUserData"); }
static void ftx_UpdSetScene(al::ALUpdaterImp*, void*)    { rec("UpdSetScene"); }

// ── Seam fixture functions ──────────────────────────────────────────────────
static void* seam_fontAlloc(size_t size) { recf("Alloc", (int)size); return st().allocRet; }
static void* seam_fontAllocArray(size_t size) { recf("AllocArr", (int)size); return st().allocArrRet; }
static void  seam_fontFree(void*)     { rec("Free"); }
static void  seam_fontFreeArray(void*){ rec("FreeArr"); }
static void  seam_refBaseRelease(const al::ALFontImp*) { rec("RefBaseRelease"); }
static void  seam_shareSetName(al::ALFontImp*, const char* n) { rec("ShareSetName"); st().lastName = n ? n : ""; }
static void  seam_shareSetID(al::ALFontImp*, uint32_t id) { recf("ShareSetID", (int)id); }
static void  seam_shareListAdd(void*, al::ALFontImp*) { rec("ShareListAdd"); }
static void  seam_updaterConstruct(al::ALUpdaterImp*) { rec("UpdConstruct"); }
static void  seam_updaterSetUpdateFunc(al::ALUpdaterImp*, void*) { rec("UpdSetUpdateFunc"); }
static void  seam_updaterSetUpdatePrio(al::ALUpdaterImp*, int32_t p) { recf("UpdSetPrio", p); }
static void  seam_updaterReleaseSafe(al::ALUpdaterImp*) { rec("UpdReleaseSafe"); }
static void  seam_updaterDestroy(al::ALUpdaterImp*) { rec("UpdDestroy"); }
static void* seam_arrayBaseAdd(void*) { rec("ArrayAdd"); return &st().arrayAddBuf; }
static uint32_t seam_sysGetClassID(const char*) { rec("SysGetClassID"); return st().sysClassRet; }
static void  seam_texGetBounds(al::ALTextureImp*, uint32_t id, uint32_t, al::ALXYWHUM* b) {
    recf("TexGetBounds", (int)id); b->x = st().bX; b->y = st().bY; b->w = st().bW; b->h = st().bH;
}
static void  seam_texSetBoundsCopy(al::ALTextureImp*, uint32_t count, const al::ALXYWHUM*) {
    rec("TexSetBoundsCopy"); st().setBoundsCount = count;
}
static int   seam_texIsUsable(al::ALTextureImp*) { rec("TexIsUsable"); return st().texUsable; }
static uint32_t seam_udiv(uint32_t, uint32_t d) { recf("UDiv", (int)d); return st().udivRet; }
static void* seam_shareListFind(void*, const al::ALFontImp*) { rec("ShareListFind"); return st().shareFindRet; }
static void  seam_shareListRemove(void*, al::ALFontImp*)    { rec("ShareListRemove"); }
static void* seam_streamCreateTry(const al::ALFontImp*, uint32_t id) { recf("StreamCreate", (int)id); return st().streamCreateRet; }
static void  seam_arrayBaseDtor(void*) { rec("ArrayBaseDtor"); }
static void  seam_refBaseDtor(al::ALFontImp*) { rec("RefBaseDtor"); }

// ── Build the vtables + bind the seams ──────────────────────────────────────
static void build() {
    FontState& s = st();
    std::memset(s.fontVtbl, 0, sizeof s.fontVtbl);
    std::memset(s.font2Vtbl, 0, sizeof s.font2Vtbl);
    std::memset(s.texVtbl, 0, sizeof s.texVtbl);
    std::memset(s.nodeVtbl, 0, sizeof s.nodeVtbl);
    std::memset(s.updVtbl, 0, sizeof s.updVtbl);
    std::memset(s.objVtbl, 0, sizeof s.objVtbl);
    std::memset(s.intfVtbl, 0, sizeof s.intfVtbl);
    // Font vtable slots (al_font_imp.h): 3 AddRef, 4 Release, 14 GetTexture,
    // 15 MakeChar, 16 FreeChar, 20 GetWidthNoArg, 29 GetParent.
    s.fontVtbl[3]  = asVoid(ftx_AddRef);
    s.fontVtbl[4]  = asVoid(ftx_Release);
    s.fontVtbl[14] = asVoid(ftx_GetTexture);
    s.fontVtbl[15] = asVoid(ftx_MakeChar);
    s.fontVtbl[16] = asVoid(ftx_FreeChar);
    s.fontVtbl[20] = asVoid(ftx_GetWidthNoArg);
    s.fontVtbl[29] = asVoid(ftx_GetParent);
    s.font2Vtbl[3] = asVoid(ftx_AddRef);
    s.font2Vtbl[4] = asVoid(ftx_Release);
    // Texture vtable slots: 14 GetWidth, 15 GetHeight, 33 SetMinFilter, 34 SetMagFilter.
    s.texVtbl[14] = asVoid(ftx_GetTexW);
    s.texVtbl[15] = asVoid(ftx_GetTexH);
    s.texVtbl[33] = asVoid(ftx_SetMinFilter);
    s.texVtbl[34] = asVoid(ftx_SetMagFilter);
    s.texVtbl[4]  = asVoid(ftx_TexRelease);   // 4 Release (the dtor dereferences it)
    // Node vtable slots: 3 AddRef, 4 Release, 61 SetScene.
    s.nodeVtbl[3]  = asVoid(ftx_NodeAddRef);
    s.nodeVtbl[4]  = asVoid(ftx_NodeRelease);
    s.nodeVtbl[61] = asVoid(ftx_NodeSetScene);
    // Updater vtable slots: 16 SetUserData, 61 SetScene.
    s.updVtbl[16] = asVoid(ftx_UpdSetUserData);
    s.updVtbl[61] = asVoid(ftx_UpdSetScene);
    // Image / codeconv vtable: 4 Release. The intf wrapper: 1 dtor.
    s.objVtbl[4]  = asVoid(ftx_ObjRelease);
    s.intfVtbl[1] = asVoid(ftx_IntfRelease);
    // Bind the seams.
    al::s_fontAlloc          = seam_fontAlloc;
    al::s_fontAllocArray     = seam_fontAllocArray;
    al::s_fontFree           = seam_fontFree;
    al::s_fontFreeArray      = seam_fontFreeArray;
    al::s_refBaseRelease     = seam_refBaseRelease;
    al::s_shareSetName       = seam_shareSetName;
    al::s_shareSetID         = seam_shareSetID;
    al::s_shareListAdd       = seam_shareListAdd;
    al::s_updaterConstruct   = seam_updaterConstruct;
    al::s_updaterSetUpdateFunc = seam_updaterSetUpdateFunc;
    al::s_updaterSetUpdatePrio = seam_updaterSetUpdatePrio;
    al::s_updaterReleaseSafe = seam_updaterReleaseSafe;
    al::s_updaterDestroy     = seam_updaterDestroy;
    al::s_arrayBaseAdd       = seam_arrayBaseAdd;
    al::s_sysGetClassID      = seam_sysGetClassID;
    al::s_texGetBounds       = seam_texGetBounds;
    al::s_texSetBoundsCopy   = seam_texSetBoundsCopy;
    al::s_texIsUsable        = seam_texIsUsable;
    al::s_udiv               = seam_udiv;
    al::s_shareListFind      = seam_shareListFind;
    al::s_shareListRemove    = seam_shareListRemove;
    al::s_streamCreateTry    = seam_streamCreateTry;
    al::s_arrayBaseDtor      = seam_arrayBaseDtor;
    al::s_refBaseDtor        = seam_refBaseDtor;
}

// Reset to a known state before each test.
static void setup() {
    FontState& s = st();
    reset_log();
    s.font = al::ALFontImp();
    s.font2 = al::ALFontImp();
    s.font.vtable  = s.fontVtbl;
    s.font2.vtable = s.font2Vtbl;
    s.texA = al::ALTextureImp(); s.texA.vtable = s.texVtbl;
    s.texB = al::ALTextureImp(); s.texB.vtable = s.texVtbl;
    s.node = al::ALNodeImp();   s.node.vtable = s.nodeVtbl;
    s.updater = al::ALUpdaterImp(); s.updater.vtable = s.updVtbl;
    s.imgObj = al::ALImageImp();     s.imgObj.vtable = s.objVtbl;
    s.ccObj  = al::ALFontCodeConv(); s.ccObj.vtable  = s.objVtbl;
    s.arrayAddBuf = al::IconEntry();
    s.intfBuf[0] = s.intfBuf[1] = nullptr;
    // Controls.
    s.texReturn = nullptr;
    s.widthRet = 0;
    s.parentTag = 0;
    s.texUsable = 0;
    s.bX = s.bY = s.bW = s.bH = 0;
    s.makeCharRet = -1;
    s.sysClassRet = 0;
    s.texGetW = s.texGetH = 0;
    s.allocRet = nullptr;
    s.allocArrRet = nullptr;
    s.udivRet = 0;
    s.setBoundsCount = 0;
    s.shareFindRet = nullptr;
    s.streamCreateRet = nullptr;
    s.lastName.clear();
    // Reset the process-globals the methods read.
    al::g_fontUseCount = 0;
    al::g_fontDefault = nullptr;
    al::g_fontManager = nullptr;
    al::g_fontDummy = nullptr;
    al::g_fontDummyMirrorA = al::g_fontDummyMirrorB = nullptr;
    al::g_fontShareList = nullptr;
    al::g_fontSystemClassID = 0;
    al::g_fontIntfVtable = nullptr;
    al::g_systemScene = nullptr;
    // The `s.font = al::ALFontImp();` reset idiom above destroys two
    // temporaries; their (logging) dtors append tokens. Clear so every test
    // starts with an empty log.
    reset_log();
}

int main() {
    build();

    // ── vtable slot constants (byte-offset/4) ──
    {
        using A = al::ALFontImp;
        if (A::kSlot_CreateIntf != 0)  throw std::runtime_error("kSlot_CreateIntf");
        if (A::kSlot_D1 != 1)          throw std::runtime_error("kSlot_D1");
        if (A::kSlot_D0 != 2)          throw std::runtime_error("kSlot_D0");
        if (A::kSlot_AddRef != 3)      throw std::runtime_error("kSlot_AddRef");
        if (A::kSlot_Release != 4)     throw std::runtime_error("kSlot_Release");
        if (A::kSlot_SetID != 11)      throw std::runtime_error("kSlot_SetID");
        if (A::kSlot_SetName != 12)    throw std::runtime_error("kSlot_SetName");
        if (A::kSlot_GetTexture != 14) throw std::runtime_error("kSlot_GetTexture");
        if (A::kSlot_MakeChar != 15)   throw std::runtime_error("kSlot_MakeChar");
        if (A::kSlot_FreeChar != 16)   throw std::runtime_error("kSlot_FreeChar");
        if (A::kSlot_GetWidthNoArg != 20) throw std::runtime_error("kSlot_GetWidthNoArg");
        if (A::kSlot_GetWidth != 21)   throw std::runtime_error("kSlot_GetWidth");
        if (A::kSlot_AddRefChar != 23) throw std::runtime_error("kSlot_AddRefChar");
        if (A::kSlot_GetBounds != 24)  throw std::runtime_error("kSlot_GetBounds");
        if (A::kSlot_UseFilter != 28)  throw std::runtime_error("kSlot_UseFilter");
        if (A::kSlot_GetParent != 29)  throw std::runtime_error("kSlot_GetParent");
        if (A::kChildSlot_D0 != 2)     throw std::runtime_error("kChildSlot_D0");
        if (A::kTexSlot_SetMinFilter != 33) throw std::runtime_error("kTexSlot_SetMinFilter");
        if (A::kTexSlot_SetMagFilter != 34) throw std::runtime_error("kTexSlot_SetMagFilter");
        if (A::kTexSlot_GetWidth != 14) throw std::runtime_error("kTexSlot_GetWidth");
        if (A::kTexSlot_GetHeight != 15) throw std::runtime_error("kTexSlot_GetHeight");
        if (A::kNodeSlot_AddRef != 3)  throw std::runtime_error("kNodeSlot_AddRef");
        if (A::kNodeSlot_Release != 4) throw std::runtime_error("kNodeSlot_Release");
        if (A::kNodeSlot_SetScene != 61) throw std::runtime_error("kNodeSlot_SetScene");
        if (A::kUpdSlot_SetUserData != 16) throw std::runtime_error("kUpdSlot_SetUserData");
        if (A::kUpdSlot_SetScene != 61) throw std::runtime_error("kUpdSlot_SetScene");
    }
    std::printf("[PASS] vtable_slots\n");

    // ── constructor field-init layout ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  // the ctor increments g_fontUseCount
        if (al::g_fontUseCount != 1) throw std::runtime_error("ctor: useCount");
        if (f.refCount != 1)         throw std::runtime_error("ctor: refCount");
        if (f.shareFlag != 0)        throw std::runtime_error("ctor: shareFlag");
        if (f.iconStride != 0x10)    throw std::runtime_error("ctor: iconStride");
        if (f.iconCount != 0)        throw std::runtime_error("ctor: iconCount");
        if (f.arrCountHi != 1)       throw std::runtime_error("ctor: arrCountHi");
        if (f.name == nullptr || std::string(f.name) != "") throw std::runtime_error("ctor: name");
        if (f.texA != nullptr || f.texB != nullptr) throw std::runtime_error("ctor: tex");
        if (f.image != nullptr || f.codeconv != nullptr) throw std::runtime_error("ctor: img/cc");
        if (f.intf != nullptr)       throw std::runtime_error("ctor: intf");
        if (f.charTable != nullptr || f.glyphTable != nullptr) throw std::runtime_error("ctor: tables");
        if (f.updater != nullptr || f.childHead != nullptr) throw std::runtime_error("ctor: up/child");
        if (f.filterFlag != 0)       throw std::runtime_error("ctor: filterFlag");
        (void)s;
    }
    std::printf("[PASS] ctor_field_init\n");

    // ── 3-arg ctor: stores codeconv/texture/image without AddRef ──
    {
        setup();
        FontState& s = st();
        al::ALFontCodeConv cc{};  cc.vtable = s.objVtbl;  // dtor block-end Release
        al::ALImageImp img{};     img.vtable = s.objVtbl;
        al::ALFontImp f(&cc, &s.texA, &img);
        if (f.codeconv != &cc) throw std::runtime_error("ctor3: codeconv");
        if (f.texA != &s.texA) throw std::runtime_error("ctor3: texA");
        if (f.image != &img) throw std::runtime_error("ctor3: image");
        if (al::g_fontUseCount != 1) throw std::runtime_error("ctor3: useCount");
    }
    std::printf("[PASS] ctor3_field_init\n");

    // ── AddRef increments the 16-bit refcount ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        if (f.refCount != 1) throw std::runtime_error("addref: initial");
        f.AddRef();
        if (f.refCount != 2) throw std::runtime_error("addref: after 1");
        f.AddRef(); f.AddRef();
        if (f.refCount != 4) throw std::runtime_error("addref: after 3");
    }
    std::printf("[PASS] addref\n");

    // ── Release: refcount != 1 -> the base Release ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.refCount = 3;   // != 1
        reset_log();
        f.Release();
        expect({"RefBaseRelease"}, "release_nonunit");
    }

    // ── Release: refcount == 1 -> walk children (empty) + base Release ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.refCount = 1;   f.childHead = nullptr;
        reset_log();
        f.Release();
        expect({"RefBaseRelease"}, "release_unit");
    }

    // ── char cache: InitFontChar builds the ordered free list ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        const uint32_t n = 4;
        s.charBuf.assign(n, al::ALFontChar());
        s.allocArrRet = s.charBuf.data();
        f.cellCount = n;
        f.InitFontChar();
        if (f.charTable != s.charBuf.data()) throw std::runtime_error("initchar: table");
        if (f.freeHead != &s.charBuf[0])     throw std::runtime_error("initchar: head");
        if (f.freeTail != &s.charBuf[n - 1]) throw std::runtime_error("initchar: tail");
        // slot 0: magic 0xffff, refCount 0, next 1, prev 0xffff
        if (s.charBuf[0].magic != 0xffff) throw std::runtime_error("initchar: s0.magic");
        if (s.charBuf[0].refCount != 0)   throw std::runtime_error("initchar: s0.ref");
        if (s.charBuf[0].next != 1)       throw std::runtime_error("initchar: s0.next");
        if (s.charBuf[0].prev != 0xffff)  throw std::runtime_error("initchar: s0.prev");
        // slot 2: next 3, prev 1
        if (s.charBuf[2].next != 3)       throw std::runtime_error("initchar: s2.next");
        if (s.charBuf[2].prev != 1)       throw std::runtime_error("initchar: s2.prev");
        // tail (slot 3): next 0xffff
        if (s.charBuf[3].next != 0xffff)  throw std::runtime_error("initchar: s3.next");
    }
    std::printf("[PASS] char_init\n");

    // ── GetFreeChar pops the head; UseFontChar splices it back in-use ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        const uint32_t n = 3;
        s.charBuf.assign(n, al::ALFontChar());
        s.allocArrRet = s.charBuf.data();
        f.cellCount = n;
        f.InitFontChar();
        // Pop slot 0.
        if (f.GetFreeChar() != 0) throw std::runtime_error("getfree: idx");
        if (s.charBuf[0].refCount != 1) throw std::runtime_error("getfree: inuse");
        if (f.freeHead != &s.charBuf[1]) throw std::runtime_error("getfree: newhead");
        if (s.charBuf[1].prev != 0xffff) throw std::runtime_error("getfree: newhead.prev");
        // UseFontChar on slot 1 (a free slot) -> splice out, refCount 1.
        f.UseFontChar(&s.charBuf[1]);
        if (s.charBuf[1].refCount != 1) throw std::runtime_error("use: inuse");
        // The list is now just slot 2 (head == tail == slot 2).
        if (f.freeHead != &s.charBuf[2]) throw std::runtime_error("use: head");
        if (f.freeTail != &s.charBuf[2]) throw std::runtime_error("use: tail");
        // GetFreeChar pops slot 2.
        if (f.GetFreeChar() != 2) throw std::runtime_error("getfree2: idx");
        // Now the list is empty.
        if (f.GetFreeChar() != 0xffffffffu) throw std::runtime_error("getfree: empty");
        if (f.freeHead != nullptr || f.freeTail != nullptr) throw std::runtime_error("getfree: empty ptrs");
    }
    std::printf("[PASS] char_free_use\n");

    // ── AddRefChar / FreeChar round-trip (via the slot index) ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        const uint32_t n = 2;
        s.charBuf.assign(n, al::ALFontChar());
        s.allocArrRet = s.charBuf.data();
        f.cellCount = n;
        f.InitFontChar();
        // Pop slot 0 (in use), then AddRefChar(0) -> refCount 2.
        f.GetFreeChar();
        if (s.charBuf[0].refCount != 1) throw std::runtime_error("addrefchar: base");
        f.AddRefChar(0);
        if (s.charBuf[0].refCount != 2) throw std::runtime_error("addrefchar: inc");
        // FreeChar(0) twice -> back to 0, pushed onto the free-list tail.
        f.FreeChar(0);  // 2 -> 1
        if (s.charBuf[0].refCount != 1) throw std::runtime_error("freechar: 1");
        f.FreeChar(0);  // 1 -> 0 -> free
        if (s.charBuf[0].refCount != 0) throw std::runtime_error("freechar: 0");
        if (f.freeTail != &s.charBuf[0]) throw std::runtime_error("freechar: tail");
    }
    std::printf("[PASS] char_addref_free\n");

    // ── GetBounds copies the 4 halfwords from the texture ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.texReturn = &s.texA;
        s.bX = 5; s.bY = 6; s.bW = 7; s.bH = 8;
        al::ALXYWHUM out{};
        f.GetBounds(&out, 42);
        if (out.x != 5 || out.y != 6 || out.w != 7 || out.h != 8)
            throw std::runtime_error("getbounds: values");
        expect({"GetTexture", "TexGetBounds(42)"}, "getbounds");
    }

    // ── GetWidth: tex present -> the bound width ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.texReturn = &s.texA;
        s.bW = 13;
        if (f.GetWidth(9) != 13) throw std::runtime_error("getwidth: tex");
        expect({"GetTexture", "TexGetBounds(9)"}, "getwidth_tex");
    }

    // ── GetWidth: tex null -> the no-arg GetWidth virtual (slot 20) ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.texReturn = nullptr;
        s.widthRet = 21;
        if (f.GetWidth(0) != 21) throw std::runtime_error("getwidth: noarg");
        expect({"GetTexture", "GetWidthNoArg"}, "getwidth_noarg");
    }

    // ── GetHalfSpaceWidth = (low half of _cell32) >> 1 ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f._cell32 = (0x1234u << 16) | 0x000au;  // low half = 0x000a
        if (f.GetHalfSpaceWidth() != (0x000au >> 1)) throw std::runtime_error("halfspace");
        (void)s;
    }
    std::printf("[PASS] halfspacewidth\n");

    // ── GetStringWidth: single-byte run + '\n' terminator ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.widthRet = 10;  // each non-DB byte adds 10>>1 = 5
        // "ab\n": 'a'(5) + 'b'(5) + '\n'(stop) = 10
        if (f.GetStringWidth("ab\n") != 10) throw std::runtime_error("stringwidth: ab");
        // A 2-byte DB lead (0xdf) adds the full width (10) and consumes 2 bytes.
        // "\xdf\x41\n": 0xdf(10) then 0x0a(stop) = 10
        if (f.GetStringWidth("\xdf\x41\n") != 10) throw std::runtime_error("stringwidth: db");
        // Empty (immediate '\n') = 0.
        if (f.GetStringWidth("\n") != 0) throw std::runtime_error("stringwidth: empty");
    }
    std::printf("[PASS] stringwidth\n");

    // ── IsUsable: parent tag == "ALFT" -> 1 ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.parentTag = 0x54464c41u;  // "ALFT"
        if (f.IsUsable() != 1) throw std::runtime_error("isusable: tag");
        expect({"GetParent"}, "isusable_tag");
    }

    // ── IsUsable: parent tag != "ALFT" -> base IsUsable ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.texA = &s.texA;
        s.parentTag = 0;
        s.texUsable = 7;
        if (f.IsUsable() != 7) throw std::runtime_error("isusable: base");
        expect({"GetParent", "TexIsUsable"}, "isusable_base");
    }

    // ── UseFilter: applies SetMinFilter + SetMagFilter to each texture ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.texA = &s.texA;  f.texB = nullptr;
        reset_log();
        f.UseFilter(true);
        expect({"SetMinFilter(1)", "SetMagFilter(1)"}, "usefilter_on");
        if (f.filterFlag != 1) throw std::runtime_error("usefilter: flag");
        reset_log();
        f.UseFilter(false);
        expect({"SetMinFilter(0)", "SetMagFilter(0)"}, "usefilter_off");
        if (f.filterFlag != 0) throw std::runtime_error("usefilter: flag off");
    }

    // ── CreateIntf: builds the 8-byte {vtable, this} wrapper ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.allocRet = s.intfBuf;
        al::g_fontIntfVtable = &s.arrayAddBuf;  // a sentinel vtable value
        void* p = f.CreateIntf();
        if (p != s.intfBuf) throw std::runtime_error("createintf: ptr");
        if (f.intf != s.intfBuf) throw std::runtime_error("createintf: stored");
        if (s.intfBuf[0] != &s.arrayAddBuf) throw std::runtime_error("createintf: wtable");
        if (s.intfBuf[1] != &f) throw std::runtime_error("createintf: this");
        expect({"Alloc(8)"}, "createintf");
        f.intf = nullptr;  // don't let the block-end dtor deref the sentinel wrapper
    }

    // ── SetName: base SetName + ShareList::Add (when shareFlag == 0) ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.shareFlag = 0;
        reset_log();
        f.SetName("KoseiFont");
        expect({"ShareSetName", "ShareListAdd"}, "setname_register");
        if (s.lastName != "KoseiFont") throw std::runtime_error("setname: name");
        // shareFlag != 0 -> no ShareList::Add.
        f.shareFlag = 1;
        reset_log();
        f.SetName("Other");
        expect({"ShareSetName"}, "setname_noregister");
    }

    // ── SetID: base SetID + ShareList::Add (when shareFlag == 0) ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.shareFlag = 0;
        reset_log();
        f.SetID(0xAB);
        expect({"ShareSetID(171)", "ShareListAdd"}, "setid_register");
    }

    // ── SetDefault: release the old, store the new, AddRef the new ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp old, neu;
        old.vtable = s.font2Vtbl;  old.refCount = 1;
        neu.vtable = s.font2Vtbl;  neu.refCount = 1;
        al::g_fontDefault = &old;
        reset_log();
        al::ALFontImp::SetDefault(&neu);
        if (al::g_fontDefault != &neu) throw std::runtime_error("setdefault: store");
        if (old.refCount != 1) throw std::runtime_error("setdefault: old release (via base)");
        if (neu.refCount != 2) throw std::runtime_error("setdefault: new addref");
        // The old's Release (refCount==1) -> RefBaseRelease; the new's AddRef.
        expect({"Release", "RefBaseRelease", "AddRef"}, "setdefault");
    }

    // ── SetDefault: same font -> no-op ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;
        f.vtable = s.font2Vtbl;  f.refCount = 5;
        al::g_fontDefault = &f;
        reset_log();
        al::ALFontImp::SetDefault(&f);
        expect({}, "setdefault_same");
        if (f.refCount != 5) throw std::runtime_error("setdefault same: unchanged");
    }

    // ── GetStaticSystemClassID: lazily computed + cached ──
    {
        setup();
        FontState& s = st();
        al::g_fontSystemClassID = 0;
        s.sysClassRet = 0x1234;
        reset_log();
        if (al::ALFontImp::GetStaticSystemClassID() != 0x1234) throw std::runtime_error("clsid: first");
        expect({"SysGetClassID"}, "clsid_first");
        if (al::g_fontSystemClassID != 0x1234) throw std::runtime_error("clsid: stored");
        // Cached -> no recompute.
        reset_log();
        if (al::ALFontImp::GetStaticSystemClassID() != 0x1234) throw std::runtime_error("clsid: cached");
        expect({}, "clsid_cached");
    }

    // ── The log-level / debug-font stubs ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        if (f.GetLogLevel() != 0) throw std::runtime_error("loglevel");
        f.SetLogLevel(0x55);  // a no-op; must not crash or record
        if (f.GetInternalDebugFont() != nullptr) throw std::runtime_error("debugfont");
        expect({}, "loglevel_stubs");
    }

    // ── PreloadLetter16: lazy-inits the updater, then MakeChar/FreeChar ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.updater = nullptr;
        s.allocRet = &s.updater;       // the 0x48-byte updater
        s.updater.vtable = s.updVtbl;
        s.makeCharRet = 7;
        al::g_systemScene = &s.node;
        const uint16_t str[3] = {0x05, 0x06, 0x00};
        reset_log();
        f.PreloadLetter16(str);
        // Updater init: Construct, SetUpdateFunc, SetScene(61), SetUserData(16),
        // SetPrio(0xfe000). Then per-char: MakeChar + FreeChar(7).
        expect({"Alloc(72)", "UpdConstruct", "UpdSetUpdateFunc", "UpdSetScene",
                "UpdSetUserData", "UpdSetPrio(1040384)",
                "MakeChar", "FreeChar(7)", "MakeChar", "FreeChar(7)"},
               "preload16");
        if (f.updater != &s.updater) throw std::runtime_error("preload16: stored");
    }

    // ── PreloadLetter16: an existing updater skips the init ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.updater = &s.updater;  // already present
        s.updater.vtable = s.updVtbl;
        s.makeCharRet = 3;
        al::g_systemScene = &s.node;
        const uint16_t str[2] = {0x01, 0x00};
        reset_log();
        f.PreloadLetter16(str);
        expect({"MakeChar", "FreeChar(3)"}, "preload16_noinit");
    }

    // ── AddReleaseIcon (2-arg): AddRef, append, SetScene, Release ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.iconArray = nullptr;  f.iconCount = 0;  // no existing match -> append
        s.node.vtable = s.nodeVtbl;
        al::g_systemScene = &s.updater;
        s.arrayAddBuf = al::IconEntry();
        reset_log();
        f.AddReleaseIcon(&s.node, 0x2A);
        // node AddRef; (no match) ArrayAdd; SetScene; Release.
        expect({"NodeAddRef", "ArrayAdd", "NodeSetScene", "NodeRelease"}, "addicon_2arg");
        if (s.arrayAddBuf.node != &s.node) throw std::runtime_error("addicon: node");
        if (s.arrayAddBuf.type != 0x2A) throw std::runtime_error("addicon: type");
        if (s.arrayAddBuf.flag != 0) throw std::runtime_error("addicon: flag");
    }

    // ── AddReleaseIcon (4-arg): stores the rect (pt1/pt2), flag = 1 ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.iconArray = nullptr;  f.iconCount = 0;
        s.node.vtable = s.nodeVtbl;
        al::g_systemScene = &s.updater;
        al::ALPointUM p1{11, 12}, p2{13, 14};
        s.arrayAddBuf = al::IconEntry();
        reset_log();
        f.AddReleaseIcon(&s.node, 0x3B, &p1, &p2);
        expect({"NodeAddRef", "ArrayAdd", "NodeSetScene", "NodeRelease"}, "addicon_4arg");
        if (s.arrayAddBuf.h0 != 11 || s.arrayAddBuf.h1 != 12) throw std::runtime_error("addicon: p1");
        if (s.arrayAddBuf.h2 != 13 || s.arrayAddBuf.h3 != 14) throw std::runtime_error("addicon: p2");
        if (s.arrayAddBuf.type != 0x3B) throw std::runtime_error("addicon: type");
        if (s.arrayAddBuf.flag != 1) throw std::runtime_error("addicon: flag");
    }

    // ── MakeFixBounds: computes cols/rows, fills the bounds, applies them ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        f.texA = &s.texA;  f.texB = nullptr;
        s.texGetW = 100;  s.texGetH = 60;
        s.udivRet = 5;            // both width/cellW and height/cellH -> 5
        s.allocRet = nullptr;     // bounds buffer (non-null path needs a buffer)
        // Provide a bounds buffer for the 5x5 grid (25 * 4 bytes).
        static al::ALXYWHUM bounds[25];
        s.allocRet = bounds;
        reset_log();
        f.MakeFixBounds(20, 12, 0, 0);  // cols==0 & rows==0 -> computed
        if (f.cellCount != 25) throw std::runtime_error("fixbounds: count");
        // First cell {0,0,20,12}, cell (1,0) {20,0,20,12}, cell (0,1) {0,12,20,12}.
        if (bounds[0].x != 0 || bounds[0].y != 0 || bounds[0].w != 20 || bounds[0].h != 12)
            throw std::runtime_error("fixbounds: c00");
        if (bounds[1].x != 20 || bounds[1].y != 0) throw std::runtime_error("fixbounds: c10");
        if (bounds[5].x != 0 || bounds[5].y != 12) throw std::runtime_error("fixbounds: c01");
        if (s.setBoundsCount != 25) throw std::runtime_error("fixbounds: apply count");
        expect({"TexGetWidth", "UDiv(20)", "TexGetHeight", "UDiv(12)",
                "Alloc(200)", "TexSetBoundsCopy", "Free"}, "fixbounds");
    }

    // ── GetDemandStream: not registered -> CreateTry(this, -1) ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.shareFindRet = nullptr;        // Find returns null (not registered)
        s.streamCreateRet = &s.updater;  // CreateTry returns a stream
        reset_log();
        void* stream = f.GetDemandStream();
        if (stream != &s.updater) throw std::runtime_error("demand: stream");
        expect({"ShareListFind", "StreamCreate(-1)"}, "demand_create");
    }

    // ── GetDemandStream: already registered -> returns 0 ──
    {
        setup();
        FontState& s = st();
        al::ALFontImp f;  f.vtable = s.fontVtbl;
        s.shareFindRet = &s.node;        // Find returns non-null (registered)
        reset_log();
        void* stream = f.GetDemandStream();
        if (stream != nullptr) throw std::runtime_error("demand: null");
        expect({"ShareListFind"}, "demand_registered");
    }

    // ── ~ALFontImp (D1): the resource-cleanup order ──
    // Placement-new so the explicit dtor call is the only destructor (no
    // block-end double destruct). glyphTable is left null: the 128-entry sweep
    // is ported (the range-gated vtable[2] release) but not locked here.
    {
        setup();
        FontState& s = st();
        alignas(al::ALFontImp) unsigned char buf[sizeof(al::ALFontImp)];
        al::ALFontImp* f = ::new (buf) al::ALFontImp();
        f->vtable = s.fontVtbl;
        f->codeconv = &s.ccObj;          // objVtbl[4] -> "ObjRelease"
        f->image    = &s.imgObj;         // objVtbl[4] -> "ObjRelease"
        f->texA     = &s.texA;           // texVtbl[4] -> "TexRelease"
        f->texB     = &s.texB;           // texVtbl[4] -> "TexRelease"
        f->shareFlag = 1;                // -> "ShareListRemove"
        s.intfBuf[0] = s.intfVtbl;       // wrapper {vtable, this}
        s.intfBuf[1] = f;
        f->intf     = s.intfBuf;         // -> "IntfRelease"
        s.charBuf.assign(2, al::ALFontChar());
        f->charTable = s.charBuf.data(); // -> "Free"
        f->glyphTable = nullptr;         // sweep skipped (documented)
        f->iconArray = s.iconBuf;        // -> "UpdReleaseSafe" x2
        f->iconCount = 2;
        s.iconBuf[0].node = &s.node;
        s.iconBuf[1].node = &s.node;
        f->updater   = &s.updater;       // -> "UpdDestroy"
        al::g_fontDefault = f;           // == this -> cleared (no token)
        reset_log();
        f->~ALFontImp();                 // the D1 non-deleting dtor (one call)
        expect({"ObjRelease", "ObjRelease", "TexRelease", "TexRelease",
                "ShareListRemove", "IntfRelease", "Free",
                "UpdReleaseSafe", "UpdReleaseSafe", "UpdDestroy", "Free",
                "ArrayBaseDtor", "RefBaseDtor"}, "dtor_d1");
        if (f->iconCount != 0) throw std::runtime_error("dtor: iconCount");
        if (al::g_fontDefault != nullptr) throw std::runtime_error("dtor: default");
        if (f->vtable != nullptr) throw std::runtime_error("dtor: vtable reset");
        if (f->baseVtable != nullptr) throw std::runtime_error("dtor: baseVtable");
    }

    // Reset the global fonts so the program-exit destructors are clean no-ops.
    {
        FontState& s = st();
        s.font = al::ALFontImp();
        s.font2 = al::ALFontImp();
        s.font.vtable = s.fontVtbl;
        s.font2.vtable = s.font2Vtbl;
    }

    std::printf("\nAll gfx_al_font_imp tests passed.\n");
    return 0;
}
