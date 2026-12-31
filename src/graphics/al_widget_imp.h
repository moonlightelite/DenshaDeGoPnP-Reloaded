// src/graphics/al_widget_imp.h - the ALWidgetImp (the AL framework widget
// implementation: the interactive UI node - focus / cursor / collision /
// state machine), the 64-bit re-implementation of the original's class
// (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable +
// the method bodies + the arguments) is what is preserved byte-exactly.
//
// -- Namespacing --------------------------------------------------------------
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, al_task_imp.h's
// ALTaskImp, ...).
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly):
// vtable @0x47e838 (179 slots + null terminator @0x47eb04). In this binary
// the first virtual of the base class leads the vtable (slot 0 = CreateIntf;
// the D1/D0 destructors sit at slots 1/2). Full slot map (only ALWidgetImp's
// own virtuals named; the rest are inherited / documented):
//  slot  0 CreateIntf @0x35bd04                103 SetScreen @0x35b828
//  slot  1 ~ALWidgetImp (D1) @0x35caf8         137 GetCurrentState @0x366a50
//  slot  2 ~ALWidgetImp (D0) @0x35cc80         138 GetPrevState @0x366a58
//  slot  3 ALRefObjectBaseImp::AddRef @0x19e93c (inherited)
//  slot  4 ALUpdaterImp::Release @0x24814c (inherited)
//  slot  5 ALRefObjectBaseImp::GetRefCount @0x19e944 (inherited)
//  slot  6 ALRefObjectImp::GetIntfVirTable @0x2266ec (inherited)
//  slot  7 ALNodeImp::GetSystemClassID @0x25c9d4 (inherited)
//  slot  8 ALNodeImp::ToString @0x2512dc (inherited)
//  slot  9 ALRefObjectBaseImp::GetClassName @0x22566c (inherited)
//  slot 10 GetIntfClassName @0x366a28          141 ALWidgetBaseImp::IsCompose @0x3669fc (inherited)
//  slot 11 ALPropSetImp::CreateUserProperty @0x23def8 (inherited)
//  slot 12 DoClone @0x36e85c (documented)      143 AddCloseState @0x366a04 (returns 0)
//  slot 13 ALNodeImp::FindChildProp @0x25017c (inherited)
//  slot 14..50 ALNodeImp virtuals (inherited)  145 GetOwnerWidget @0x35cabc (documented)
//  slot 51 ALNodeImp::GetOwnerNode @0x25a408 (inherited)
//  slot 52 ALNodeImp::GetChangeNode @0x25a418 (inherited)
//  slot 53 ALNodeImp::RefreshController @0x24fcf0 (inherited)
//  slot 54 ALUpdaterImp::SetSleepCount @0x24b794 (inherited)
//  slot 55 ALUpdaterImp::AddUpdate @0x2483e4 (inherited)
//  slot 56 ALUpdaterImp::DeleteUpdate @0x2485c4 (inherited)
//  slot 57 0x363178 (documented)               146 DoDecision @0x35b0bc (bx lr)
//  slot 58 DoDestroy @0x35d4d4 (documented)    147 DoDecisionFinish @0x35b0c0 (bx lr)
//  slot 59 ALNodeImp::DoRemove @0x259f44 (inherited)
//  slot 60 DoMessage @0x36283c (documented)    148 DoResize @0x35afc0 (bx lr)
//  slot 61 SetScene @0x35b69c                  149 DoClick @0x3633f8 (documented)
//  slot 62 ALGroupNodeImp::SetFamilyBinary @0x2517cc (inherited)
//  slot 63 ALNodeImp::SetEnable @0x25a184 (inherited)
//  slot 64 GetObjectType @0x366a34             150 DoPad @0x36358c (documented)
//  slot 65..96 ALNodeImp virtuals (inherited)  151 DoEnter @0x35b0c4
//  slot 97 ALNodeImp::GetGroupMaster @0x24f3a8 (inherited)
//  slot 98 AddCollision @0x35b660              152 DoExit @0x35b0e8
//  slot 99..102 ALNodeImp virtuals (inherited) 153 DoRefreshDraw @0x366a40 (documented)
//  slot 103-135 ALNodeImp / ALGroupNodeImp virtuals (inherited)
//  slot 136 ALWidgetBaseImp::SetStateMode @0x35b8cc (inherited)
//  slot 139..140, 142, 144 ALWidgetBaseImp::IsSkin/IsCursor/IsContain/IsScrollType @0x3669f4..0x366a08 (inherited)
//  slot 154-161 the state-machine virtuals @0x35e3e4/0x35e694/0x35e8a0/0x35eac8/0x35ec54/0x35f130/0x35f610/0x35f740 (documented)
//  slot 162 IsNeedVerScroll @0x366a44 (returns 0)
//  slot 163 IsNeedHorScroll @0x366a48 (returns 0)
//  slot 164 GetFont @0x366a4c (returns 0)      168 AddPadMoveWidget @0x35b5d4
//  slot 165 GetCursor @0x35d5dc                169 RemovePadMoveWidget @0x35b934
//  slot 166 SetOwner @0x35d6dc                 170 CursorRectRefresh @0x35afc4
//  slot 167 DecisionMain @0x35d450 (documented) 171 GetWidgetCount @0x366a60 (returns 0)
//                                          172 GetWidget @0x366a64 (returns 0)
//                                          173 SetWidget @0x366a68 (bx lr)
//                                          174 UpdateScrollBar @0x366a6c (bx lr)
//                                          175 GetFocusWidget @0x366a70 (returns 0)
//                                          176 0x361b10 (documented)
//                                          177 AddFitCollision @0x35bbf4
//                                          178 FitCollisionRefresh @0x35b14c
//
// Non-virtual members: the 4-arg ctor @0x3611a4, SetFocus @0x17cedc,
// SetRemoveStateImpFunc @0x17cee8, AddState @0x17cf04 (+ identical clone
// @0x35bbec; a second thunk @0x35bcc4 dispatches to slot 154), the 16 script
// stubs @0x35b10c..0x35b148 (all bx lr), and the EntryRemove*ScriptFunc
// @0x35c68c/0x35c724/0x35c7bc.
//
// Documented but NOT ported (out of the verified scope): the copy ctor
// @0x36008a (C1E), the 2-arg ctors @0x360078/0x361078 (an updater-style
// function, dead in this ARM port), DoClick/DoPad/DoDestroy/DoMessage/
// DoClone/DoRefreshDraw/DecisionMain/GetOwnerWidget, the state-machine
// virtuals (slots 154-161), the Add*State/Remove*State helpers
// @0x366624..0x366a08, and the _GLOBAL__sub_I_* static initializer.

#pragma once

#include "al_node.h"

#include <cstdint>
#include <cstddef>

