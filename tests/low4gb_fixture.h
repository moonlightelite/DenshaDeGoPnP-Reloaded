// tests/low4gb_fixture.h - ONE shared low-4GB fixture allocator for the unit tests whose code under test keeps
// 32-bit "pointers" in u32 fields / tokens (the DAT (ptr,size) pairs, the _pdbctl words, the kanjiSys pool pointers,
// the trainsys / car records ...) and dereferences them with reinterpret_cast<T*>(static_cast<uintptr_t>(tok)).
//
// Such a token only round-trips when the pointee lives below 4 GB. Where that is true on each host:
//   * 32-bit targets (the RPi5 armhf reference)     : every address fits; plain aligned allocation.
//   * Linux / macOS x86_64                           : mmap(MAP_32BIT), the call the production pools use
//                                                      (init_kanji.h kanjiPoolAlloc, seam_mirrors.h, section_tex_load.h).
//   * Windows x64                                    : dgf::low4gb::alloc (VirtualAlloc at 0x04000000, src/graphics/low4gb.h).
//                                                      The image, the heap, the stack and every static are ABOVE 4 GB there.
//   * other 64-bit hosts (Linux aarch64)             : a hint mapping from 0x04000000 upward, accepted only below 4 GB.
// A test fixture must therefore NEVER be a static array, a stack variable or a std::vector whose address becomes a
// token: on Windows x64 and on the Mac lane linked with MAC_LDX (-Wl,-segaddr,__TEXT,0x200000000) those are all high
// and the token silently truncates. Allocate every such object with lowAlloc() and make tokens with u32(), which
// ABORTS with a message when an address does not fit 32 bits, so a stray static fails loudly instead of corrupting.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#include "../src/graphics/low4gb.h"  // dgf::low4gb::alloc + the VirtualAlloc declaration
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/mman.h>
#endif

namespace lowfx {

namespace detail {
[[noreturn]] inline void die(const char* what, const void* p, size_t n) {
    std::fprintf(stderr, "low4gb_fixture: %s (ptr %p, size %zu)\n", what, p, n);
    std::fflush(stderr);
    std::abort();
}
inline constexpr bool kIs32BitTarget = (UINTPTR_MAX == 0xffffffffu);
}  // namespace detail

// True when p is representable in a 32-bit token.
inline bool fits32(const void* p) {
    return (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)) >> 32) == 0;
}

// The 32-bit token of p. Aborts when the address does not fit (a fixture object that is not lowAlloc() memory).
inline uint32_t u32(const void* p) {
    if (!fits32(p)) detail::die("u32(): address does not fit 32 bits - fixture object is not low-4GB memory", p, 0);
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

// Zero-filled, `align`-aligned block of `size` bytes below 4 GB. Aborts when no such memory can be had.
inline void* lowAlloc(size_t size, size_t align = 16) {
    if (size == 0) size = 1;
    void* p = nullptr;
#if defined(_WIN32)
    p = dgf::low4gb::alloc(size, align);  // VirtualAlloc'd, zeroed, bump-allocated; never freed one by one
#else
    if (detail::kIs32BitTarget) {
        const size_t rs = (size + align - 1) / align * align;  // aligned_alloc wants a multiple of the alignment
        p = std::aligned_alloc(align < sizeof(void*) ? sizeof(void*) : align, rs);
        if (p) std::memset(p, 0, rs);
    }
#if defined(__linux__) || defined(__APPLE__)
    else {
        if (align > 4096) detail::die("lowAlloc: alignment above one page is not supported", nullptr, align);
#if defined(__x86_64__)
        // The production call (MAP_32BIT is x86-only; macOS x86_64 under Rosetta honours it as well).
        void* m = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
        p = (m == MAP_FAILED) ? nullptr : m;
#else
        // No MAP_32BIT (Linux aarch64): hint mapping from 0x04000000 upward (cf. seam_mirrors.h), kept only if it
        // really landed below 4 GB. A native macOS arm64 process cannot map there at all (4 GB __PAGEZERO).
        static uintptr_t next = 0x04000000u;
        const size_t rs = (size + 4095) & ~static_cast<size_t>(4095);
        void* m = ::mmap(reinterpret_cast<void*>(next), rs, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m != MAP_FAILED) {
            if (fits32(m) && fits32(static_cast<char*>(m) + rs - 1)) {
                next = reinterpret_cast<uintptr_t>(m) + rs;
                p = m;
            } else {
                ::munmap(m, rs);
            }
        }
#endif
    }
#endif
#endif
    if (p == nullptr) detail::die("lowAlloc: no memory below 4 GB on this host", nullptr, size);
    if (!fits32(static_cast<char*>(p) + size - 1)) detail::die("lowAlloc: block is not entirely below 4 GB", p, size);
    return p;
}

// Releases a block from lowAlloc(). The Windows arena is bump-allocated, so freeing there is a no-op.
inline void lowFree(void* p, size_t size) {
    if (p == nullptr) return;
#if defined(_WIN32)
    (void)size;
#else
    if (detail::kIs32BitTarget) {
        std::free(p);
        return;
    }
#if defined(__linux__) || defined(__APPLE__)
    ::munmap(p, size == 0 ? 1 : size);
#else
    (void)size;
#endif
#endif
}

// A callable stub below 4 GB that jumps to `fn`: a slot holding a 32-bit function pointer (prockanji's slot+0x48
// callback) round-trips through the u32 only when the code address fits, and on a 64-bit host `fn` itself (in the
// image: above 4 GB on Windows and on the MAC_LDX lane) does not. On a 32-bit target `fn` is returned unchanged.
// x86-64 stub: FF 25 00 00 00 00 <8-byte absolute target> = jmp [rip+0].
inline void* lowTrampoline(void* fn) {
    if (detail::kIs32BitTarget) return fn;
#if defined(__x86_64__) || defined(_M_X64)
    void* exec = nullptr;
#if defined(_WIN32)
    // A dedicated executable region below 4 GB (the data arena is PAGE_READWRITE). PAGE_EXECUTE_READWRITE = 0x40.
    static uint8_t* base = static_cast<uint8_t*>(
        VirtualAlloc(reinterpret_cast<void*>(0x03000000), 0x10000, 0x3000 /* MEM_RESERVE|MEM_COMMIT */, 0x40));
    static size_t off = 0;
    if (base != nullptr && off + 16 <= 0x10000) {
        exec = base + off;
        off += 16;
    }
#elif defined(__linux__) || defined(__APPLE__)
    void* m = ::mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    exec = (m == MAP_FAILED) ? nullptr : m;  // one page per stub: tests make a handful
#endif
    if (exec == nullptr) detail::die("lowTrampoline: no executable memory below 4 GB", nullptr, 0x1000);
    uint8_t* t = static_cast<uint8_t*>(exec);
    t[0] = 0xFF;
    t[1] = 0x25;
    t[2] = t[3] = t[4] = t[5] = 0;
    const uint64_t target = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(fn));
    std::memcpy(t + 6, &target, 8);
    if (!fits32(t + 13)) detail::die("lowTrampoline: stub is not below 4 GB", t, 14);
    return exec;
#else
    detail::die("lowTrampoline: no stub for this 64-bit architecture", fn, 0);
#endif
}

}  // namespace lowfx
