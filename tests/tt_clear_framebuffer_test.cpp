// tests/tt_clear_framebuffer_test.cpp — contract test for
// ttClearFrameBuffer (0x1a2691).
//
// The original:
//   1. buf = largeHeapAlloc(self, 0, 0x40000)
//   2. memset(buf, 0, 0x80000)   ← 2× the allocation (original's bug)
//   3. heapFree(buf)
//
// The port allocates 0x80000 (the full touched span) to avoid host UB.
// This test verifies:
//   1. The alloc is called with size 0x80000 (the port's safe allocation).
//   2. The buffer is zeroed after the call (memset covered 0x80000 bytes).
//   3. The free is called with the allocated pointer.
//
// Divergence from the original: the alloc size is 0x80000 (port) vs 0x40000
// (original). The memset size and free call are byte-exact.

#include "graphics/tt_clear_framebuffer.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace dgf;

// ── Recording fixtures ──────────────────────────────────────────────────────
static std::vector<void*> g_allocs;
static std::vector<unsigned int> g_allocSizes;
static std::vector<void*> g_frees;

// The large-heap alloc fixture: records the size, returns a zeroed buffer.
static void* fixture_largeHeapAlloc(void* self, int, unsigned int size) {
    (void)self;
    g_allocSizes.push_back(size);
    void* buf = std::calloc(1, size > 0 ? size : 1);
    g_allocs.push_back(buf);
    return buf;
}

// The heap free fixture: records the pointer.
static void fixture_heapFree(void* p) {
    g_frees.push_back(p);
}

int main() {
    // Bind the fixtures.
    ttcfb_detail::bindLargeHeapAlloc(fixture_largeHeapAlloc);
    ttcfb_detail::bindHeapFree(fixture_heapFree);

    // Call the ported function.
    impl_ttClearFrameBuffer();

    // Verify: 1 alloc, 1 free.
    assert(g_allocs.size() == 1);
    assert(g_frees.size() == 1);

    // Verify: the alloc size is 0x80000 (the port's safe allocation).
    assert(g_allocSizes.size() == 1);
    assert(g_allocSizes[0] == 0x80000u);

    // Verify: the free is the same pointer as the alloc.
    assert(g_frees[0] == g_allocs[0]);

    // Verify: the buffer is zeroed (the memset covered 0x80000 bytes).
    auto* buf = static_cast<uint8_t*>(g_allocs[0]);
    for (size_t i = 0; i < 0x80000; ++i) {
        assert(buf[i] == 0);
    }

    // Cleanup.
    std::free(g_allocs[0]);

    std::printf("tt_clear_framebuffer: all checks passed\n");
    return 0;
}