namespace dgf {
namespace gfx {
namespace al {

// ── The widget's auxiliary types (the 32-bit layouts, re-implemented) ───────

// ALWidgetImp array sub-object (0x18 bytes in 32-bit: vtable @+0, flag04 u16
// @+4, flag06 u16 @+6, elements @+8, stride @+0xc, count @+0x10, cap @+0x14).
// Seven of them live inside ALWidgetImp: @0x90, @0xa8 (base-constructed),
// @0xfc, @0x144, @0x15c, @0x180, @0x19c (the ctor-constructed five).
struct ALWidgetArray {
    const void* vtable;  // @+0
    uint16_t    flag04;  // @+4
    uint16_t    flag06;  // @+6
    void*       elements; // @+8
    uint32_t    stride;  // @+0xc
    uint32_t    count;   // @+0x10
    uint32_t    cap;     // @+0x14
};

// The widget's "model" view: the ALNodeImp+0x70 object (al_node.h's ModelMat)
// extended with the camera/viewport float pair @+0x28 read by
// CursorRectRefresh and FitCollisionRefresh.
struct WidgetModelMat {
    const void* vtable;      // @+0x00
    uint8_t     pad14[0x14]; // → @+0x14 (the MatStateS* word)
    void*       screenHolder; // @+0x18 (the screen object)
    uint8_t     pad20[0x8];  // → @+0x28
    float       cam[2];      // @+0x28 (the camera/viewport offset floats)
};

// A pad-move-list element (8 bytes): { pad @+0, moveWidget @+4 }.
struct PadMoveElem {
    void* pad;        // @+0
    void* moveWidget; // @+4
};

// A remove-state-list element (8 bytes): { flag u8 @+0, state u16 @+2,
// func u32 @+4 (the script-function pointer; the Thumb bit is set in the
// original's literals) }.
struct RemoveStateElem {
    uint8_t  flag;   // @+0
    uint16_t state;  // @+2
    uint32_t func;   // @+4
};

// A master-list element (8 bytes, inside ALWidgetGlobal::masterList):
// { type @+0, master @+4 }.
struct MasterElem {
    uint32_t type;    // @+0
    void*    master;  // @+4
};

// The ALWidgetImp global counter object (the original's static @0x75004fb8).
struct ALWidgetGlobal {
    uint8_t  pad0[4];           // @+0x00
    uint32_t useCount;          // @+0x04 (the ctor++ / D1--)
    uint8_t  pad8[0x28];        // @+0x08
    void*    sharedPad;         // @+0x30 (the shared ALPadImp; the ctor -> +0x124)
    uint8_t  pad34[8];          // @+0x34
    void*    masterListElements; // @+0x3c
    uint32_t masterListStride;   // @+0x40
    uint32_t masterListCount;    // @+0x44
    uint8_t  pad48[0x48];       // @+0x48
    void*    field50;           // @+0x50 (SetPointingDevice's current device)
    uint8_t  pad54[0x1c];       // @+0x54
    void*    field70;           // @+0x70 (the AddInvalidState base-ctor arg)
    uint8_t  pad74[0x18];       // @+0x74
    uint32_t count8c;           // @+0x8c (the ctor's pointing-device counter)
    void*    flag90;            // @+0x90 (the pointing-device node)
    void*    instance94;        // @+0x94 (the ALPointingDeviceImp instance)
    uint8_t  pad98[0x180];      // @+0x98
    void*    field218;          // @+0x218
};

class ALWidgetImp;  // the class below

// ALWidgetBase_Ctor(self, bind, drawFunc) — the base constructor
// ALWidgetBaseImp::ALWidgetBaseImp @0x35dbe0. (The 4-arg ctor calls it with
// (this, bind, drawFunc); `bind` arrives at the original's [sp+0x28] - the
// first stack argument - a codegen artifact; the port passes it directly.)
inline void ALWidgetBase_Ctor(void* self, void* bind, void* drawFunc);
// ALWidgetImp_TypeTable — the type table object (the original's pointer
// @0x6100e810). The ctor reads field +0x1c into this->+0xf4;
// GetIntfClassName returns the object pointer itself.
inline void* ALWidgetImp_TypeTable();
// ALWidgetImp_Global — the global counter object (0x75004fb8).
inline ALWidgetGlobal& ALWidgetImp_Global();
// The array vtable literals (the ctor / D1 write these at the sub-objects):
inline const void* ALWidgetArray_Base1_Vtable();  // 0x404350 (the D1 re-point)
inline const void* ALWidgetArray_1_Vtable();      // 0x433558 (arr @+0xfc)
inline const void* ALWidgetArray_23_Vtable();     // 0x47b290 (arr @+0x144/@+0x15c)
inline const void* ALWidgetArray_4_Vtable();      // 0x47b2c8 (arr @+0x180)
inline const void* ALWidgetArray_5_Vtable();      // 0x47b300 (arr @+0x19c)
// The base-ctor (ALWidgetBaseImp::ALWidgetBaseImp @0x35dbe0) array vtables:
inline const void* ALWidgetArray_Base0_Vtable();   // 0x47b220 (arr0 @+0x90)
inline const void* ALWidgetArray_Base0b_Vtable();  // 0x47b258 (arr0b @+0xa8)
inline const void* ALWidgetBase_D1_Vtable();       // 0x47dc60 (the D1 base re-point)
// ALWidget_Alloc / ALWidget_Free / ALWidget_FreeArray — the original's
// operator new (0x2b3938, the sized form with the file/line tags) and the
// operator delete (0x2b36ec) / delete[] (0x2b370c).
inline void* ALWidget_Alloc(size_t size, uint32_t line);
inline void ALWidget_Free(void* p);
inline void ALWidget_FreeArray(void* p);
// ALGroupNodeImp_D1(self) — the base destructor @0x251bf4.
inline void ALGroupNodeImp_D1(void* self);
// ALRefObjectBaseImp_D1(subobj) — the array sub-object destructor @0x225570.
inline void ALRefObjectBaseImp_D1(void* subobj);
// ALArrayBase_Add(arr, a, b) — ALArrayBaseImp::Add @0x246028; grows the array
// by one element and returns a pointer to the new slot (null on OOM).
inline void* ALArrayBase_Add(void* arr, void* a, void* b);
// ALArrayBase_Remove(arr, index) — ALArrayBaseImp::Remove @0x2460b4.
inline void ALArrayBase_Remove(void* arr, uint32_t index);
// ALNodeImp_SetScene / SetScreen / AddCollision — the base (inherited)
// virtuals the ported overrides call through: 0x25a208 / 0x251688 / 0x250104.
inline void ALNodeImp_SetScene(void* self, void* scene);
inline void ALNodeImp_SetScreen(void* self, void* screen);
inline void ALNodeImp_AddCollision(void* self, void* col);
// ALNodeImp_SetDisp(node, on) — the inherited virtual @0x24fe98 (vtable slot
// 80), called by CursorRectRefresh on the cursor.
inline void ALNodeImp_SetDisp(void* self, uint32_t on);
// ALNodeImp_GetGroupMaster(node) — the inherited virtual @0x24f3a8 (vtable
// slot 97; the ctor's tail calls it directly - devirtualized).
inline const ALWidgetImp* ALNodeImp_GetGroupMaster(const void* self);
// ALWidgetBase_IsCompose(node) — ALWidgetBaseImp::IsCompose @0x3669fc
// (vtable slot 141; inherited - the base class is out of scope).
inline uint32_t ALWidgetBase_IsCompose(const void* self);
// ALRefObject_AddRef / Release — the inherited virtuals @0x19e93c / @0x24814c
// (vtable slots 3/4).
inline void ALRefObject_AddRef(void* self);
inline void ALRefObject_Release(void* self);
// ALWidgetImp_GetOwner(self) — ALWidgetImp::GetOwner @0x36cdc4 (a direct
// call in SetOwner; the body is out of scope).
inline void* ALWidgetImp_GetOwner(void* self);
// ALWidgetNode_V181 / V180 — the owner object's vtable slots 181/180 calls
// (SetOwner's composite paths; the ALComposeWidgetImp class is out of scope).
inline void ALWidgetNode_V181(void* owner, void* w);
inline void ALWidgetNode_V180(void* owner, void* w);
// ALCompose_AddOwner(owner, w) — the 0x257150 call (SetOwner's compose path).
inline void ALCompose_AddOwner(void* owner, void* w);
// ALWidgetImp_Fn24bee8(self) — the 0x24bee8 call (SetOwner's pad paths).
inline void ALWidgetImp_Fn24bee8(void* self);
// ALPad_Fn2f06c4 / ALPad_AddMessageTarget / ALPad_V3 — the pad operations:
// 0x2f06c4, 0x2f06a8 (AddMessageTarget(pad, w, -1)), and the pad's vtable[3].
inline void ALPad_Fn2f06c4(void* pad, void* w);
inline void ALPad_AddMessageTarget(void* pad, void* w, int32_t id);
inline void ALPad_V3(void* pad);
// ALCollision_SetAttribute(col, attr) — 0x2d8ac0 (AddCollision's gate).
inline void ALCollision_SetAttribute(void* col, uint32_t attr);
// ALCollisionManager_SetTargetAttribute(cm, a, b) — 0x2d8b88 (the ctor's tail).
inline void ALCollisionManager_SetTargetAttribute(void* cm, uint32_t a, uint32_t b);
// ALCollisionManager_Instance / Instance2 — the collision-manager instance
// pointers @0x7300b7f8 / @0x7300bb6c.
inline void* ALCollisionManager_Instance();
inline void* ALCollisionManager_Instance2();
// ALCollisionManager_Create() — the 0x2dc5b8 lazy-create (AddFitCollision).
inline void* ALCollisionManager_Create();
// ALCollision_Create(p, type, static34ec, mgr) — the fit-collision
// constructor 0x2d6778 (register order of the original call).
inline void ALCollision_Create(void* p, uint32_t type, void* static34ec, void* mgr);
// ALCollision_Static34ec — the collision static @0x730034ec (the
// ALCollision_Create arg).
inline void* ALCollision_Static34ec();
// ALCollision_Static372c / ALFitCollision_Vtable — the collision static
// @0x7300372c + the fit-collision vtable literal (0x461490). Both are
// 32-bit words in the original (the 0x98-byte fit-collision object: the
// static is a word at +0x8c, the vtable a word at +0, the rect u16s at
// +0x90..+0x97).
inline uint32_t ALCollision_Static372c();
inline uint32_t ALFitCollision_Vtable();
// ALFitCollision_RectStatic — the fit-rect static (4 u16 @0x73001294).
inline const uint16_t* ALFitCollision_RectStatic();
// ALFitCollision_UpdateRect(fitCol, rect) — the fit-collision's vtable[74]
// call (0x35b1d8/e4 in FitCollisionRefresh; the class is out of scope).
inline void ALFitCollision_UpdateRect(void* fitCol, const int16_t* rect);
// ALWidgetImp_DoClick(w, rect, arg) — the cursor's vtable slot 149 (0x3633f8;
// the body is out of scope, but CursorRectRefresh dispatches to it).
inline void ALWidgetImp_DoClick(void* w, const int16_t* rect, void* arg);
// ALWidgetImp_State154/159/161 — the state-machine vtable slots 154
// (@0x35e3e4), 159 (@0x35f130) and 161 (@0x35f740) the AddState thunks and
// SetFocus dispatch to (the bodies are out of scope).
inline void ALWidgetImp_State154(void* w, void* a, void* b);
inline void ALWidgetImp_State159(void* w, void* a, void* b);
inline void ALWidgetImp_State161(void* w, uint32_t v);
// ALWidgetImp_FitV176(self) — the this->vtable[176] call (0x361b10;
// AddFitCollision's refresh hook; the body is out of scope).
inline void ALWidgetImp_FitV176(void* self);
// ALWidgetSkin_SetSkin(self, master) — ALWidgetImp::SetSkin @0x3610dc (the
// ctor's master-list path; the body is out of scope).
inline void ALWidgetSkin_SetSkin(void* self, void* master);
// ALWidgetImp_CreatePointingDeviceNode — the pointing-device node factory
// @0x35fe00 (it never reads `this`; the ctor's tail calls it).
inline void ALWidgetImp_CreatePointingDeviceNode();
// ALPointingDevice_GetDevice — ALPointingDeviceImp::GetDevice @0x36cda0 (the
// ctor's tail calls it with r0 = 0 when G+0x94 is null).
inline void* ALPointingDevice_GetDevice();
// ALWidgetImp_SetPointingDevice(device) — 0x360018 (it uses only r0 = device).
inline void ALWidgetImp_SetPointingDevice(void* device);
// ALWidgetImp_IntfName0 / IntfName1 — CreateIntf's string literals
// (0x00444718 / 0x0047b0b0).
inline const char* ALWidgetImp_IntfName0();
inline const char* ALWidgetImp_IntfName1();
// ALWidgetIntf_V1(intf) — the previous intf object's vtable[1] call
// (CreateIntf's 0x35bd30-34).
inline void ALWidgetIntf_V1(void* intf);

// ALWidgetIntf — the 0x8-byte intf buffer (the original's two 32-bit words:
// the name pointer @0x00 + the ALWidgetImp back-pointer @0x04). The port's
// two 64-bit words double the 32-bit size (the ALTask convention, see
// al_task_imp.h's ALTask struct; ALWidget_Alloc still records the original's
// 0x8 request).
class ALWidgetImp;
struct ALWidgetIntf {
    const char* name;    // @0x00 (IntfName1 - final; IntfName0 is transient)
    ALWidgetImp* imp;    // @0x04 (the ALWidgetImp back-pointer)
};

// ALWidgetImp — the widget implementation (the 64-bit re-implementation).
class ALWidgetImp {
public:
    // ── Fields (the 64-bit layout; the comments give the 32-bit offsets) ──
    uint16_t    refCount;        // @0x04 (the u16 refcount)
    void*       intf;            // @0x08 (the 8-byte interface object; CreateIntf)
    void*       scene;           // @0x38 (SetScene's stored scene)
    void*       stateArr;        // @0x48 (the state-array object)
    // @0x54 (the ALVector) and @0x70 (ModelMat) are the ALNodeImp base fields;
    // the port names the model object directly:
    WidgetModelMat* modelMat;    // @0x70 (the screen-holder / camera owner)
    uint16_t    stateCur;        // @0xc0 (GetCurrentState's u16 view)
    uint16_t    statePrev;       // @0xc2 (GetPrevState)
    void*       stateList;       // @0xc4 (copied by the Add*State helpers)
    uint16_t    stateC8;         // @0xc8
    uint16_t    stateCa;         // @0xca
    uint8_t     stateCc;         // @0xcc
    uint16_t    stateCe;         // @0xce
    void*       fitCol;          // @0xd0 (the fit-collision object)
    uint8_t     fitColFlag;      // @0xd4
    uint8_t     bytesDc[8];      // @0xdc..+0xe4 (1,1,0,0,... in the ctor)
    ALWidgetImp* cursor;         // @0xd8 (the cursor widget; GetCursor)
    uint32_t    type;            // @0xf0 (the widget type ID)
    void*       typeTable;       // @0xf4 (the type table's +0x1c field)
    uint32_t    fieldF8;         // @0xf8
    ALWidgetArray arr1;          // @0xfc  (vtable 0x433558, stride 4)
    uint16_t    width;           // @0x114 (i16)
    uint16_t    height;          // @0x116 (i16)
    uint32_t    field118;        // @0x118
    uint32_t    field11c;        // @0x11c
    ALWidgetImp* skin;           // @0x120 (the skin widget)
    void*       pad;             // @0x124 (the ALPadImp; G+0x30 in the ctor)
    void*       enterFunc;       // @0x128 (DoEnter's tail function)
    void*       exitFunc;        // @0x12c (DoExit's tail function)
    void*       field130;        // @0x130
    void*       field134;        // @0x134
    void*       field138;        // @0x138
    void*       field13c;        // @0x13c
    ALWidgetArray arr2;          // @0x144 (vtable 0x47b290, stride 8)
    ALWidgetArray arr3;          // @0x15c (vtable 0x47b290, stride 8; removeStateList)
    ALWidgetImp* child3;         // @0x174 (the 3rd scene/screen child)
    void*       field178;        // @0x178
    uint8_t     bytes17c[4];     // @0x17c..+0x17f
    ALWidgetArray arr4;          // @0x180 (vtable 0x47b2c8, stride 8)
    ALWidgetArray arr5;          // @0x19c (vtable 0x47b300, stride 8; padMoveList)
    // The base-constructed arrays (ALWidgetBase_Ctor writes their vtables):
    ALWidgetArray arr0;          // @0x90 (elements @+0x98, count @+0xa0)
    ALWidgetArray arr0b;         // @0xa8 (elements @+0xb0, count @+0xb8)

