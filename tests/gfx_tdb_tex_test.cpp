// Direct locks for the TDB texture-header accessors + the TXM emission
// family + pdbRendETex (0x203c14).
//   1. TdbGetTexTag/TdbGetTexMax/TdbGetModelAddress: byte[1] count, tag at
//      +2, model at (byte[1]*6+0x11)&0xff0 with the +0x80 block when byte[0]
//      bit 0 is CLEAR (the disassembly-verified inversion, matching the
//      landed tdbRendModel0 header walk).
//   2. pdbRendETex: texDir == 0 delegates to pdbRend0; the dat pairs[1..3]
//      size gates; the texture walk (6-byte stride, texDir pairs by tex id,
//      the state_level_count parity dedup — live even though TxmAddTrans-
//      Packet's packet add is dead); WinAddTexFlushF no-op; the WinAddDB2
//      family emit (cull == 0: BASE [1],[3],[7]; cull != 0: SIS [2],[4],[8]).
// Fixture: the DAT/TDB/TXM containers live in a lower-2GB mmap region so the
// u32 pointer words resolve losslessly (the landed gfx_tdb_render_test
// pattern).
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/tdb_render.h"
#include "graphics/window_train.h"
#include "graphics/train_seams.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// The 32-bit pointer value of p (lossless: the fixture region is mapped in
// the lower 2 GB).
static uint32_t u32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

