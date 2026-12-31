// low4gb.h - one bump arena below 4 GB for the 32-bit pointer fields.
//
// The kanjiSys / section-texture / event-table mirrors store host pointers in
// 32-bit fields (asPtr round-trips only below 4 GB). On Linux x86_64 the pools
// come from mmap(MAP_32BIT) and on aarch64 from a fixed sub-4GB mapping. The
// Windows build has neither MAP_32BIT nor a fixed mapping, so the pools fell
// through to malloc, which returns addresses above 4 GB on a 64-bit process.
// The truncated pointer then faulted in prockanji one_pass (the Windows crash
// on the non-tutorial diagram select). This reserves one fixed sub-4GB region
// with VirtualAlloc and bump-allocates from it. Windows only; the other
// platforms never see a non-null result here and keep their own paths.
#pragma once

#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
extern "C" __declspec(dllimport) void* __stdcall VirtualAlloc(
    void* addr, size_t size, unsigned long type, unsigned long protect);
#endif

namespace dgf::low4gb {

// 512 MB at 0x04000000, entirely below 4 GB.
inline constexpr size_t kCap = 0x20000000;

#if defined(_WIN32)
inline uint8_t* arenaBase() {
    static uint8_t* lo = static_cast<uint8_t*>(VirtualAlloc(
        reinterpret_cast<void*>(0x04000000), kCap, 0x3000 /* MEM_RESERVE|MEM_COMMIT */,
        0x04 /* PAGE_READWRITE */));
    return lo;
}
#endif

// Returns a block below 4 GB, or nullptr when the arena is unavailable (the
// caller then falls back to its platform allocator).
inline void* alloc(size_t n, size_t align) {
#if defined(_WIN32)
    static size_t off = 0;
    uint8_t* lo = arenaBase();
    if (lo == nullptr) return nullptr;
    const size_t a = (align < 8) ? 8 : align;
    off = (off + a - 1) / a * a;
    if (off + n > kCap) return nullptr;
    void* p = lo + off;
    off += n;
    return p;
#else
    (void)n;
    (void)align;
    return nullptr;
#endif
}

// True when p came from the arena. The arena is bump-allocated, so its blocks
// are never freed one by one; freeing one must be a no-op, not free().
inline bool owns(const void* p) {
#if defined(_WIN32)
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a >= 0x04000000u && a < 0x04000000u + kCap;
#else
    (void)p;
    return false;
#endif
}

}  // namespace dgf::low4gb