    // ── The constructor @ 0x3611a4 ─────────────────────────────────────────
    // ALWidgetImp(ALComposeWidgetImp* owner, u32 type, ALDrawFunc drawFunc,
    // ALPropBind* bind). The original:
    //   0x3611b2   ALWidgetBaseImp::C1(bind, drawFunc)   // the base ctor
    //   0x3611d6   vtable = 0x47e838                     // (the compiler sets it)
    //   0x3611dc   this->+0xf4 = *(0x6100e810) + 0x1c    // the type-table field
    //   0x3611e4/ea this->+0x108 = 4; this->+0xf0 = type
    //   (zero: +0xc0/+0xc2 u16, +0xc4, +0xd0, +0xd8, +0xdd..+0xe3, +0xe5..+0xec,
    //    +0xf8, +0x102, +0x104, +0x10c, +0x110, +0x120, +0x128, +0x12c, +0x130,
    //    +0x134..+0x13c, +0x14a, +0x14c, +0x154, +0x158, +0x162, +0x164, +0x16c,
    //    +0x170, +0x174, +0x178, +0x17c..+0x17f, +0x186, +0x188, +0x190, +0x194,
    //    +0x198, +0x1a2, +0x1a4, +0x1ac, +0x1b0, +0x118, +0x11c)
    //   0x361254/5c/60/94/a8/d4/04/1c/20: arr vtables 0x433558/0x47b290 x2/
    //   0x47b2c8/0x47b300 + flag04 = 1 (+0xdc/+0xe4 = 1, +0x100/+0x148/+0x160/
    //   +0x184/+0x1a0 = 1) + strides 4/8/8/8/8
    //   0x361264/6e pad = G+0x30 (the shared pad)
    //   0x3612f4/0x36132c G.useCount++
    //   0x36132e   SetOwner(owner)        // the 0x35c534 clone (a
    //   constprop of the generic 0x35d6dc; the port calls the generic form)
    //   0x361338..4c zero +0xc8/+0xca/+0xcc/+0xce/+0x114/+0x116 (u16 x6)
    //   0x361350   if (type + 1 != 0):    // type != 0xffffffff
    //     0x361352     scan G.masterList (elements/stride/count @G+0x3c/+0x40/+0x44)
    //     for elem->type == type (elem: {u32 type, void* master}); if found:
    //     0x3613ee       master->DoResize(master, this)   // vtable[148]
    //     0x3613fa       this->SetSkin(this, master)      // 0x3610dc
    //     0x361404       master->Release()                // vtable[4]
    //   0x361384   master = GetGroupMaster()             // 0x24f3a8 (direct)
    //   0x36138c   if (master && master != this && (u16)master->GetObjectType()
    //              == 0x4457 && master->IsCompose())     // vtable[64]/[141]
    //                 -> skip the AddMessageTarget
    //   0x3613a4   if (pad) pad->AddMessageTarget(pad, this, -1)  // 0x2f06a8
    //   0x3613b6   if (pad) pad->vtable[3](pad)
    //   0x3613c2   cm = *(0x7300b7f8); if (!cm) return
    //   0x3613ce   G.count8c++; if (G.flag90 != 0) return
    //   0x361408   CreatePointingDeviceNode(); pd = G.instance94;
    //   0x361436   if (!pd) pd = GetDevice(0); SetPointingDevice(pd);
    //   0x361416   cm->SetTargetAttribute(0x80000000, 0x40000000)
    ALWidgetImp(void* owner, uint32_t type_, void* drawFunc, void* bind)
        : refCount(0), intf(nullptr), scene(nullptr), stateArr(nullptr),
          modelMat(nullptr), stateCur(0), statePrev(0), stateList(nullptr),
          stateC8(0), stateCa(0), stateCc(0), stateCe(0), fitCol(nullptr),
          fitColFlag(0), bytesDc{0, 0, 0, 0, 0, 0, 0, 0}, cursor(nullptr),
          type(0), typeTable(nullptr), fieldF8(0), width(0), height(0),
          field118(0), field11c(0), skin(nullptr), pad(nullptr),
          enterFunc(nullptr), exitFunc(nullptr), field130(nullptr),
          field134(nullptr), field138(nullptr), field13c(nullptr),
          child3(nullptr), field178(nullptr), bytes17c{0, 0, 0, 0} {
        ALWidgetBase_Ctor(this, bind, drawFunc);  // 0x3611b2
        // 0x35dc14-5a: the base ctor's arr0 (+0x90) / arr0b (+0xa8) init (the
        // ALWidgetBase_Ctor seam is a no-op in the fixture; the port performs
        // the base ctor's writes here): vtable 0x47b220 / 0x47b258, flag04 = 1,
        // flag06 = 0, elements = null, stride = 8, count = 0, cap = 0.
        arr0.vtable = ALWidgetArray_Base0_Vtable();
        arr0.flag04 = 1;  arr0.flag06 = 0;
        arr0.elements = nullptr;  arr0.stride = 8;
        arr0.count = 0;  arr0.cap = 0;
        arr0b.vtable = ALWidgetArray_Base0b_Vtable();
        arr0b.flag04 = 1;  arr0b.flag06 = 0;
        arr0b.elements = nullptr;  arr0b.stride = 8;
        arr0b.count = 0;  arr0b.cap = 0;
        // 0x3611c4/dc: the type table's +0x1c field.
        typeTable = (void*)((char*)ALWidgetImp_TypeTable() + 0x1c);
        // 0x361260: arr1 (+0xfc) — vtable 0x433558, stride 4.
        arr1.vtable = ALWidgetArray_1_Vtable();
        arr1.flag04 = 1;  arr1.flag06 = 0;
        arr1.elements = nullptr;  arr1.stride = 4;
        arr1.count = 0;  arr1.cap = 0;
        // 0x36127c/80: arr2 (+0x144) / arr3 (+0x15c) — vtable 0x47b290, stride 8.
        arr2.vtable = ALWidgetArray_23_Vtable();
        arr2.flag04 = 1;  arr2.flag06 = 0;
        arr2.elements = nullptr;  arr2.stride = 8;
        arr2.count = 0;  arr2.cap = 0;
        arr3.vtable = ALWidgetArray_23_Vtable();
        arr3.flag04 = 1;  arr3.flag06 = 0;
        arr3.elements = nullptr;  arr3.stride = 8;
        arr3.count = 0;  arr3.cap = 0;
        // 0x36131c/20: arr4 (+0x180) — 0x47b2c8; arr5 (+0x19c) — 0x47b300.
        arr4.vtable = ALWidgetArray_4_Vtable();
        arr4.flag04 = 1;  arr4.flag06 = 0;
        arr4.elements = nullptr;  arr4.stride = 8;
        arr4.count = 0;  arr4.cap = 0;
        arr5.vtable = ALWidgetArray_5_Vtable();
        arr5.flag04 = 1;  arr5.flag06 = 0;
        arr5.elements = nullptr;  arr5.stride = 8;
        arr5.count = 0;  arr5.cap = 0;
        // 0x3611ea: the type ID.
        type = type_;
        // 0x361254/5c: +0xdc = +0xe4 = 1.
        bytesDc[0] = 1;  bytesDc[4] = 1;
        // 0x361264/6e: the shared pad.
        pad = ALWidgetImp_Global().sharedPad;
        // 0x3612f4/0x36132c: the global use-count.
        ALWidgetImp_Global().useCount++;
        // 0x36132e: SetOwner (the original calls the 0x35c534 clone - a
        // constprop of the generic 0x35d6dc; the port calls the generic form).
        SetOwner(owner);
        // 0x361338..4c: the state u16s + the width/height.
        stateC8 = 0;  stateCa = 0;  stateCc = 0;  stateCe = 0;
        width = 0;    height = 0;
        // 0x361350..0x361382: the master-list scan.
        if (type_ + 1u != 0u) {  // type != 0xffffffff
            ALWidgetGlobal& g = ALWidgetImp_Global();
            const uint32_t mcount = g.masterListCount;
            const MasterElem* ml = (const MasterElem*)g.masterListElements;
            if (ml != nullptr && mcount > 0) {
                void* master = nullptr;
                if (ml[0].type == type_) master = ml[0].master;
                for (uint32_t i = 1; master == nullptr && i < mcount; i++)
                    if (ml[i].type == type_) master = ml[i].master;
                if (master != nullptr) {
                    reinterpret_cast<ALWidgetImp*>(master)->DoResize(this);  // master->vtable[148]
                    ALWidgetSkin_SetSkin(this, master);      // 0x3613fa
                    ALRefObject_Release(master);             // master->vtable[4]
                }
            }
        }
        // 0x361384..0x3613c0: the pad / group-master block.
        const ALWidgetImp* master = ALNodeImp_GetGroupMaster(this);
        const bool masterCompose =
            master != nullptr && master != this &&
            (uint16_t)master->GetObjectType() == 0x4457 &&
            ALWidgetBase_IsCompose(master) != 0;
        if (!masterCompose && pad != nullptr)
            ALPad_AddMessageTarget(pad, this, -1);  // 0x3613b2
        if (pad != nullptr)
            ALPad_V3(pad);                          // 0x3613c0: pad->vtable[3]
        // 0x3613c2..0x361420: the collision-manager / pointing-device tail.
        void* cm = ALCollisionManager_Instance();
        if (cm == nullptr) return;
        ALWidgetImp_Global().count8c++;          // 0x3613d8
        if (ALWidgetImp_Global().flag90 == nullptr) {
            ALWidgetImp_CreatePointingDeviceNode(); // 0x361408
            void* pd = ALWidgetImp_Global().instance94;  // 0x36140c
            if (pd == nullptr)
                pd = ALPointingDevice_GetDevice();  // 0x361436 (r0 = 0 in the original)
            ALWidgetImp_SetPointingDevice(pd);      // 0x361412
            ALCollisionManager_SetTargetAttribute(cm, 0x80000000, 0x40000000);  // 0x361420
        }
        return;
    }