int main() {
    const size_t kRegion = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(
        mmap(nullptr, kRegion, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (region == MAP_FAILED) {
        std::fprintf(stderr, "mmap MAP_32BIT failed\n");
        return 2;
    }

    // The window-token fixture: the variants index winArray up to [0xe].
    static uint32_t tokens[16];
    for (int i = 0; i < 16; i++) tokens[i] = 0x2000u + static_cast<uint32_t>(i);
    const gfx::WinGroup wg{tokens};

    // ── 1. the accessors: even/odd byte-0 polarity + count + tag ────────────
    {
        uint8_t* tdb = region;
        std::memset(tdb, 0, 0x100);
        tdb[0] = 0x00;  // bit 0 CLEAR -> the +0x80 block is added
        tdb[1] = 2;     // two textures
        CHECK(gfx::tdbGetTexTag(tdb) == tdb + 2, "tex tag at byte[2]");
        CHECK(gfx::tdbGetTexMax(tdb) == 2, "tex max = byte[1]");
        // (2*6 + 0x11) & 0xff0 = 29 & 0xff0 = 0x10; bit0 clear adds 0x80
        CHECK(gfx::tdbGetModelAddress(tdb) == tdb + 0x10 + 0x80,
              "model address +0x80 on bit0 CLEAR");
        tdb[0] = 0x01;  // bit 0 SET -> no +0x80
        CHECK(gfx::tdbGetModelAddress(tdb) == tdb + 0x10,
              "model address no +0x80 on bit0 SET");
    }

    // ── 2. pdbRendETex end-to-end: base family, one texture, parity dedup ───
    {
        gfx::clearDb2Commands();
        gfx::BindSysCount(1);  // parity 1

        uint8_t* tdb = region + 0x100;   // the TDB block
        std::memset(tdb, 0, 0x100);
        tdb[0] = 0x00;
        tdb[1] = 1;                                  // one texture
        { const uint16_t id = 0; std::memcpy(tdb + 2, &id, 2); }  // tex id 0
        uint8_t* txm = region + 0x400;   // the TXM block (state_level_count 0)
        std::memset(txm, 0, 16);
        uint8_t* dat = region + 0x800;   // the dat container
        std::memset(dat, 0, 8 + 8 * 5);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 0) = u32(tdb);  // pair[1].ptr
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 4) = 1;         // pair[1].size
        uint8_t* texdir = region + 0xc00;  // the texDir container
        std::memset(texdir, 0, 8 + 8 * 2);
        *reinterpret_cast<uint32_t*>(texdir + 8 + 8 * 0 + 0) = u32(txm);  // pair[0].ptr

        gfx::pdbRendETex(wg, gfx::ALMatrix{}, dat, texdir, 0);

        CHECK(txm[9] == 1, "texture state_level_count -> parity 1");
        CHECK(gfx::db2CommandCount() == 1, "one DB2 emit (one entry, one window)");
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[1], "cull 0 -> base window [1]");
            CHECK(cmd.variant == gfx::DB2_BASE, "cull 0 -> WinAddDB2 BASE");
            CHECK(cmd.data == tdb + 0x10 + 0x80, "model = TdbGetModelAddress");
        }

        // parity dedup: _SysCount unchanged -> the texture is seen, but the
        // model emit still happens per entry
        gfx::clearDb2Commands();
        gfx::pdbRendETex(wg, gfx::ALMatrix{}, dat, texdir, 0);
        CHECK(txm[9] == 1, "parity dedup: state_level_count unchanged");
        CHECK(gfx::db2CommandCount() == 1, "model emit still runs");

        // parity flip: _SysCount 1 -> 2 re-arms the texture
        gfx::BindSysCount(2);
        gfx::clearDb2Commands();
        gfx::pdbRendETex(wg, gfx::ALMatrix{}, dat, texdir, 0);
        CHECK(txm[9] == 0, "parity flip re-arms (count -> new parity 0)");
        CHECK(gfx::db2CommandCount() == 1, "emit after re-arm");
        gfx::BindSysCount(1);
    }

    // ── 3. cull != 0: SIS family, windows [2],[4],[8] ────────────────────────
    {
        gfx::clearDb2Commands();
        gfx::BindSysCount(1);
        uint8_t* tdb = region + 0x1200;
        std::memset(tdb, 0, 0x100);
        tdb[1] = 1;
        { const uint16_t id = 0; std::memcpy(tdb + 2, &id, 2); }
        uint8_t* txm = region + 0x1400;
        std::memset(txm, 0, 16);
        uint8_t* dat = region + 0x1600;
        std::memset(dat, 0, 8 + 8 * 5);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 0) = u32(tdb);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 4) = 1;
        uint8_t* texdir = region + 0x1a00;
        std::memset(texdir, 0, 8 + 8 * 2);
        *reinterpret_cast<uint32_t*>(texdir + 8 + 8 * 0 + 0) = u32(txm);

        gfx::pdbRendETex(wg, gfx::ALMatrix{}, dat, texdir, 1);
        CHECK(gfx::db2CommandCount() == 1, "sis: one emit");
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[2], "cull 1 -> sis window [2]");
            CHECK(cmd.variant == gfx::DB2_SIS, "cull 1 -> WinAddDB2_Sis");
        }
    }

    // ── 4. texDir == 0 delegates to pdbRend0 ─────────────────────────────────
    {
        gfx::clearDb2Commands();
        uint8_t* dat = region + 0x1e00;
        std::memset(dat, 0, 8 + 8 * 5);
        // pdbRend0's model walk: pairs[pass].ptr (pass 1..3 -> pairs 1..3);
        // pair[1].size == 0 -> the size cull skips the emit.
        gfx::pdbRendETex(wg, gfx::ALMatrix{}, dat, nullptr, 0);
        CHECK(gfx::db2CommandCount() == 0, "texDir 0 + empty dat -> pdbRend0 culls");
    }

    // ── 5. PdbRendETexA: single-window analogue ([5] BASE / [6] SIS) ────────
    {
        gfx::clearDb2Commands();
        gfx::BindSysCount(1);
        uint8_t* tdb = region + 0x2000;
        std::memset(tdb, 0, 0x100);
        tdb[1] = 1;
        { const uint16_t id = 0; std::memcpy(tdb + 2, &id, 2); }
        uint8_t* txm = region + 0x2200;
        std::memset(txm, 0, 16);
        uint8_t* dat = region + 0x2400;
        std::memset(dat, 0, 8 + 8 * 5);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 0) = u32(tdb);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 4) = 1;
        uint8_t* texdir = region + 0x2600;
        std::memset(texdir, 0, 8 + 8 * 2);
        *reinterpret_cast<uint32_t*>(texdir + 8 + 8 * 0 + 0) = u32(txm);

        gfx::pdbRendETexA(wg, gfx::ALMatrix{}, dat, texdir, 0);
        CHECK(gfx::db2CommandCount() == 1, "etexA: one emit");
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[5], "etexA cull 0 -> window [5]");
            CHECK(cmd.variant == gfx::DB2_BASE, "etexA cull 0 -> BASE");
            CHECK(cmd.data == tdb + 0x10 + 0x80, "etexA model address");
        }
        CHECK(txm[9] == 1, "etexA parity store");
        gfx::clearDb2Commands();
        gfx::pdbRendETexA(wg, gfx::ALMatrix{}, dat, texdir, 1);
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[6], "etexA cull 1 -> window [6]");
            CHECK(cmd.variant == gfx::DB2_SIS, "etexA cull 1 -> SIS");
        }
    }

    // ── 6. PdbRendETexSTOffset: uv0/uv1 flow into the Db2 command ───────────
    {
        gfx::clearDb2Commands();
        gfx::BindSysCount(1);
        uint8_t* tdb = region + 0x2a00;
        std::memset(tdb, 0, 0x100);
        tdb[1] = 1;
        { const uint16_t id = 0; std::memcpy(tdb + 2, &id, 2); }
        uint8_t* txm = region + 0x2c00;
        std::memset(txm, 0, 16);
        uint8_t* dat = region + 0x2e00;
        std::memset(dat, 0, 8 + 8 * 5);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 0) = u32(tdb);
        *reinterpret_cast<uint32_t*>(dat + 8 + 8 * 1 + 4) = 1;
        uint8_t* texdir = region + 0x3000;
        std::memset(texdir, 0, 8 + 8 * 2);
        *reinterpret_cast<uint32_t*>(texdir + 8 + 8 * 0 + 0) = u32(txm);

        gfx::pdbRendETexSTOffset(wg, gfx::ALMatrix{}, dat, texdir, 0.25f, -0.5f, 0);
        CHECK(gfx::db2CommandCount() == 1, "stofs: one emit");
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[0xb], "stofs cull 0 -> window [0xb]");
            CHECK(cmd.variant == gfx::DB2_OFS_STZ, "stofs cull 0 -> OfsSTZ");
            CHECK(cmd.uv0 == 0.25f && cmd.uv1 == -0.5f, "stofs uv args flow");
        }
        gfx::clearDb2Commands();
        gfx::pdbRendETexSTOffset(wg, gfx::ALMatrix{}, dat, texdir, 0.25f, -0.5f, 1);
        if (gfx::db2CommandCount() == 1) {
            const gfx::Db2Command& cmd = gfx::db2CommandList()[0];
            CHECK(cmd.win == tokens[0xc], "stofs cull 1 -> window [0xc]");
            CHECK(cmd.variant == gfx::DB2_SIS_OFS_STZ, "stofs cull 1 -> SisOfsSTZ");
        }
        CHECK(txm[9] == 1, "stofs parity store");
    }

    // ── 7. the promoted TrainsysSlot + PdbCtl offset locks ───────────────────
    {
        gfx::TrainsysSlot ts{};
        ts.flags = 7;            ts.patternIndex = 9;
        ts.unloadCountdown = 5;  ts.briTrain = 0x1234;
        ts.animState = 0x2c;     ts.fileQueueBase = 0xbeef;
        ts.fileHandles[3] = 0x77; ts.handleCount = 4;
        ts.fileQueueID = 11;     ts.loadState = 2;
        ts.objectIdBase = 0x55aa;
        auto* raw = reinterpret_cast<uint32_t*>(&ts);
        CHECK(raw[0x14 / 4] == 7, "slot +0x14 flags");
        CHECK(raw[0x18 / 4] == 9, "slot +0x18 patternIndex");
        CHECK(raw[0x24 / 4] == 5, "slot +0x24 unloadCountdown");
        CHECK(raw[0x28 / 4] == 0x1234, "slot +0x28 briTrain");
        CHECK(raw[0x2c / 4] == 0x2c, "slot +0x2c animState");
        CHECK(raw[0x1bc / 4] == 0xbeef, "slot +0x1bc fileQueueBase");
        CHECK(raw[0x1cc / 4 + 3] == 0x77, "slot +0x1cc fileHandles[3]");
        CHECK(raw[0x28c / 4] == 4, "slot +0x28c handleCount");
        CHECK(raw[0x290 / 4] == 11, "slot +0x290 fileQueueID");
        CHECK(raw[0x294 / 4] == 2, "slot +0x294 loadState");
        CHECK(raw[0x2a8 / 4] == 0x55aa, "slot +0x2a8 objectIdBase");
        CHECK(sizeof(gfx::TrainsysSlot) == 0x2ac, "slot stride preserved");

        gfx::PdbCtl ctl{};
        ctl.texDirPtr = 0x11; ctl.dataTag = 0x22;
        ctl.dataCount = 0x33; ctl.loadVariant = 0x44;
        auto* craw = reinterpret_cast<uint32_t*>(&ctl);
        CHECK(craw[0x8 / 4] == 0x11, "pdbctl +0x8 texDirPtr");
        CHECK(craw[0xc / 4] == 0x22, "pdbctl +0xc dataTag");
        CHECK(craw[0x1c / 4] == 0x33, "pdbctl +0x1c dataCount");
        CHECK(craw[0x2c / 4] == 0x44, "pdbctl +0x2c loadVariant");
    }

    std::printf(failures ? "gfx_tdb_tex_test: %d FAIL\n" : "gfx_tdb_tex_test: all PASS\n",
                failures);
    return failures ? 1 : 0;
}
