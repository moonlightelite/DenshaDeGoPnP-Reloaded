// addrprobe: which address class (below / above 4 GB) does each allocator hand out on this host?
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <string>
#include <memory>
#include <map>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif
static int gStatic[16];
static std::vector<int> gVec(100);
static const char* cls(const void* p) {
    uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a < 0x80000000ull ? "LOW<2G" : (a <= 0xffffffffull ? "low<4G" : "HIGH>4G");
}
static void pr(const char* what, const void* p) { std::printf("%-34s %p  %s\n", what, p, cls(p)); }
int main() {
    int local = 0;
    pr("static array", gStatic);
    pr("static vector data (init)", gVec.data());
    pr("stack local", &local);
    pr("function (code)", reinterpret_cast<const void*>(&main));
    pr("string literal", "x");
    for (size_t n : {64ul, 4096ul, 1ul << 20, 4ul << 20, 64ul << 20}) {
        void* p = std::malloc(n);
        char b[40]; std::snprintf(b, sizeof b, "malloc(%zu)", n); pr(b, p);
    }
    for (size_t n : {16ul, 4096ul, 1ul << 20}) {
        void* p = ::operator new(n);
        char b[40]; std::snprintf(b, sizeof b, "operator new(%zu)", n); pr(b, p);
    }
    std::vector<uint8_t> v(1 << 20); pr("vector<u8>(1M).data()", v.data());
    std::vector<uint8_t> v2(100); pr("vector<u8>(100).data()", v2.data());
    std::string s(200, 'a'); pr("std::string(200)", s.data());
    auto u = std::make_unique<std::map<int,int>>(); pr("make_unique<map>", u.get());
    void* c = std::calloc(1, 1 << 20); pr("calloc(1M)", c);
#if defined(_WIN32)
    void* va = VirtualAlloc(nullptr, 1 << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); pr("VirtualAlloc(null,1M)", va);
    void* lo = VirtualAlloc(reinterpret_cast<void*>(0x04000000), 1 << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); pr("VirtualAlloc(@0x4000000)", lo);
    void* hp = HeapAlloc(GetProcessHeap(), 0, 4096); pr("HeapAlloc(4096)", hp);
#else
    void* a = nullptr;
    void* m = mmap(nullptr, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); pr("mmap(null,1M)", m);
#ifdef MAP_32BIT
    void* m32 = mmap(nullptr, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_32BIT, -1, 0); pr("mmap(MAP_32BIT,1M)", m32);
#endif
    if (posix_memalign(&a, 64, 4096) == 0) pr("posix_memalign(64,4096)", a);
#endif
    return 0;
}