    // The D1 destructor @ 0x35caf8. The original:
    //   0x35cb06/1c G.useCount--;
    //   0x35cb12/18 arr5: count = 0; vtable = 0x404350; if (elements) delete[];
    //   0x35cb24/28 ~ALArrayBase(arr5);
    //   (the same for arr4 @0x180, arr3 @0x15c, arr2 @0x144, arr1 @0xfc)
    //   0x35cba2/b6 arr0b @0xa8: count = 0; vtable = 0x404350; vtable(this) =
    //   0x47dc60 (the base D1 re-point, 0x35cbaa); if (elements) delete[];
    //   ~ALArrayBase(arr0b);
    //   0x35cbc4/d2 arr0 @0x90: the same;
    //   0x35cbdc ALGroupNodeImp::D1(this).
    // (D0 @ 0x35cc80 = D1 + operator delete - the compiler generates it.)
    virtual ~ALWidgetImp() {
        ALWidgetImp_Global().useCount--;                       // 0x35cb06/1c
        arr5.count = 0;                                        // 0x35cb12
        arr5.vtable = ALWidgetArray_Base1_Vtable();            // 0x35cb18
        if (arr5.elements != nullptr) ALWidget_FreeArray(arr5.elements);
        ALRefObjectBaseImp_D1(&arr5);                          // 0x35cb24/28
        void* e = arr4.elements;
        arr4.vtable = ALWidgetArray_Base1_Vtable();
        arr4.count = 0;
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr4);
        e = arr3.elements;
        arr3.vtable = ALWidgetArray_Base1_Vtable();
        arr3.count = 0;
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr3);
        e = arr2.elements;
        arr2.vtable = ALWidgetArray_Base1_Vtable();
        arr2.count = 0;
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr2);
        e = arr1.elements;
        arr1.vtable = ALWidgetArray_Base1_Vtable();
        arr1.count = 0;
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr1);
        e = arr0b.elements;
        arr0b.vtable = ALWidgetArray_Base1_Vtable();           // 0x35cba2
        arr0b.count = 0;                                       // 0x35cbac
        // (the original re-points the object's vtable at 0x47dc60 here,
        // 0x35cbaa - g++ does the base re-point itself);
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr0b);                         // 0x35cbba
        e = arr0.elements;
        arr0.vtable = ALWidgetArray_Base1_Vtable();            // 0x35cbc4
        arr0.count = 0;                                        // 0x35cbc8
        if (e != nullptr) ALWidget_FreeArray(e);
        ALRefObjectBaseImp_D1(&arr0);                          // 0x35cbd2/6
        ALGroupNodeImp_D1(this);                               // 0x35cbda/dc
    }

    // ── The virtuals (declared in the original slot order) ─────────────────

    // CreateIntf @ 0x35bd04 (original vtable slot 0). The original:
    //   p = new[8](file @0x48000450, "" @0x4800a858, 0x7d2)
    //   *p = 0x00444718 (IntfName0); *(p+4) = this
    //   if (this->+0x8) (+0x8)->vtable[1](+0x8)
    //   *p = 0x0047b0b0 (IntfName1); this->+0x8 = p; return p
    // The original's writes are 32-bit word stores (stm {r3,r5} / str), so the
    // two words are independent; the port keeps them separate ALWidgetIntf
    // 64-bit fields (a plain *(p+4) store would overlap word 0).
    virtual void* CreateIntf() {
        ALWidgetIntf* p =
            static_cast<ALWidgetIntf*>(ALWidget_Alloc(0x8, 0x7d2));
        p->name = ALWidgetImp_IntfName0();  // 0x35bd22/28 (transient)
        p->imp = this;                      // 0x35bd28 (stm {r3,r5})
        if (intf != nullptr)
            ALWidgetIntf_V1(intf);              // 0x35bd30-34
        p->name = ALWidgetImp_IntfName1();  // 0x35bd36/38 (the final *p)
        intf = p;                               // 0x35bd3a
        return p;
    }

    // GetIntfClassName @ 0x366a28 (slot 10): returns the pointer stored at
    // 0x6100e810 (the type table object itself).
    virtual const char* GetIntfClassName() {
        return (const char*)ALWidgetImp_TypeTable();
    }

    // SetScene @ 0x35b69c (slot 61). The original:
    //   if (this->+0x38 == scene) return;
    //   base SetScene(this, scene);          // 0x25a208
    //   if (this->+0xd8)  (+0xd8)->vtable[61](obj, scene);
    //   if (this->+0x120) (+0x120)->vtable[61](obj, scene);
    //   if (this->+0x174) (+0x174)->vtable[61](obj, scene);
    virtual void SetScene(void* scene_) {
        if (scene == scene_) return;           // 0x35b6a4
        ALNodeImp_SetScene(this, scene_);      // 0x35b6a8
        if (cursor != nullptr) cursor->SetScene(scene_);   // 0x35b6b2-ba
        if (skin != nullptr)   skin->SetScene(scene_);     // 0x35b6c2-ca
        if (child3 != nullptr) child3->SetScene(scene_);   // 0x35b6d2-de
    }

    // GetObjectType @ 0x366a34 (slot 64): the constant 0x20204457.
    virtual uint32_t GetObjectType() const { return 0x20204457; }

    // AddCollision @ 0x35b660 (slot 98). The original:
    //   if (col->+0x30 == 0) col->SetAttribute(col, 0x40000000);  // 0x2d8ac0
    //   tail: base AddCollision(this, col);                       // 0x250104
    virtual void AddCollision(void* col) {
        if (*(void**)((char*)col + 0x30) == nullptr)
            ALCollision_SetAttribute(col, 0x40000000);  // 0x35b66c/70
        ALNodeImp_AddCollision(this, col);      // 0x35b67c (tail)
    }

    // SetScreen @ 0x35b828 (slot 103). The original:
    //   old = modelMat->+0x18 (the screen holder);
    //   if (screen == old) return;
    //   base SetScreen(this, screen);          // 0x251688
    //   if (this->+0xd8)  (+0xd8)->vtable[103](obj, screen);
    //   if (this->+0x120) (+0x120)->vtable[103](obj, screen);
    //   if (this->+0x174) (+0x174)->vtable[103](obj, screen);
    virtual void SetScreen(void* screen_) {
        const void* old = modelMat->screenHolder;  // 0x35b828/30 (no null check)
        if (screen_ == old) return;                // 0x35b832
        ALNodeImp_SetScreen(this, screen_);        // 0x35b836
        if (cursor != nullptr) cursor->SetScreen(screen_);   // 0x35b840-48
        if (skin != nullptr)   skin->SetScreen(screen_);     // 0x35b84a-58
        if (child3 != nullptr) child3->SetScreen(screen_);   // 0x35b85a-6c
    }

    // GetCurrentState @ 0x366a50 (slot 137): the u16 @+0xc0.
    virtual uint32_t GetCurrentState() const { return stateCur; }
    // GetPrevState @ 0x366a58 (slot 138): the u16 @+0xc2.
    virtual uint32_t GetPrevState() const { return statePrev; }
    // AddCloseState @ 0x366a04 (slot 143): returns 0.
    virtual uint32_t AddCloseState() { return 0; }

    // DoDecision @ 0x35b0bc (slot 146) — bx lr (a no-op stub in this port).
    virtual void DoDecision() {}
    // DoDecisionFinish @ 0x35b0c0 (slot 147) — bx lr (a no-op stub).
    virtual void DoDecisionFinish() {}
    // DoResize @ 0x35afc0 (slot 148) — bx lr (a no-op stub).
    virtual void DoResize(void* /*w*/) {}

    // DoEnter @ 0x35b0c4 (slot 151). The original:
    //   if (this->+0x128 == 0) return;         // the enter function
    //   if (this->+0x8 == 0) return;           // the intf object
    //   tail: enterFunc(intf, arg1);
    virtual void DoEnter(void* arg1) {
        void* enter = enterFunc;               // 0x35b0c8
        if (enter == nullptr) return;          // 0x35b0cc
        void* p = intf;                        // 0x35b0ce
        if (p == nullptr) return;              // 0x35b0d0
        typedef void (*EnterFn)(void*, void*);
        reinterpret_cast<EnterFn>(enter)(p, arg1);  // 0x35b0d2/da (tail)
    }
    // DoExit @ 0x35b0e8 (slot 152) — the same with the exit function @+0x12c.
    virtual void DoExit(void* arg1) {
        void* exit_ = exitFunc;                // 0x35b0ec
        if (exit_ == nullptr) return;          // 0x35b0f0
        void* p = intf;                        // 0x35b0f2
        if (p == nullptr) return;              // 0x35b0f4
        typedef void (*ExitFn)(void*, void*);
        reinterpret_cast<ExitFn>(exit_)(p, arg1);  // 0x35b0f6/fe (tail)
    }

    // IsNeedVerScroll @ 0x366a44 (slot 162): returns 0.
    virtual uint32_t IsNeedVerScroll() const { return 0; }
    // IsNeedHorScroll @ 0x366a48 (slot 163): returns 0.
    virtual uint32_t IsNeedHorScroll() const { return 0; }
    // GetFont @ 0x366a4c (slot 164): returns 0.
    virtual void* GetFont() const { return nullptr; }

    // GetCursor @ 0x35d5dc (slot 165, const). The original:
    //   if (this->+0xd8) return this->+0xd8;
    //   m  = GetGroupMaster();                 // vtable[97]
    //   if (!m || m == this || (u16)m->GetObjectType() != 0x4457
    //       || !m->IsCompose()) return 0;      // vtable[64]/[141]
    //   m2 = GetGroupMaster();                 // vtable[97] again
    //   if (!m2 || m2 == this || (u16)m2->GetObjectType() != (u16)m->GetObjectType()
    //       || !m2->IsCompose()) <GCC null-tail crash stub in the original>;
    //   tail: return m2->GetCursor();          // m2->vtable[165]
    virtual const ALWidgetImp* GetCursor() const {
        if (cursor != nullptr) return cursor;  // 0x35d5e2/e6
        const ALWidgetImp* m = ALNodeImp_GetGroupMaster(this);  // 0x35d5f4
        if (m == nullptr || m == this ||
            (uint16_t)m->GetObjectType() != 0x4457 ||
            ALWidgetBase_IsCompose(m) == 0)
            return nullptr;
        const ALWidgetImp* m2 = ALNodeImp_GetGroupMaster(this); // 0x35d628
        // The original's m2 failure paths are GCC null-tail crash stubs (the
        // function assumes a well-formed group); modelled as nullptr here.
        if (m2 == nullptr || m2 == this ||
            (uint16_t)m2->GetObjectType() != (uint16_t)m->GetObjectType() ||
            ALWidgetBase_IsCompose(m2) == 0)
            return nullptr;
        return m2->GetCursor();                // 0x35d642/48 (tail)
    }

    // SetOwner @ 0x35d6dc (slot 166). The original's CFG (m2 = the first
    // GetGroupMaster check converges - both branches hit the owner check; a
    // compiler remnant of the 0x35c534 clone):
    //   if (!owner) return;
    //   m4 = GetGroupMaster();
    //   if (m4 && m4 != this && (u16)m4->GetObjectType() == 0x4457):
    //     if (m4->IsCompose()) { AddRef(); o = GetOwner(); o->vtable[181](o, this);
    //         if (owner) { owner->fn(owner, this) [0x257150]; this->fn(this) [0x24bee8]; }
    //     } else if (pad) { pad->fn(pad, this) [0x2f06c4]; this->fn(this) [0x24bee8]; }
    //   m5 = GetGroupMaster();
    //   if (m5 && m5 != this && (u16)m5->GetObjectType() == 0x4457
    //       && m5->IsCompose()) { o = GetOwner(); tail: o->vtable[180](o, this); }
    //   if (pad) tail: pad->AddMessageTarget(pad, this, -1);  // 0x2f06a8
    virtual void SetOwner(void* owner) {
        (void)ALNodeImp_GetGroupMaster(this);  // 0x35d6e8 (converging check)
        if (owner == nullptr) return;          // 0x35d784
        const ALWidgetImp* m4 = ALNodeImp_GetGroupMaster(this);  // 0x35d712
        bool m4Compose = false;
        if (m4 != nullptr && m4 != this &&
            (uint16_t)m4->GetObjectType() == 0x4457) {  // 0x35d72c
            m4Compose = (ALWidgetBase_IsCompose(m4) != 0);  // 0x35d78e
            if (m4Compose) {
                ALRefObject_AddRef(this);               // 0x35d798: vtable[3]
                void* o = ALWidgetImp_GetOwner(this);   // 0x35d79e
                ALWidgetNode_V181(o, this);             // 0x35d7a2-aa
            }
        }
        if (m4Compose) {
            ALCompose_AddOwner(owner, this);    // 0x35d740 (owner != 0 here)
            ALWidgetImp_Fn24bee8(this);         // 0x35d744/46
        } else if (pad != nullptr) {
            ALPad_Fn2f06c4(pad, this);          // 0x35d736
            ALWidgetImp_Fn24bee8(this);         // 0x35d744/46
        }
        const ALWidgetImp* m5 = ALNodeImp_GetGroupMaster(this);  // 0x35d752
        if (m5 != nullptr && m5 != this &&
            (uint16_t)m5->GetObjectType() == 0x4457) {  // 0x35d76c
            if (ALWidgetBase_IsCompose(m5) != 0) {  // 0x35d7b6
                void* o = ALWidgetImp_GetOwner(this);   // 0x35d7be
                ALWidgetNode_V180(o, this);             // 0x35d7ca (tail)
                return;
            }
        }
        if (pad != nullptr)
            ALPad_AddMessageTarget(pad, this, -1);  // 0x35d780 (tail)
    }

    // AddPadMoveWidget @ 0x35b5d4 (slot 168). The original:
    //   scan the padMoveList (arr5, +0x19c) for elem->pad == pad:
    //     if found: elem->moveWidget = mw; return;
    //   p = arr5.Add(pad, mw); if (p) { *p = pad; p->+4 = mw; }
    virtual void AddPadMoveWidget(void* pad_, void* mw) {
        uint32_t count = arr5.count;           // 0x35b5da: +0x1ac
        if (count != 0) {
            PadMoveElem* e = (PadMoveElem*)arr5.elements;  // 0x35b5e2: +0x1a4
            const uint32_t stride = arr5.stride;           // 0x35b5e6: +0x1a8
            if (e[0].pad == pad_) {                    // 0x35b5ec
                e[0].moveWidget = mw;                  // 0x35b61e
                return;
            }
            for (uint32_t i = 1; i < count; i++) {
                PadMoveElem* cur = (PadMoveElem*)((char*)e + i * stride);
                if (cur->pad == pad_) {                // 0x35b5fa
                    cur->moveWidget = mw;              // 0x35b61e
                    return;
                }
            }
        }
        PadMoveElem* p = (PadMoveElem*)ALArrayBase_Add(&arr5, pad_, mw);  // 0x35b60c
        if (p != nullptr) {                           // 0x35b610
            p->pad = pad_;                            // 0x35b612
            p->moveWidget = mw;                       // 0x35b616
        }
    }
    // RemovePadMoveWidget @ 0x35b934 (slot 169). The original:
    //   scan the padMoveList for elem->pad == pad; if found:
    //   tail: arr5.Remove(index);  (not found: return)
    virtual void RemovePadMoveWidget(void* pad_) {
        uint32_t count = arr5.count;                 // 0x35b936
        if (count == 0) return;                      // 0x35b93a
        PadMoveElem* e = (PadMoveElem*)arr5.elements; // 0x35b93c
        const uint32_t stride = arr5.stride;         // 0x35b940
        if (e[0].pad == pad_) {                      // 0x35b946
            ALArrayBase_Remove(&arr5, 0);            // 0x35b96e (tail)
            return;
        }
        for (uint32_t i = 1; i < count; i++) {
            if (((PadMoveElem*)((char*)e + i * stride))->pad == pad_) {  // 0x35b956
                ALArrayBase_Remove(&arr5, i);        // 0x35b96e (tail)
                return;
            }
        }
        // not found: return (0x35b960: pop; bx lr)
    }

    // CursorRectRefresh @ 0x35afc4 (slot 170). The original:
    //   cursor = GetCursor();              // vtable[165] (x4 - reloads)
    //   if (!cursor) return;
    //   cursor->SetDisp(1);                // vtable[80]
    //   cam = modelMat->+0x28;
    //   rect[4] (i16): cam ? {-cam0, -cam1, width-cam0, height-cam1}
    //                  (float->i32->i16) : {0,0,0,0}
    //   if (this != cursor->+0xc4):
    //     s1 = cursor->GetCurrentState();  // vtable[137]
    //     cursor->DoResize(this);          // vtable[148]
    //     s2 = cursor->GetCurrentState();
    //     if (s1 != s2) { GetCursor();     // vtable[165] (result dropped)
    //                      cursor->DoDecisionFinish(); }  // vtable[147]
    //   cursor->vtable[149](cursor, rect, arg1);   // DoClick
    virtual void CursorRectRefresh(void* rect64, void* arg1) {
        (void)rect64;  // arg1 is the original's r1; only the 4th DoClick arg
        const ALWidgetImp* cursor = GetCursor();   // 0x35afd2 (1st)
        if (cursor == nullptr) return;             // 0x35afd6/d8
        cursor = GetCursor();                      // 0x35afe2 (2nd - byte-exact reload)
        ALNodeImp_SetDisp(const_cast<ALWidgetImp*>(cursor), 1);  // 0x35afec
        int16_t rect[4] = {0, 0, 0, 0};
        if (modelMat != nullptr) {
            const float* cam = modelMat->cam;      // 0x35aff6/b004: [mm+0x28]
            if (cam != nullptr) {
                rect[0] = (int16_t)(int32_t)(-cam[0]);          // 0x35b056
                rect[2] = (int16_t)(int32_t)((float)(int16_t)width - cam[0]);   // 0x35b05a
                rect[1] = (int16_t)(int32_t)(-cam[1]);          // 0x35b05e
                rect[3] = (int16_t)(int32_t)((float)(int16_t)height - cam[1]);  // 0x35b062
            }
        }
        if (this != (const ALWidgetImp*)cursor->stateList) {  // 0x35b020
            const uint32_t s1 = cursor->GetCurrentState();    // 0x35b070 (vtable[137])
            const_cast<ALWidgetImp*>(cursor)->DoResize(this); // 0x35b07e (vtable[148])
            const uint32_t s2 = cursor->GetCurrentState();    // 0x35b088 (vtable[137])
            if (s1 != s2) {
                (void)GetCursor();                               // 0x35b096 (3rd, dropped)
                const_cast<ALWidgetImp*>(cursor)->DoDecisionFinish();  // 0x35b09e (vtable[147])
            }
        }
        const ALWidgetImp* cursor3 = GetCursor();  // 0x35b0a8 (4th)
        ALWidgetImp_DoClick(const_cast<ALWidgetImp*>(cursor3), rect, arg1);  // 0x35b0b4 (vtable[149])
    }

    // GetWidgetCount @ 0x366a60 (slot 171): returns 0.
    virtual uint32_t GetWidgetCount() const { return 0; }
    // GetWidget @ 0x366a64 (slot 172): returns 0.
    virtual void* GetWidget(uint32_t /*i*/) const { return nullptr; }
    // SetWidget @ 0x366a68 (slot 173) — bx lr (a no-op stub).
    virtual void SetWidget(void* /*w*/) {}
    // UpdateScrollBar @ 0x366a6c (slot 174) — bx lr (a no-op stub).
    virtual void UpdateScrollBar() {}
    // GetFocusWidget @ 0x366a70 (slot 175): returns 0.
    virtual void* GetFocusWidget() const { return nullptr; }

    // AddFitCollision @ 0x35bbf4 (slot 177). The original:
    //   if (this->+0xd0) return;                    // already set
    //   mgr = *(0x7300bb6c); if (!mgr) mgr = create();  // 0x2dc5b8
    //   p = new[0x98](file, "", 0xbd);
    //   ALCollision(p, 0, 0x730034ec, mgr);         // 0x2d6778
    //   p->+0x8c = 0x7300372c; p->vtable = 0x461490;
    //   p->+0x90..+0x96 = the rect u16s @0x73001294;
    //   this->+0xd0 = p; this->+0xd4 = flag;
    //   this->vtable[176](this);                    // 0x361b10
    //   this->AddCollision(p);                      // vtable[98]
    virtual void AddFitCollision(uint32_t flag) {
        if (fitCol != nullptr) return;             // 0x35bbf4/fc
        void* mgr = ALCollisionManager_Instance2(); // 0x35bc0e/10
        if (mgr == nullptr) mgr = ALCollisionManager_Create();  // 0x35bc9a
        void* p = ALWidget_Alloc(0x98, 0xbd);       // 0x35bc2a
        ALCollision_Create(p, 0, ALCollision_Static34ec(), mgr); // 0x35bc3c
        const uint16_t* rect = ALFitCollision_RectStatic();      // 0x35bc40/46
        *(uint32_t*)((char*)p + 0x8c) = ALCollision_Static372c();   // 0x35bc64 (a word)
        *(uint32_t*)p = ALFitCollision_Vtable();                    // 0x35bc68 (a word)
        *(uint16_t*)((char*)p + 0x90) = rect[0];     // 0x35bc6e
        *(uint16_t*)((char*)p + 0x92) = rect[1];     // 0x35bc72
        *(uint16_t*)((char*)p + 0x94) = rect[2];     // 0x35bc76
        *(uint16_t*)((char*)p + 0x96) = rect[3];     // (the ldrh r3, [r3,#6])
        fitCol = p;                                   // 0x35bc7a
        fitColFlag = (uint8_t)flag;                   // 0x35bc7e
        ALWidgetImp_FitV176(this);                    // 0x35bc82/86 (vtable[176])
        AddCollision(p);                              // 0x35bc88-98 (vtable[98])
    }

    // FitCollisionRefresh @ 0x35b14c (slot 178). The original:
    //   if (this->+0xd0) :
    //     cam = modelMat->+0x28;
    //     s0 = cam ? (cam0 >= 0 ? (i32)(cam0+1) : (i32)(cam0-1)) : 0;
    //     s1 = cam ? (cam1 >= 0 ? (i32)(cam1+1) : (i32)(cam1-1)) : 0;
    //     f = (i8)this->+0xd4;
    //     rect = { -s0-f, -s1-f, width+f-s0, height+f-s1 } (i16);
    //     fitCol->vtable[74](fitCol, rect);
    virtual void FitCollisionRefresh() {
        if (fitCol == nullptr) return;              // 0x35b152/5a
        int32_t s0 = 0, s1 = 0;
        const float* cam = (modelMat != nullptr) ? modelMat->cam : nullptr;  // 0x35b15c/5e
        if (cam != nullptr) {
            if (cam[0] >= 0.0f) s0 = (int32_t)(cam[0] + 1.0f); else s0 = (int32_t)(cam[0] - 1.0f);
            if (cam[1] >= 0.0f) s1 = (int32_t)(cam[1] + 1.0f); else s1 = (int32_t)(cam[1] - 1.0f);
        }
        const int32_t f = (int8_t)fitColFlag;       // 0x35b1ae: ldrsb
        const int16_t w = width;                    // 0x35b1b4: ldrsh +0x114
        const int16_t h = height;                   // 0x35b1ba: ldrsh +0x116
        int16_t rect[4];
        rect[0] = (int16_t)(-s0 - f);               // 0x35b1c0/d0
        rect[1] = (int16_t)(-s1 - f);               // 0x35b1c4/d4
        rect[2] = (int16_t)((int32_t)w + f - s0);   // 0x35b1ca/d8
        rect[3] = (int16_t)((int32_t)h + f - s1);   // 0x35b1ce/dc
        ALFitCollision_UpdateRect(fitCol, rect);    // 0x35b1d8/e4 (vtable[74])
    }

    // ── The non-virtual members ─────────────────────────────────────────────

    // SetFocus @ 0x17cedc: this->vtable[161](this, 1) (the 0x35f740 state
    // virtual - out of scope, dispatched through the seam).
    void SetFocus() {
        ALWidgetImp_State161(this, 1);  // 0x17cedc/ee0
    }

    // SetRemoveStateImpFunc @ 0x17cee8. The original:
    //   e = removeStateList(+0x15c).Add(id, func);   // 0x246028
    //   if (e) { e->flag = 0; e->state = (u16)id; e->func = func; }
    void SetRemoveStateImpFunc(uint32_t id, void* func) {
        RemoveStateElem* e = (RemoveStateElem*)ALArrayBase_Add(&arr3, reinterpret_cast<void*>(static_cast<uintptr_t>(id)), func);  // 0x17cef2
        if (e != nullptr) {                           // 0x17cef6
            e->flag = 0;                              // 0x17cefe
            e->state = (uint16_t)id;                  // 0x17cefa
            e->func = (uint32_t)(reinterpret_cast<uintptr_t>(func) & 0xffffffffu);  // 0x17cefc (low 32 bits, as the 32-bit original)
        }
    }

    // AddState @ 0x17cf04 (+ identical clone @0x35bbec):
    // this->vtable[159](this, a, b).
    void AddState(void* a, void* b) {
        ALWidgetImp_State159(this, a, b);  // 0x17cf04/0a
    }
    // AddState2 @ 0x35bcc4: this->vtable[154](this, a, b).
    void AddState2(void* a, void* b) {
        ALWidgetImp_State154(this, a, b);  // 0x35bcc4/ca
    }

    // The 16 script stubs @0x35b10c..0x35b148 — all `bx lr` (no-op; the
    // original takes one argument, passed by the state machine).
    void EntryEnterScriptFunc(void* /*a*/) {}          // @0x35b10c
    void EntryExitScriptFunc(void* /*a*/) {}           // @0x35b110
    void DecisionScriptFunc(void* /*a*/) {}            // @0x35b114
    void DecisionFinishScriptFunc(void* /*a*/) {}      // @0x35b118
    void AddFocusScriptFunc(void* /*a*/) {}            // @0x35b11c
    void AddOwnerFocusScriptFunc(void* /*a*/) {}       // @0x35b120
    void AddDecisionScriptFunc(void* /*a*/) {}         // @0x35b124
    void AddInvalidScriptFunc(void* /*a*/) {}          // @0x35b128
    void AddOpenScriptFunc(void* /*a*/) {}             // @0x35b12c
    void AddCloseScriptFunc(void* /*a*/) {}            // @0x35b130
    void RemoveFocusScriptFunc(void* /*a*/) {}         // @0x35b134
    void RemoveOwnerFocusScriptFunc(void* /*a*/) {}    // @0x35b138
    void RemoveDecisionScriptFunc(void* /*a*/) {}      // @0x35b13c
    void RemoveInvalidScriptFunc(void* /*a*/) {}       // @0x35b140
    void RemoveOpenScriptFunc(void* /*a*/) {}          // @0x35b144
    void RemoveCloseScriptFunc(void* /*a*/) {}         // @0x35b148

    // EntryRemoveOwnerFocusScriptFunc @ 0x35c68c (state 2, func 0x35b139 =
    // RemoveOwnerFocusScriptFunc + 1), EntryRemoveOpenScriptFunc @ 0x35c724
    // (state 0x10, func 0x35b145 = RemoveOpenScriptFunc + 1),
    // EntryRemoveInvalidScriptFunc @ 0x35c7bc (state 8, func 0x35b141 =
    // RemoveInvalidScriptFunc + 1). The shared body:
    //   if (id == 0): scan the removeStateList (arr3, +0x15c) for an entry
    //     with state == N; if found at i: tail: arr3.Remove(i); return
    //   else: scan for state == N; if found: entry.flag = 0; entry.func = F
    //     (the state is kept); if not found: p = arr3.Add(...); if (p):
    //     p->flag = 0; p->state = N; p->func = F
    void EntryRemoveOwnerFocusScriptFunc(uint32_t id) {
        EntryRemoveImpl(this, id, 2, 0x0035b139);
    }
    void EntryRemoveOpenScriptFunc(uint32_t id) {
        EntryRemoveImpl(this, id, 0x10, 0x0035b145);
    }
    void EntryRemoveInvalidScriptFunc(uint32_t id) {
        EntryRemoveImpl(this, id, 8, 0x0035b141);
    }

