// MAP_32BIT is an x86-specific mmap flag (not defined on ARM). On 32-bit ARM
// the entire address space is already 32-bit, so the "only give out 32-bit
// addresses" constraint is trivially satisfied — define the flag to 0 (a no-op
// in the mmap flag mask) so the tests compile + run unmodified.
//
// Include this AFTER <sys/mman.h> (so the x86 #define MAP_32BIT 0x40 is already
// in place and the #ifndef below is a no-op there).
#ifndef DGF_MAP_32BIT_COMPAT_H
#define DGF_MAP_32BIT_COMPAT_H
#if defined(__APPLE__) && defined(__aarch64__)
// The macOS arm64 kernel has no 32-bit address-space compatibility: mman.h
// still #defines MAP_32BIT 0x8000 but mmap rejects it with EINVAL (the
// low-4GB region is not mappable at all). The whole 64-bit space is ours
// anyway, so drop the flag entirely — the fixtures are base-relative and
// never dereference absolute ORIG addresses.
#undef MAP_32BIT
#define MAP_32BIT 0
#elif !defined(MAP_32BIT)
#define MAP_32BIT 0
#endif
#endif  // DGF_MAP_32BIT_COMPAT_H
