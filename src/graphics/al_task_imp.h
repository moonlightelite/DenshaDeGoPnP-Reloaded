// src/graphics/al_task_imp.h - the ALTaskImp (the AL framework task
// implementation: manages a task's consigned/loaded resource lists and runs
// the task's exec callback), the 64-bit re-implementation of the original's
// class (Ghidra program `dgf`).
//
// The original is a 32-bit ARM binary. The class is re-implemented 64-bit; the
// 32-bit field offsets are kept in comments. The BEHAVIOUR (the vtable + the
// method bodies + the arguments) is what is preserved byte-exactly.
//
// -- Namespacing --------------------------------------------------------------
// All types live in dgf::gfx::al, with the other AL framework
// re-implementations (al_node.h's ALNode / ALNodeImp, ...).
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly):
// vtable @0x479c10 (12 virtual slots + null terminator + key-function +
// typeinfo @0x479d44, the name "9ALTaskImp" @0x479d50). The 12 slots are a
// mix of ALTaskImp's own virtuals and the inherited (ALRefObjectImp / ALTask)
// virtuals; the base-class virtuals are OUT OF SCOPE here (the other AL
// re-implementations). ALTaskImp's own virtuals, at their original slots:
//   slot 0   0x00/4  CreateIntf()          @ 0x354860   (const)
//     // p = operator_new(0x8, file, "", 0x1d9);
//     // stm r0,{vtable 0x479b18, this}; this->task = p; return p;
//   slot 7   0x1c/4  GetSystemClassID()    @ 0x357998   (const)
//     // id = SystemClassID; if (id == 0) id = GetSystemClassID(IntfClassName),
//     // SystemClassID = id; return id;   (statics; no this access)
//   slot 11  0x2c/4  DoExec(out, arg3)     @ 0x354824
//     // out[0]=out[1]=0; if (callback) {task? : CreateIntf(); callback(out,
//     // task, arg3);} else if (task) task->vtable[6](task); return out;
//   (the inherited virtuals, slots 1-6 and 8-10, belong to the base classes:
//    slot 1 D1 @0x3549d4, slot 2 D0 @0x354a68, slot 3 AddRef, slot 4 Release,
//    slot 5 GetRefCount, slot 6 GetIntfVirtual, slot 8 ToString, slot 9
//    GetIntfClassName, slot 10 null.)
//
// The port's vtable (the Itanium ABI emits D1/D0 as slots 0/1, then the
// virtuals in declaration order):
//   [0] ~ALTaskImp (D1)   [1] ~ALTaskImp (D0)   [2] CreateIntf
//   [3] GetSystemClassID  [4] DoExec
// (the 6 base-class virtuals are dropped; the relative order of ALTaskImp's
// own virtuals CreateIntf -> GetSystemClassID -> DoExec is preserved.)
//
// Non-virtual member methods (the original's direct members):
//   ALTaskImp(ALTask*)             @ 0x355384   (the 2-arg ctor)
//   GetStaticSystemClassID()       @ 0x3553e8   (static; same body as GetSystemClassID)
//   AddResource(uint)              @ 0x355408
//   LoadResource(uint)             @ 0x35543c
//   LoadAllResource()              @ 0x3554a4
//   UnloadResource(uint)           @ 0x3554dc
//   UnloadAllResource()            @ 0x355528
//   LoadResourceRequest(uint)      @ 0x355b78
//   LoadAllResourceRequest()       @ 0x355be0
//   UnloadResourceRequest(uint)    @ 0x355c18
//   UnloadAllResourceRequest()     @ 0x355c64
//   ReloadAllResource()            @ 0x355ccc
//   GetResourceID(uint) const      @ 0x355d20
//   GetCreateTaskResource()        @ 0x355d48
//   ConsignTexture/Archive/Stream/Font/Sound/Object/Node/PropSet/Table @ 0x355db0..0x356170
//   Exec(uint*, uint, uint)        @ 0x3561e8
//   SetLogLevel()                  @ 0x3562b0   (stub: bx lr)
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {
namespace gfx {
namespace al {

class ALTaskImp;  // forward decl (ALTask holds the back-pointer)

// ALTask — the task interface (the original's 8-byte object: vtable + imp
// back-pointer; the vtable is 0x479b18 in the original).
struct ALTask {
    const void* vtable;  // @0x00 (the ALTask vtable, 0x479b18 in the original)
    ALTaskImp*  imp;     // @0x04 (the ALTaskImp back-pointer)
};

// ALTaskResourceList — one of the two ALArrayImp<uint> resource lists (the
// original's sub-objects at +0x14 (consign) and +0x2c (loaded); the 32-bit
// sub-object is 0x18 bytes). The element STRIDE is read from the stride field
// (not assumed 4).
struct ALTaskResourceList {
    const void* vtable;   // @+0x00 (the ALArrayImp<uint> vtable, 0x433558)
    uint16_t    flag04;   // @+0x04 (= 1)
    uint16_t    flag06;   // @+0x06 (= 0)
    uint32_t*   elements; // @+0x08 (the element array)
    uint32_t    stride;   // @+0x0c (the element size, = 4)
    uint32_t    count;    // @+0x10 (the element count)
    uint32_t    cap;      // @+0x14 (= 0; the capacity)
};

// The exec-callback signature (the original's this->+0x50 function pointer).
using ALTaskExecCallbackT = void (*)(uint32_t* out, ALTask* altask, uint32_t arg3);

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALTask_Alloc(size, line) — the ALTask allocation (the original's operator
// new(size, file, func, line) variant @0x2b3938 — _ZnwjPKcS0_j — which
// CreateIntf calls with 0x8 + line 0x1d9 and GetCreateTaskResource/Consign*
// with 0x7c + line 0x285, all in ALTask.cpp).
inline void* ALTask_Alloc(size_t size, uint32_t line);
// ALTask_Free(p) — the element-array free (the original's operator_delete
// @0x2b370c, called by the D1 destructor on the two list element arrays).
inline void ALTask_Free(void* p);
// ALTaskArray_Vtable — the ALArrayImp<uint> vtable placeholder (the original's
// 0x433558, the ctor writes it at +0x14 / +0x2c).
inline const void* ALTaskArray_Vtable();
// ALTaskIntf_Vtable — the ALTask interface vtable placeholder (the original's
// 0x479b18, CreateIntf writes it at the created ALTask's +0x00).
inline const void* ALTaskIntf_Vtable();
// The ALTaskImp statics (the original's globals at 0x754ee8+0x8 / +0xc and the
// IntfClassName pointer at 0x61e7e8).
inline uint32_t& g_ALTask_SystemClassID();   // @0x754ee8+0x8
inline uint32_t& g_ALTask_GlobalUseCount();  // @0x754ee8+0xc
inline const char* g_ALTask_IntfClassName(); // @0x61e7e8
// ALTaskList_Add(list) — ALArrayBaseImp::Add @0x2460b4's caller helper; grows
// the list by one element and returns a pointer to the new slot (0 on OOM).
inline uint32_t* ALTaskList_Add(ALTaskResourceList* list);
// ALTaskList_Remove(list, index) — ALArrayBaseImp::Remove @0x2460b4; removes
// the element at `index`.
inline void ALTaskList_Remove(ALTaskResourceList* list, uint32_t index);
// ALResourceManager_* — the resource-manager operations (the original's
// ALResourceManagerImp::Instance @0x737c14 + the Load/Unload/Reload/Request
// methods).
inline void* ALResourceManager_Instance();
inline void ALResourceManager_LoadResource(uint32_t id);
inline void ALResourceManager_UnloadResource(uint32_t id);
inline void ALResourceManager_ReloadResource(uint32_t id);
inline void ALResourceManager_LoadResourceRequest(uint32_t id);
inline void ALResourceManager_UnloadResourceRequest(uint32_t id);
// ALResource_* — the create-task resource operations (the original's
// ALResourceImp): the ctor (r, 0, 1, "TaskResource"), Load/Unload(r, 0), the
// vtable[4] call (the destructor's release), and the Consign* methods.
inline void ALResource_Construct(void* r);
inline void ALResource_Load(void* r);
inline void ALResource_Unload(void* r);
inline void ALResource_Vtable4(void* r);
inline void ALResource_ConsignTexture(void* r, void* p);
inline void ALResource_ConsignArchive(void* r, void* p);
inline void ALResource_ConsignStream(void* r, void* p);
inline void ALResource_ConsignFont(void* r, void* p);
inline void ALResource_ConsignSound(void* r, void* p);
inline void ALResource_ConsignObject(void* r, void* p);
inline void ALResource_ConsignNode(void* r, void* p);
inline void ALResource_ConsignPropSet(void* r, void* p);
inline void ALResource_ConsignTable(void* r, void* p);
// ALSystem_GetSystemClassID(name) — the system class-ID lookup (the original's
// ALSystemImp::GetSystemClassID @0x226ec8).
inline uint32_t ALSystem_GetSystemClassID(const char* intfClassName);
// ALTask_Virtual6(altask) — the ALTask interface vtable[6] call (the original's
// DoExec path D: task->vtable[6](task); the ALTask class is out of scope).
inline void ALTask_Virtual6(ALTask* altask);

// ALTaskImp — the task implementation (the 64-bit re-implementation).
class ALTaskImp {
public:
    // vtable[0] @ 0x3549d4 — ~ALTaskImp (D1). The original:
    //   0x3549d6   GlobalUseCount--;                 // [0x754ee8+0xc]
    //   0x3549e8   this->vtable = 0x479c10;          // (the D1 re-point; g++ does it)
    //   0x3549ee   if (createTaskResource)           // [this->+0x44]
    //   0x3549f2     resource->vtable[4]();          // the release (not deleted)
    //   0x3549fa   loadedList.count = 0; repoint; free(loadedList.elements); ~ALArrayImp
    //   0x354a12   consignList.count = 0; repoint; free(consignList.elements); ~ALArrayImp
    //   0x354a26   ~ALRefObjectImp(this);            // the base (implicit)
    // NOTE: the create-task resource is released (vtable[4]) but NOT deleted
    // (no operator_delete on +0x44) — it is owned elsewhere.
    virtual ~ALTaskImp() {
        g_ALTask_GlobalUseCount()--;                // 0x3549e0/ea
        if (createTaskResource != nullptr)          // 0x3549ec: cbz
            ALResource_Vtable4(createTaskResource); // 0x3549f0/f2: vtable[4]()
        // loadedList (array2, +0x2c) cleanup first (0x3549f8..a10):
        loadedList.count = 0;                        // 0x3549fa
        if (loadedList.elements != nullptr)          // 0x354a00: cbz
            ALTask_Free(loadedList.elements);        // 0x354a02
        // consignList (array1, +0x14) cleanup (0x354a0e..a20):
        consignList.count = 0;                       // 0x354a14
        if (consignList.elements != nullptr)         // 0x354a16: cbz
            ALTask_Free(consignList.elements);       // 0x354a18
    }
    // vtable[1] @ 0x354a68 — the deleting destructor (D0): D1 +
    // operator_delete(this) — the C++ `delete` emits exactly this
    // (0x354a6c: bl D1; 0x354a72: bl operator_delete 0x2b36ec).

    // vtable[2] (original slot 0) @ 0x354860 — CreateIntf() const:
    //   0x354874/76  p = operator_new(0x8, file, "", 0x1d9);
    //   0x35487e/80  stm r0,{[0x354888]=0x479b18, this};  // p[0]=vtable, p[1]=this
    //   0x354884     this->task = p;
    //   0x354886     return p;
    // (const in the original but writes this->task -> task is `mutable`.)
    virtual void* CreateIntf() const {
        // the original allocates 0x8 (two 4-byte words); the host ALTask holds two pointers (16 bytes on a 64-bit host), so the
        // allocation is sizeof(ALTask) (= 0x8 on a 32-bit host): 0x8 here overran the block when the imp pointer was stored
        ALTask* t = static_cast<ALTask*>(ALTask_Alloc(sizeof(ALTask), 0x1d9));
        t->vtable = ALTaskIntf_Vtable();             // 0x35487e/80: [0x354888]
        t->imp = const_cast<ALTaskImp*>(this);
        task = t;                                    // 0x354884: str [this,#8]
        return t;
    }

    // vtable[3] (original slot 7) @ 0x357998 — GetSystemClassID() const:
    //   0x3579a2  id = SystemClassID;                // [0x754ee8+0x8]
    //   0x3579a4  if (id != 0) return id;
    //   0x3579ae  id = ALSystemImp::GetSystemClassID(IntfClassName); // [0x61e7e8]
    //   0x3579b4  SystemClassID = id;
    //   0x3579b6  return id;   (no this access)
    virtual uint32_t GetSystemClassID() const {
        uint32_t id = g_ALTask_SystemClassID();
        if (id == 0) {                               // 0x3579a4: cbnz
            id = ALSystem_GetSystemClassID(g_ALTask_IntfClassName()); // 0x3579ae/b0
            g_ALTask_SystemClassID() = id;           // 0x3579b4
        }
        return id;
    }

    // vtable[4] (original slot 11) @ 0x354824 — DoExec(out, arg3):
    //   0x35482e/30  out[0] = out[1] = 0;
    //   0x354828     cb = this->+0x50;               // the exec callback
    //   0x354832     if (cb) {                       // path C
    //   0x354834       task = this->+0x08;
    //   0x354838       if (!task) CreateIntf(); task = this->+0x08;  // path E
    //   0x35483e       cb(out, task, arg3);
    //   0x354844     } else if (task = this->+0x08) { // path D
    //   0x35484e       task->vtable[6](task);
    //   0x354840     }
    //   0x354840     return out;                     // (r0 = out; ignored by callers)
    virtual void DoExec(uint32_t* out, uint32_t arg3) {
        out[0] = 0;                                  // 0x35482e
        out[1] = 0;                                  // 0x354830
        ALTaskExecCallbackT cb = execCallback;       // 0x354828: ldr [this,#0x50]
        if (cb != nullptr) {                         // 0x354832: cbz
            ALTask* altask = task;                   // 0x354834: ldr [this,#8]
            if (altask == nullptr) {                 // 0x354838: cbz
                CreateIntf();                        // 0x354854/5a: vtable[0]()
                altask = task;                       // 0x35485c: ldr [this,#8]
            }
            cb(out, altask, arg3);                   // 0x35483e: blx cb
        } else if (task != nullptr) {                // 0x354844/48
            ALTask_Virtual6(task);                   // 0x35484a/4e: vtable[6]()
        }
    }

    // ── Constructor @ 0x355384 (the 2-arg ctor: this + ALTask*) ──────────────
    // The original sets: vtable=0x479c10; flag04=1, flag06=0; task=arg;
    // field0c=0; the two resource lists (vtable=0x433558, flag04=1, flag06=0,
    // elements=0, stride=4, count=0, cap=0); createTaskResource=0; byte48=1,
    // byte49=1, flag4a=0; field4c=0; execCallback=0; and increments
    // GlobalUseCount. (+0x10 is not written — part of the base, omitted.)
    ALTaskImp(ALTask* task)
        : flag04(1), flag06(0), task(task), field0c(0),
          consignList(), loadedList(),
          createTaskResource(nullptr), byte48(1), byte49(1),
          flag4a(0), pad4b(0), field4c(0), execCallback(nullptr) {
        consignList.vtable = ALTaskArray_Vtable();   // 0x3553da: str [this,#0x14]
        consignList.flag04 = 1;                      // 0x3553a8: strh [this,#0x18]
        consignList.flag06 = 0;                      // 0x3553bc: strh [this,#0x1a]
        consignList.elements = nullptr;              // 0x3553be: str [this,#0x1c]
        consignList.stride = 4;                      // 0x3553d6: str [this,#0x20]
        consignList.count = 0;                       // 0x3553c0: str [this,#0x24]
        consignList.cap = 0;                         // 0x3553c2: str [this,#0x28]
        loadedList.vtable = ALTaskArray_Vtable();    // 0x3553dc: str [this,#0x2c]
        loadedList.flag04 = 1;                       // 0x3553ae: strh [this,#0x30]
        loadedList.flag06 = 0;                       // 0x3553c4: strh [this,#0x32]
        loadedList.elements = nullptr;               // 0x3553c6: str [this,#0x34]
        loadedList.stride = 4;                       // 0x3553d8: str [this,#0x38]
        loadedList.count = 0;                        // 0x3553c8: str [this,#0x3c]
        loadedList.cap = 0;                          // 0x3553ca: str [this,#0x40]
        g_ALTask_GlobalUseCount()++;                 // 0x355394/aa: [0x754ee8+0xc]++
    }

    // GetStaticSystemClassID @ 0x3553e8 — static; the same body as GetSystemClassID
    // (the original's _ZN9ALTaskImp21GetStaticSystemClassIDE; no this).
    static uint32_t GetStaticSystemClassID() {
        uint32_t id = g_ALTask_SystemClassID();
        if (id == 0) {
            id = ALSystem_GetSystemClassID(g_ALTask_IntfClassName());
            g_ALTask_SystemClassID() = id;
        }
        return id;
    }

    // AddResource @ 0x355408 — add `id` to the consign list (+0x14) iff it is
    // not already present (search elements[0..count-1] by stride).
    void AddResource(uint32_t id) {
        if (consignList.count != 0 &&
            TaskListContains(consignList, id))
            return;                                  // already consigned
        uint32_t* p = ALTaskList_Add(&consignList);   // 0x355410/18
        if (p != nullptr) *p = id;
    }

    // LoadResource @ 0x35543c — load `id` iff it is in neither the consign list
    // (consign takes precedence: already consigned -> do nothing) nor the loaded
    // list (already loaded -> do nothing); else LoadResource(Instance, id) + add
    // to the loaded list (+0x2c).
    void LoadResource(uint32_t id) {
        if (TaskListContains(consignList, id)) return;  // consign precedence
        if (TaskListContains(loadedList, id)) return;   // already loaded
        ALResourceManager_LoadResource(id);              // 0x355486/54
        uint32_t* p = ALTaskList_Add(&loadedList);       // Add (+0x2c)
        if (p != nullptr) *p = id;
    }

    // LoadAllResource @ 0x3554a4 — Load the create-task resource (if set) + all
    // the consign-list resources (does NOT track them in the loaded list).
    void LoadAllResource() {
        if (createTaskResource != nullptr)             // 0x3554a8: cbz
            ALResource_Load(createTaskResource);       // 0x3554ac: Load(+0x44, 0)
        const uint8_t* base =
            reinterpret_cast<const uint8_t*>(consignList.elements);
        for (uint32_t i = 0; i < consignList.count; i++) {
            const uint32_t* e = reinterpret_cast<const uint32_t*>(
                base + static_cast<size_t>(i) * consignList.stride);
            ALResourceManager_LoadResource(*e);        // LoadResource(Instance, id)
        }
    }

    // UnloadResource @ 0x3554dc — find `id` in the loaded list (+0x2c); if found,
    // UnloadResource(Instance, id) + Remove the element at the found index.
    void UnloadResource(uint32_t id) {
        if (loadedList.count == 0) return;            // 0x3554e2: cbz
        uint32_t* p = loadedList.elements;            // 0x3554e4: ldr [this,#0x34]
        uint32_t val = *p;                            // 0x3554e8: ldr [r3]
        uint32_t index = 0;
        if (val != id) {                              // 0x3554ea: cmp
            p = reinterpret_cast<uint32_t*>(          // 0x3554ee: p += stride
                reinterpret_cast<uintptr_t>(p) + loadedList.stride);
            index = 0;
            do {
                val = *p;                             // 0x3554f6
                p = reinterpret_cast<uint32_t*>(
                    reinterpret_cast<uintptr_t>(p) + loadedList.stride);
                if (++index == loadedList.count) return;  // not found
            } while (val != id);
        }
        ALResourceManager_UnloadResource(val);         // 0x355514: Unload(Instance, id)
        ALTaskList_Remove(&loadedList, index);         // 0x35551e: Remove(+0x2c, index)
    }

    // UnloadAllResource @ 0x355528 — Unload all the consign-list resources, then
    // all the loaded-list resources, then the create-task resource (twice); clear
    // the loaded-list count.
    void UnloadAllResource() {
        TaskListForEach(consignList, ALResourceManager_UnloadResource);
        TaskListForEach(loadedList, ALResourceManager_UnloadResource);
        if (createTaskResource != nullptr)            // 0x355528/90
        {
            ALResource_Unload(createTaskResource);    // 0x355594: Unload(+0x44, 0)
            ALResource_Unload(createTaskResource);    // 0x35559c: Unload(+0x44, 0)
        }
        loadedList.count = 0;                          // 0x355528: str [this,#0x3c]
    }

    // LoadResourceRequest @ 0x355b78 — the Request variant of LoadResource (same
    // consign-precedence logic; calls ALResourceManagerImp::LoadResourceRequest).
    void LoadResourceRequest(uint32_t id) {
        if (TaskListContains(consignList, id)) return;
        if (TaskListContains(loadedList, id)) return;
        ALResourceManager_LoadResourceRequest(id);
        uint32_t* p = ALTaskList_Add(&loadedList);
        if (p != nullptr) *p = id;
    }

    // LoadAllResourceRequest @ 0x355be0 — the Request variant of LoadAllResource
    // (LoadResourceRequest for the create-task resource + the consign list).
    void LoadAllResourceRequest() {
        if (createTaskResource != nullptr)
            ALResource_Load(createTaskResource);
        const uint8_t* base =
            reinterpret_cast<const uint8_t*>(consignList.elements);
        for (uint32_t i = 0; i < consignList.count; i++) {
            const uint32_t* e = reinterpret_cast<const uint32_t*>(
                base + static_cast<size_t>(i) * consignList.stride);
            ALResourceManager_LoadResourceRequest(*e);
        }
    }

    // UnloadResourceRequest @ 0x355c18 — the Request variant of UnloadResource
    // (find in the loaded list; UnloadResourceRequest(Instance, id) + Remove).
    void UnloadResourceRequest(uint32_t id) {
        if (loadedList.count == 0) return;
        uint32_t* p = loadedList.elements;
        uint32_t val = *p;
        uint32_t index = 0;
        if (val != id) {
            p = reinterpret_cast<uint32_t*>(
                reinterpret_cast<uintptr_t>(p) + loadedList.stride);
            index = 0;
            do {
                val = *p;
                p = reinterpret_cast<uint32_t*>(
                    reinterpret_cast<uintptr_t>(p) + loadedList.stride);
                if (++index == loadedList.count) return;
            } while (val != id);
        }
        ALResourceManager_UnloadResourceRequest(val);
        ALTaskList_Remove(&loadedList, index);
    }

    // UnloadAllResourceRequest @ 0x355c64 — the Request variant of UnloadAllResource.
    // The ALResourceManagerImp::Instance != 0 check guards only the two list loops
    // (a null Instance skips them, 0x355c72: cbz -> 0x355cb2); the create-task
    // Unload (x2) and the loaded-list count clear always run.
    void UnloadAllResourceRequest() {
        if (ALResourceManager_Instance() != nullptr) {
            TaskListForEach(consignList, ALResourceManager_UnloadResourceRequest);
            TaskListForEach(loadedList, ALResourceManager_UnloadResourceRequest);
        }
        if (createTaskResource != nullptr)            // 0x355cb2/b4: cbz
        {
            ALResource_Unload(createTaskResource);    // 0x355cb8: Unload(+0x44, 0)
            ALResource_Unload(createTaskResource);    // 0x355cc0: Unload(+0x44, 0)
        }
        loadedList.count = 0;                          // 0x355cc4/6: str [this,#0x3c]
    }

    // ReloadAllResource @ 0x355ccc — ReloadResource for all the consign-list and
    // loaded-list resources (does NOT touch the create-task resource).
    void ReloadAllResource() {
        TaskListForEach(consignList, ALResourceManager_ReloadResource);
        TaskListForEach(loadedList, ALResourceManager_ReloadResource);
    }

    // GetResourceID @ 0x355d20 — the combined index: index < consignList.count
    // -> consignList.elements[index]; else loadedList.elements[index - count].
    uint32_t GetResourceID(uint32_t index) const {
        if (consignList.count <= index) {             // 0x355d24: cmp
            const uint8_t* b = reinterpret_cast<const uint8_t*>(loadedList.elements);
            return *reinterpret_cast<const uint32_t*>(
                b + static_cast<size_t>(index - consignList.count) * loadedList.stride);
        }
        const uint8_t* b = reinterpret_cast<const uint8_t*>(consignList.elements);
        return *reinterpret_cast<const uint32_t*>(
            b + static_cast<size_t>(index) * consignList.stride);
    }

    // GetCreateTaskResource @ 0x355d48 — return the create-task resource (+0x44),
    // creating it (0x7c alloc + ctor + Load) if unset.
    void* GetCreateTaskResource() {
        if (createTaskResource != nullptr)            // 0x355d4c: cbnz
            return createTaskResource;
        void* r = ALTask_Alloc(0x7c, 0x285);          // 0x355d50/58
        ALResource_Construct(r);                      // 0x355d5c: ALResourceImp(r,0,1,"TaskResource")
        createTaskResource = r;                       // 0x355d60: str [this,#0x44]
        ALResource_Load(r);                           // 0x355d64: Load(r, 0)
        return createTaskResource;
    }

    // Consign* @ 0x355db0..0x356170 — if the create-task resource is set,
    // ConsignXxx(+0x44, param); else create it (0x7c alloc + ctor + Load), set
    // +0x44, then ConsignXxx(+0x44, param).
    void ConsignTexture(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignTexture(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignTexture(createTaskResource, p);
    }
    void ConsignArchive(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignArchive(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignArchive(createTaskResource, p);
    }
    void ConsignStream(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignStream(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignStream(createTaskResource, p);
    }
    void ConsignFont(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignFont(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignFont(createTaskResource, p);
    }
    void ConsignSound(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignSound(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignSound(createTaskResource, p);
    }
    void ConsignObject(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignObject(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignObject(createTaskResource, p);
    }
    void ConsignNode(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignNode(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignNode(createTaskResource, p);
    }
    void ConsignPropSet(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignPropSet(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignPropSet(createTaskResource, p);
    }
    void ConsignTable(void* p) {
        if (createTaskResource != nullptr) { ALResource_ConsignTable(createTaskResource, p); return; }
        void* r = ALTask_Alloc(0x7c, 0x285);
        ALResource_Construct(r);
        createTaskResource = r;
        ALResource_Load(r);
        ALResource_ConsignTable(createTaskResource, p);
    }

    // Exec @ 0x3561e8 — run the task:
    //   if (param3 == 0) { DoExec(out, this, param2); flag4a = 0; return out; }
    //   Load(+0x44); for consign: LoadResource; DoExec(out, this, param2);
    //   for consign: UnloadResource; for loaded: UnloadResource;
    //   if (+0x44) Unload x2; loadedList.count = 0; flag4a = 0; return out;
    // UNCERTAINTY: the mangled name is Exec(uint, bool) (2 params) but the
    // disassembly uses three extra input registers (r0=out, r2=param2,
    // r3=param3) with `this` in r1 (a non-standard calling convention); the
    // port models the disassembly (out + 2 params) as a standard member.
    void* Exec(uint32_t* out, uint32_t param2, uint32_t param3) {
        if (param3 == 0) {                            // 0x3561f0: cbnz
            DoExec(out, param2);                      // 0x3561f2/6: vtable[11]
            flag4a = 0;                               // 0x3561fc: strb [this,#0x4a]
            return out;                               // 0x356200: pop, r0 = out
        }
        if (createTaskResource != nullptr)            // 0x356204/08: cbz
            ALResource_Load(createTaskResource);      // 0x35620c: Load(+0x44, 0)
        TaskListForEach(consignList, ALResourceManager_LoadResource);   // loop 1
        DoExec(out, param2);                          // 0x356236/40: vtable[11]
        TaskListForEach(consignList, ALResourceManager_UnloadResource); // loop 2
        TaskListForEach(loadedList, ALResourceManager_UnloadResource);  // loop 3
        if (createTaskResource != nullptr)            // 0x35628e/90: cbz
        {
            ALResource_Unload(createTaskResource);    // 0x356294: Unload(+0x44, 0)
            ALResource_Unload(createTaskResource);    // 0x35629c: Unload(+0x44, 0)
        }
        loadedList.count = 0;                         // 0x3562a4: str [this,#0x3c]
        flag4a = 0;                                   // 0x3562a8: strb [this,#0x4a]
        return out;                                   // 0x3562ac: pop, r0 = out
    }

    // SetLogLevel @ 0x3562b0 — a stub (bx lr; the original ignores its
    // ALLOG_LEVEL argument).
    void SetLogLevel() {}

    // ── Data fields (32-bit offsets in comments) ─────────────────────────────
    uint16_t flag04;                 // @+0x04 (= 1)
    uint16_t flag06;                 // @+0x06 (= 0)
    mutable ALTask* task;            // @+0x08 (the ALTask interface back-pointer)
    uint32_t field0c;                // @+0x0c (= 0)
    // @+0x10: not written by the ctor (part of the base; omitted)
    ALTaskResourceList consignList;  // @+0x14 (the consign resource list, 0x18 bytes)
    ALTaskResourceList loadedList;   // @+0x2c (the loaded resource list, 0x18 bytes)
    void* createTaskResource;        // @+0x44 (the create-task resource)
    uint8_t byte48;                  // @+0x48 (= 1)
    uint8_t byte49;                  // @+0x49 (= 1)
    uint8_t flag4a;                  // @+0x4a (= 0)
    uint8_t pad4b;                   // @+0x4b (not written)
    uint32_t field4c;                // @+0x4c (= 0)
    ALTaskExecCallbackT execCallback;// @+0x50 (the exec callback)

private:
    // TaskListContains — search a list for `id` (elements[0..count-1] by
    // stride); the original's do/while search (used by LoadResource /
    // AddResource).
    static bool TaskListContains(const ALTaskResourceList& list, uint32_t id) {
        if (list.count == 0) return false;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(list.elements);
        if (*reinterpret_cast<const uint32_t*>(p) == id) return true;
        uint32_t i = 0;
        do {
            p += list.stride;
            i++;
            if (i == list.count) return false;
        } while (*reinterpret_cast<const uint32_t*>(p) != id);
        return true;
    }
    // TaskListForEach — call fn(elements[i]) for i in [0, count) by stride
    // (the original's do/while loop body; the fn is a (uint32_t) free function).
    static void TaskListForEach(const ALTaskResourceList& list,
                                void (*fn)(uint32_t)) {
        if (list.count == 0) return;
        const uint8_t* p = reinterpret_cast<const uint8_t*>(list.elements);
        uint32_t i = 0;
        do {
            fn(*reinterpret_cast<const uint32_t*>(p));
            p += list.stride;
            i++;
        } while (i < list.count);
    }
};

}}}  // namespace dgf::gfx::al