private:
    static void EntryRemoveImpl(ALWidgetImp* w, uint32_t id, uint16_t state,
                                uint32_t func) {
        if (id == 0) {
            const uint32_t count = w->arr3.count;          // +0x16c
            if (count == 0) return;
            RemoveStateElem* e = (RemoveStateElem*)w->arr3.elements;  // +0x164
            const uint32_t stride = w->arr3.stride;        // +0x168
            if (e[0].state == state) {                     // the elem[0] check
                ALArrayBase_Remove(&w->arr3, 0);           // tail
                return;
            }
            for (uint32_t i = 1; i < count; i++) {
                if (((RemoveStateElem*)((char*)e + i * stride))->state == state) {
                    ALArrayBase_Remove(&w->arr3, i);       // tail
                    return;
                }
            }
            return;
        }
        uint32_t count = w->arr3.count;
        RemoveStateElem* found = nullptr;
        if (count > 0) {
            RemoveStateElem* e = (RemoveStateElem*)w->arr3.elements;
            const uint32_t stride = w->arr3.stride;
            if (e[0].state == state) found = e;
            for (uint32_t i = 1; found == nullptr && i < count; i++) {
                RemoveStateElem* cur = (RemoveStateElem*)((char*)e + i * stride);
                if (cur->state == state) found = cur;
            }
        }
        if (found != nullptr) {
            found->flag = 0;                               // strb 0, [+0]
            found->func = func;                            // str func, [+4]
            return;
        }
        RemoveStateElem* p = (RemoveStateElem*)ALArrayBase_Add(
            &w->arr3, reinterpret_cast<void*>(static_cast<uintptr_t>(id)), nullptr);
        // (the original passes leftover registers as Add's key args - a
        // codegen artifact; only the returned slot is observed)
        if (p == nullptr) return;
        p->flag = 0;
        p->state = state;
        p->func = func;
    }

};

}}} // namespace dgf::gfx::al
