// src/graphics/viewcom_read_data.h - the byte-exact port of ViewComReadData
// (0x1ddd29), the outer-view (vcamera) data loader. It indexes the per-route
// view-file table by (param_2 + param_1*3) and, unless the entry is the -1
// sentinel (or the index is out of the table's valid range), loads the
// per-diagram "4 vcamera" data file via CdBuffLoadFileB into ViewOuterAddr.
// On the fallback it loads the hardcoded file ID 0xa6 instead.
//
// Source of truth: Ghidra program `dgf` - ViewComReadData @ 0x1ddd28 (Thumb;
// the stub/disassembly point to the Thumb entry 0x1ddd29 / byte 0x1ddd28),
// 31 instructions, body 0x1ddd28-0x1ddd88. Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction.
//
// -- Signature ----------------------------------------------------------------
// The native_ports.h stub is `ViewComReadData(int, int)`. The original takes
// (param_1 = per-diagram index, param_2 = sub-index in [0,2]). Returns void
// (the loaded buffer is written to the global ViewOuterAddr).
//
// -- Decode facts ------------------------------------------------------------
//  - viewFileTable @ 0x42a420 - an array of int32 file IDs (0x94/0x95/... and
//    -1 sentinels). Index = param_2 + param_1*3. This is EXACTLY the
//    getViewFileNo(a, b) @ 0x1ddd05 access (getViewFileNo = table[b + a*3]).
//    The table has (0x4d+1)*3 = 234 entries (param_1 in [0,0x4d], param_2 in
//    [0,2]).
//  - ViewOuterAddr @ 0x6d58ac (void*) - the loaded buffer (written).
//  - Bounds check (the `it le` idiom at 0x1ddd28-0x1ddd30):
//      cmp r1,#2 ; it le ; cmp.le r0,#0x4d ; ble 0x1ddd54
//    -> the "valid index" path is taken iff (param_2 <= 2) && (param_1 <=
//    0x4d) (BOTH signed; note there is NO lower-bound check, matching
//    getViewFileNo - negative params would read negative table indices).
//  - Two CdBuffLoadFileB (0x1ad090) calls, differing only in the (fileId,
//    2nd-arg) pair; the 3rd arg is always the "4 vcamera" tag @ 0x42a7c8
//    (verified: 34 20 76 63 61 6d 65 72 61 00):
//      valid path   : CdBuffLoadFileB(fileId, 0x1ddc81, "4 vcamera")
//                     (fileId = viewFileTable[index], only if fileId != -1)
//      fallback     : CdBuffLoadFileB(0xa6, 0x1ddcb1, "4 vcamera")
//    The 2nd arg is a per-diagram debug-camera callback: 0x1ddcb1 is
//    setCameraDebug @ 0x1ddcb1 (the fallback); 0x1ddc81 is the per-diagram
//    callback (0x30 bytes earlier in .text). Both are passed as raw pointers.
//  - Control flow:
//      valid = (param_2 <= 2) && (param_1 <= 0x4d)
//      if valid:
//        fileId = viewFileTable[param_2 + param_1*3]
//        if fileId != -1: ViewOuterAddr = CdBuffLoadFileB(fileId, 0x1ddc81, tag)
//        else:            ViewOuterAddr = CdBuffLoadFileB(0xa6, 0x1ddcb1, tag)
//      else:
//        ViewOuterAddr = CdBuffLoadFileB(0xa6, 0x1ddcb1, tag)

#pragma once

#include <cstdint>

namespace dgf {

namespace viewcom_read_detail {

// CdBuffLoadFileB @ 0x1ad090 - (fileId, callbackFn, tag) -> void* (the loaded
// buffer, written to ViewOuterAddr).
using CdBuffLoadFileBFn = void* (*)(int32_t fileId, void* callback,
                                    const uint8_t* tag);
inline CdBuffLoadFileBFn s_cdBuffLoadFileB = nullptr;  // 0x1ad090
inline void bindCdBuffLoadFileB(CdBuffLoadFileBFn f) { s_cdBuffLoadFileB = f; }

// viewFileTable @ 0x42a420 - int32 file IDs, index = param_2 + param_1*3.
inline int32_t* p_viewFileTable = nullptr;  // 0x42a420
inline void bindViewFileTable(int32_t* p) { p_viewFileTable = p; }

// ViewOuterAddr @ 0x6d58ac (void*) - the loaded buffer (written).
inline void** p_viewOuterAddr = nullptr;  // 0x6d58ac
inline void bindViewOuterAddr(void** p) { p_viewOuterAddr = p; }

// The two debug-camera callbacks (2nd arg of CdBuffLoadFileB), as raw addrs.
constexpr uintptr_t kCamCallbackValid = 0x1ddc81u;    // per-diagram callback
constexpr uintptr_t kCamCallbackFallback = 0x1ddcb1u; // setCameraDebug @ 0x1ddcb1

// The "4 vcamera" tag string (original @ 0x42a7c8: 34 20 76 63 61 6d 65 72 61 00).
inline const uint8_t kTag[10] = {'4', ' ', 'v', 'c', 'a', 'm', 'e', 'r', 'a', 0};

}  // namespace viewcom_read_detail

// impl_ViewComReadData - byte-exact port of ViewComReadData @ 0x1ddd28.
inline void impl_ViewComReadData(int param_1, int param_2) {
    namespace d = viewcom_read_detail;

    void* result = nullptr;
    // 0x1ddd28-0x1ddd30: the `it le` bounds idiom.
    const bool valid = (param_2 <= 2) && (param_1 <= 0x4d);  // signed
    if (valid && d::p_viewFileTable != nullptr) {
        // 0x1ddd54: add r0,r0,r0,lsl#1 (param_1*3) ; add r1,r0 (index) ;
        // 0x1ddd62: ldr r0,[r3,r1,lsl#2] ; 0x1ddd66: adds r3,r0,#1 ; beq
        // 0x1ddd32 (fileId == -1 -> fallback)
        const int32_t fileId = d::p_viewFileTable[param_2 + param_1 * 3];
        if (fileId != -1) {
            // 0x1ddd6a-0x1ddd7a: CdBuffLoadFileB(fileId, 0x1ddc81, "4 vcamera")
            result = d::s_cdBuffLoadFileB
                         ? d::s_cdBuffLoadFileB(
                               fileId,
                               reinterpret_cast<void*>(d::kCamCallbackValid),
                               d::kTag)
                         : nullptr;
        } else {
            // 0x1ddd32-0x1ddd44: CdBuffLoadFileB(0xa6, 0x1ddcb1, "4 vcamera")
            result = d::s_cdBuffLoadFileB
                         ? d::s_cdBuffLoadFileB(
                               0xa6,
                               reinterpret_cast<void*>(d::kCamCallbackFallback),
                               d::kTag)
                         : nullptr;
        }
    } else {
        // 0x1ddd32-0x1ddd44: fallback CdBuffLoadFileB(0xa6, 0x1ddcb1, tag)
        result = d::s_cdBuffLoadFileB
                     ? d::s_cdBuffLoadFileB(
                           0xa6,
                           reinterpret_cast<void*>(d::kCamCallbackFallback),
                           d::kTag)
                     : nullptr;
    }
    // 0x1ddd50 / 0x1ddd86: str r0, [r3,#0x0] -> ViewOuterAddr = result
    if (d::p_viewOuterAddr) *d::p_viewOuterAddr = result;
}

}  // namespace dgf
