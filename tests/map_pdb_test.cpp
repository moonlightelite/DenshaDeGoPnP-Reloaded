// Locks the mapPdb (0x205511) port against the disassembly
// (src/graphics/map_pdb.h carries the instruction-by-instruction
// audit trail).
//
// The contract (from the raw disassembly):
//   if (slot1[+0x28] == 0) return;                  // the ready-flag gate
//   slot1[+0x24] = 0;                               // loadCallback ZEROED,
//                                                    // ALWAYS, first store
//   if (param_3) {                                  // TEX branch
//     slot1[+0x8]  = param_3;                       // texDirPtr
//     slot1[+0x10] = DatGetTag(param_3);            // texDirTag
//     poolSlot = pool[slotIndex];                   // slotIndex = slot1[+0x0]
//     Htex     = *(0x6e3d84);                       // read ONCE
//     piVar    = poolSlot[+0x8];                    // the POOL's texDirPtr
//     tag      = DatGetTag(piVar);
//     count    = piVar[1] = *(piVar + 4);
//     for (i = 0; i < count; i++) {
//       t = *(tag + i*8);
//       TxmAddTransPacket(Htex, t, (i16)t[+6], (i16)t[+0xe], 0);
//       t[+0x9] = 0x80;                             // AFTER the call
//     }
//     WinAddTexFlushF(Htex);                        // unconditional in-branch
//   }
//   if (param_2) {                                  // DATA branch
//     slot1[+0x4] = param_2;                        // dataPtr1
//     slot1[+0xc] = DatGetTag(param_2);             // dataTag
//     poolSlot = pool[slotIndex];                   // RE-COMPUTED
//     dpp      = poolSlot[+0x4];                    // the POOL's dataPtr1
//     poolSlot[+0x1c] = *(dpp + 4);                 // dataCount
//     PdbMapping(dpp);
//     if (poolSlot[+0x24]) poolSlot[+0x24](poolSlot);  // the stale callback
//     poolSlot[+0x28] = 2;                          // the SAME gate word
//   }
//
// Under the invariant param_1 == &pool[slotIndex] (every traced call site)
// the pool reads see exactly what the param_1 stores just wrote: piVar ==
// param_3, dpp == param_2, and the loadCallback read returns the 0 that was
// zeroed at entry (the callback can NEVER fire). The broken-invariant cases
// below lock the OTHER behaviour the disassembly dictates: the pool reads
// use the POOL's own words, and a stale pool callback DOES fire.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_pdb.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace mp = map_pdb_detail;

// Layout locks: the host slot must expose the original field semantics.
static_assert(sizeof(mp::PdbCtlMap) > 0x2c, "the slot spans the original 0x30");
static_assert(offsetof(mp::PdbCtlMap, slotIndex) == 0, "slotIndex at +0x00");
static_assert(sizeof(mp::MpdTex) == 0x10, "TXM_HEAD is 0x10 bytes");
static_assert(offsetof(mp::MpdTex, texID0) == 6, "texID0 at +0x06");
static_assert(offsetof(mp::MpdTex, state) == 9, "state at +0x09");
static_assert(offsetof(mp::MpdTex, texID1) == 14, "texID1 at +0x0e");

// The DAT record: [w0][count] — count at +0x4 (the original's layout).
struct FixDat {
    uint32_t w0;
    uint32_t count;
};
static_assert(sizeof(FixDat) == 8, "two words");

// A texture-DAT: the record, then the texture directory at +0x8 (8-byte host
// entries; the original's 4-byte entries at the same base offset).
struct FixTexDat {
    uint32_t w0;
    uint32_t count;
    uint8_t dir[8 * 4];  // 4 entries at +0x8
};
static_assert(offsetof(FixTexDat, dir) == 8, "the directory follows the record");

// ── Fixtures ──────────────────────────────────────────────────────────────
static mp::PdbCtlMap g_pool[4];
static void* g_hTexValue = reinterpret_cast<void*>(0x6f3d84);  // the Htex
static void* g_hTexSlot = g_hTexValue;

static mp::MpdTex g_tex[8];
static FixTexDat g_texDat[6];   // the texture-DAT records
static FixDat g_datDat[6];      // the data-DAT records (count at +0x4)

static void setTex(int i, int16_t id0, int16_t id1, uint8_t preState) {
    std::memset(&g_tex[i], 0, sizeof(g_tex[i]));
    g_tex[i].texID0 = id0;
    g_tex[i].texID1 = id1;
    g_tex[i].state = preState;
}
static void setTexDat(int i, uint32_t count, mp::MpdTex** texs) {
    std::memset(&g_texDat[i], 0, sizeof(g_texDat[i]));
    g_texDat[i].w0 = 0x5EED0000u + i;
    g_texDat[i].count = count;
    for (uint32_t k = 0; k < count && k < 4; ++k)
        *reinterpret_cast<mp::MpdTex**>(g_texDat[i].dir + k * 8) = texs[k];
}
static void setDat(int i, uint32_t count) {
    std::memset(&g_datDat[i], 0, sizeof(g_datDat[i]));
    g_datDat[i].w0 = 0xDA7A0000u + i;
    g_datDat[i].count = count;
}
static void clearPool() {
    for (int i = 0; i < 4; ++i) {
        std::memset(&g_pool[i], 0, sizeof(g_pool[i]));
        g_pool[i].slotIndex = static_cast<uint32_t>(i);
    }
}

// ── Recording seams ───────────────────────────────────────────────────────
static int g_dgtN = 0;
static void* g_dgtArg[8];
// The original DatGetTag: return param + 2 words (the directory base).
static void* f_datGetTag(void* rec) {
    if (g_dgtN < 8) g_dgtArg[g_dgtN] = rec;
    ++g_dgtN;
    return rec ? static_cast<uint8_t*>(rec) + 8 : nullptr;
}

static int g_pktN = 0;
struct Pkt {
    void* htex;
    mp::MpdTex* t;
    int texID0;
    int texID1;
    int fifth;
    uint8_t stateAtCall;
};
static Pkt g_pkt[16];
static void f_txmAddTransPacket(void* htex, mp::MpdTex* t, int texID0,
                                int texID1, int fifth) {
    if (g_pktN < 16)
        g_pkt[g_pktN] = Pkt{htex, t, texID0, texID1, fifth,
                            static_cast<uint8_t>(t ? t->state : 0xff)};
    ++g_pktN;
}

static int g_flushN = 0;
static void* g_flushHtex = nullptr;
static void f_winAddTexFlushF(void* htex) {
    ++g_flushN;
    g_flushHtex = htex;
}

static int g_mapN = 0;
static void* g_mapArg[4];
static void f_pdbMapping(void* rec) {
    if (g_mapN < 4) g_mapArg[g_mapN] = rec;
    ++g_mapN;
}

static int g_cbN = 0;
static mp::PdbCtlMap* g_cbSlot = nullptr;
static void f_poolCallback(mp::PdbCtlMap* s) {
    ++g_cbN;
    g_cbSlot = s;
}

static void resetCounters() {
    g_dgtN = 0;
    g_pktN = 0;
    g_flushN = 0;
    g_mapN = 0;
    g_cbN = 0;
    g_cbSlot = nullptr;
    g_flushHtex = nullptr;
}
static void bindAll() {
    mp::bindMapPdbPool(g_pool);
    mp::bindHTex(&g_hTexSlot);
    mp::bindDatGetTag(f_datGetTag);
    mp::bindMpdTxmAddTransPacket(f_txmAddTransPacket);
    mp::bindMpdWinAddTexFlushF(f_winAddTexFlushF);
    mp::bindPdbMapping(f_pdbMapping);
}

int main() {
    bindAll();

    // ── Case 1: full happy path, invariant param_1 == &pool[1] ────────────
    {
        clearPool();
        resetCounters();
        // A non-null pre-load proves the entry zero (and, under the
        // invariant, the read-back 0 that keeps the callback from firing).
        g_pool[1].loadCallback = f_poolCallback;
        g_pool[1].stateFlag = 1;  // ready
        mp::MpdTex* t01[2] = {&g_tex[0], &g_tex[1]};
        setTex(0, 500, -500, 0x42);
        setTex(1, 501, -501, 0x42);
        setTexDat(0, 2, t01);
        setDat(0, 7);
        impl_mapPdb(&g_pool[1], &g_datDat[0], &g_texDat[0]);

        CHECK(g_pool[1].loadCallback == nullptr,
              "invariant: the loadCallback zero (pre-load replaced)");
        CHECK(g_pool[1].texDirPtr == &g_texDat[0], "texDirPtr = param_3");
        CHECK(g_pool[1].texDirTag == reinterpret_cast<uint8_t*>(&g_texDat[0]) + 8,
              "texDirTag = DatGetTag(param_3)");
        CHECK(g_pool[1].dataPtr1 == &g_datDat[0], "dataPtr1 = param_2");
        CHECK(g_pool[1].dataTag == reinterpret_cast<uint8_t*>(&g_datDat[0]) + 8,
              "dataTag = DatGetTag(param_2)");
        CHECK(g_pool[1].dataCount == 7, "dataCount = *(dataPtr1 + 4)");
        CHECK(g_pool[1].stateFlag == 2, "the gate word is set to 2 on exit");

        // DatGetTag call order: param_3, piVar(== param_3), param_2.
        CHECK(g_dgtN == 3, "three DatGetTag calls");
        CHECK(g_dgtArg[0] == &g_texDat[0], "dgt[0] = param_3");
        CHECK(g_dgtArg[1] == &g_texDat[0], "dgt[1] = piVar (reads back param_3)");
        CHECK(g_dgtArg[2] == &g_datDat[0], "dgt[2] = param_2");

        CHECK(g_pktN == 2, "two texture packets");
        for (int i = 0; i < 2; ++i) {
            CHECK(g_pkt[i].htex == g_hTexValue, "Htex BY VALUE");
            CHECK(g_pkt[i].t == &g_tex[i], "t = *(tag + i*8)");
            CHECK(g_pkt[i].texID0 == (i == 0 ? 500 : 501), "texID0");
            CHECK(g_pkt[i].texID1 == (i == 0 ? -500 : -501),
                  "texID1 (sign-extended)");
            CHECK(g_pkt[i].fifth == 0, "the constant 5th arg 0");
            CHECK(g_pkt[i].stateAtCall == 0x42,
                  "state UNCHANGED at call time (the store is AFTER)");
        }
        CHECK(g_tex[0].state == 0x80 && g_tex[1].state == 0x80,
              "the state byte is 0x80 after the run");
        CHECK(g_flushN == 1, "exactly one flush (in the TEX branch)");
        CHECK(g_flushHtex == g_hTexValue, "the flush takes Htex");
        CHECK(g_mapN == 1, "exactly one PdbMapping");
        CHECK(g_mapArg[0] == &g_datDat[0], "PdbMapping(pool's dataPtr1)");
        CHECK(g_cbN == 0, "invariant: the callback CANNOT fire (read 0)");
    }

    // ── Case 2: not ready (stateFlag == 0) — nothing runs ─────────────────
    {
        clearPool();
        resetCounters();
        g_pool[1].loadCallback = f_poolCallback;  // must SURVIVE
        g_pool[1].stateFlag = 0;
        mp::MpdTex* t[1] = {&g_tex[0]};
        setTex(0, 1, -1, 0);
        setTexDat(1, 1, t);
        setDat(1, 3);
        impl_mapPdb(&g_pool[1], &g_datDat[1], &g_texDat[1]);

        CHECK(g_dgtN == 0, "not ready: no DatGetTag");
        CHECK(g_pktN == 0, "not ready: no packets");
        CHECK(g_flushN == 0, "not ready: no flush");
        CHECK(g_mapN == 0, "not ready: no PdbMapping");
        CHECK(g_cbN == 0, "not ready: no callback");
        CHECK(g_pool[1].loadCallback == f_poolCallback,
              "not ready: the loadCallback is NOT zeroed (the gate is first)");
        CHECK(g_pool[1].texDirPtr == nullptr, "not ready: texDirPtr untouched");
        CHECK(g_pool[1].dataPtr1 == nullptr, "not ready: dataPtr1 untouched");
        CHECK(g_pool[1].stateFlag == 0, "not ready: stateFlag untouched");
    }

    // ── Case 3: param_3 == null (no TEX branch), invariant pool[2] ────────
    {
        clearPool();
        resetCounters();
        g_pool[2].stateFlag = 1;
        g_pool[2].loadCallback = f_poolCallback;
        setDat(2, 11);
        impl_mapPdb(&g_pool[2], &g_datDat[2], nullptr);

        CHECK(g_pool[2].loadCallback == nullptr, "the zero still runs");
        CHECK(g_dgtN == 1, "one DatGetTag (param_2 only)");
        CHECK(g_dgtArg[0] == &g_datDat[2], "the lone DatGetTag is param_2");
        CHECK(g_pktN == 0, "no packets without a texDir");
        CHECK(g_flushN == 0, "no flush without a texDir");
        CHECK(g_pool[2].texDirPtr == nullptr, "texDirPtr untouched");
        CHECK(g_pool[2].texDirTag == nullptr, "texDirTag untouched");
        CHECK(g_pool[2].dataPtr1 == &g_datDat[2], "dataPtr1 set");
        CHECK(g_pool[2].dataCount == 11, "dataCount set");
        CHECK(g_mapN == 1 && g_mapArg[0] == &g_datDat[2], "PdbMapping ran");
        CHECK(g_pool[2].stateFlag == 2, "stateFlag set to 2");
        CHECK(g_cbN == 0, "invariant: no callback");
    }

    // ── Case 4: param_2 == null (no DATA branch), texDir count 0 ──────────
    {
        clearPool();
        resetCounters();
        g_pool[3].stateFlag = 1;
        g_pool[3].dataPtr1 = reinterpret_cast<void*>(0x77);  // sentinel
        g_pool[3].dataCount = 0x99;
        g_pool[3].loadCallback = f_poolCallback;
        mp::MpdTex* t[1] = {&g_tex[2]};
        setTex(2, 9, -9, 0x11);
        setTexDat(2, 0, t);  // count 0: the loop is skipped, the flush runs
        impl_mapPdb(&g_pool[3], nullptr, &g_texDat[2]);

        CHECK(g_pool[3].loadCallback == nullptr, "the zero still runs");
        CHECK(g_dgtN == 2, "two DatGetTag calls (both param_3)");
        CHECK(g_dgtArg[0] == &g_texDat[2] && g_dgtArg[1] == &g_texDat[2],
              "dgt[0]=param_3, dgt[1]=piVar (reads back param_3)");
        CHECK(g_pktN == 0, "count=0: no packets");
        CHECK(g_tex[2].state == 0x11, "count=0: the texture untouched");
        CHECK(g_flushN == 1, "count=0: the flush STILL runs");
        CHECK(g_pool[3].texDirPtr == &g_texDat[2], "texDirPtr set");
        CHECK(g_pool[3].texDirTag ==
                  reinterpret_cast<uint8_t*>(&g_texDat[2]) + 8,
              "texDirTag set");
        CHECK(g_pool[3].dataPtr1 == reinterpret_cast<void*>(0x77),
              "dataPtr1 untouched (no DATA branch)");
        CHECK(g_pool[3].dataCount == 0x99, "dataCount untouched");
        CHECK(g_mapN == 0, "no PdbMapping");
        CHECK(g_pool[3].stateFlag == 1, "stateFlag untouched (still 1)");
        CHECK(g_cbN == 0, "no callback");
    }

    // ── Case 5: both null — only the zero ─────────────────────────────────
    {
        clearPool();
        resetCounters();
        g_pool[0].stateFlag = 1;
        g_pool[0].loadCallback = f_poolCallback;
        impl_mapPdb(&g_pool[0], nullptr, nullptr);
        CHECK(g_pool[0].loadCallback == nullptr, "the zero ran");
        CHECK(g_dgtN == 0 && g_pktN == 0 && g_flushN == 0 && g_mapN == 0 &&
                  g_cbN == 0,
              "both null: no seam calls beyond the zero");
        CHECK(g_pool[0].stateFlag == 1, "stateFlag untouched");
    }

    // ── Case 6: broken invariant — param_1 is a standalone block ──────────
    {
        clearPool();
        resetCounters();
        mp::PdbCtlMap standalone;
        std::memset(&standalone, 0, sizeof(standalone));
        standalone.slotIndex = 2;  // the pool index it addresses
        standalone.stateFlag = 1;  // ready (independent of pool[2].stateFlag)
        standalone.loadCallback = f_poolCallback;

        // pool[2] carries its OWN words — the ones the pool reads use:
        mp::MpdTex* tb[1] = {&g_tex[3]};
        setTex(3, 600, -600, 0x5A);
        setTexDat(3, 1, tb);       // the POOL's texDir
        setDat(3, 13);             // the POOL's data record count
        g_pool[2].texDirPtr = &g_texDat[3];
        g_pool[2].dataPtr1 = &g_datDat[3];
        g_pool[2].loadCallback = f_poolCallback;  // a STALE live callback
        g_pool[2].stateFlag = 5;

        mp::MpdTex* tc[1] = {&g_tex[4]};
        setTex(4, 700, -700, 0x00);
        setTexDat(4, 1, tc);       // param_3 (stored into the standalone)
        setDat(4, 17);             // param_2 (count 17 — must NOT win)
        impl_mapPdb(&standalone, &g_datDat[4], &g_texDat[4]);

        // The param_1 block: the own-block stores.
        CHECK(standalone.loadCallback == nullptr, "standalone zeroed");
        CHECK(standalone.texDirPtr == &g_texDat[4], "standalone texDirPtr");
        CHECK(standalone.texDirTag == reinterpret_cast<uint8_t*>(&g_texDat[4]) + 8,
              "standalone texDirTag");
        CHECK(standalone.dataPtr1 == &g_datDat[4], "standalone dataPtr1");
        CHECK(standalone.dataTag == reinterpret_cast<uint8_t*>(&g_datDat[4]) + 8,
              "standalone dataTag");
        CHECK(standalone.stateFlag == 1,
              "standalone stateFlag untouched (the 2 goes to the pool)");

        // DatGetTag order: param_3, then the POOL's texDir, then param_2.
        CHECK(g_dgtN == 3, "three DatGetTag calls");
        CHECK(g_dgtArg[0] == &g_texDat[4], "dgt[0] = param_3");
        CHECK(g_dgtArg[1] == &g_texDat[3],
              "dgt[1] = the POOL's texDir (NOT param_3)");
        CHECK(g_dgtArg[2] == &g_datDat[4], "dgt[2] = param_2");

        // The TEX loop maps the POOL's directory, not param_3's.
        CHECK(g_pktN == 1, "one packet (the pool texDir's count)");
        CHECK(g_pkt[0].t == &g_tex[3], "t comes from the POOL's directory");
        CHECK(g_pkt[0].texID0 == 600 && g_pkt[0].texID1 == -600, "pool texID");
        CHECK(g_pkt[0].htex == g_hTexValue, "Htex BY VALUE");
        CHECK(g_tex[3].state == 0x80, "the pool texture mapped");
        CHECK(g_tex[4].state == 0x00, "param_3's texture NOT mapped");
        CHECK(g_flushN == 1, "the flush ran");

        // The DATA branch: the POOL's dataPtr1 wins (count 13, not 17).
        CHECK(g_pool[2].dataCount == 13, "dataCount from the POOL's record");
        CHECK(g_mapN == 1 && g_mapArg[0] == &g_datDat[3],
              "PdbMapping takes the POOL's dataPtr1");
        // The stale pool callback FIRES with the pool slot's own address.
        CHECK(g_cbN == 1, "broken invariant: the stale callback fires");
        CHECK(g_cbSlot == &g_pool[2], "the callback got the POOL slot addr");
        CHECK(g_pool[2].stateFlag == 2, "the pool gate word is 2 on exit");
    }

    // ── Case 7: unbound pool — own-block stores only ──────────────────────
    {
        resetCounters();
        mp::PdbCtlMap standalone;
        std::memset(&standalone, 0, sizeof(standalone));
        standalone.slotIndex = 0;
        standalone.stateFlag = 1;
        standalone.loadCallback = f_poolCallback;
        mp::MpdTex* t[1] = {&g_tex[5]};
        setTex(5, 1, -1, 0);
        setTexDat(5, 1, t);
        setDat(5, 4);
        mp::bindMapPdbPool(nullptr);
        impl_mapPdb(&standalone, &g_datDat[5], &g_texDat[5]);

        CHECK(standalone.loadCallback == nullptr, "the zero still runs");
        CHECK(standalone.texDirPtr == &g_texDat[5], "texDirPtr store kept");
        CHECK(standalone.texDirTag == reinterpret_cast<uint8_t*>(&g_texDat[5]) + 8,
              "texDirTag store kept (the DatGetTag seam still ran)");
        CHECK(standalone.dataPtr1 == &g_datDat[5], "dataPtr1 store kept");
        CHECK(standalone.dataTag == reinterpret_cast<uint8_t*>(&g_datDat[5]) + 8,
              "dataTag store kept");
        CHECK(g_dgtN == 2, "two DatGetTag (param_3, param_2 — no pool reads)");
        CHECK(g_dgtArg[0] == &g_texDat[5] && g_dgtArg[1] == &g_datDat[5],
              "the pool-addressed DatGetTag calls are skipped");
        CHECK(g_pktN == 0 && g_flushN == 0 && g_mapN == 0 && g_cbN == 0,
              "unbound pool: no loop/flush/mapping/callback");
        mp::bindMapPdbPool(g_pool);
    }

    // ── Case 8: null param_1 — a pure no-op ───────────────────────────────
    {
        resetCounters();
        impl_mapPdb(nullptr, &g_datDat[0], &g_texDat[0]);
        CHECK(g_dgtN == 0 && g_pktN == 0 && g_flushN == 0 && g_mapN == 0 &&
                  g_cbN == 0,
              "null param_1: nothing runs");
    }

    // ── Case 9: null pool texDir (broken invariant) — hardened, no loop ──
    {
        clearPool();
        resetCounters();
        mp::PdbCtlMap standalone;
        std::memset(&standalone, 0, sizeof(standalone));
        standalone.slotIndex = 1;
        standalone.stateFlag = 1;
        g_pool[1].texDirPtr = nullptr;  // the pool's texDir is null
        g_pool[1].stateFlag = 1;
        mp::MpdTex* t[1] = {&g_tex[6]};
        setTex(6, 3, -3, 0);
        setTexDat(0, 1, t);  // param_3 (non-null, into the standalone)
        impl_mapPdb(&standalone, nullptr, &g_texDat[0]);

        CHECK(g_dgtN == 2, "two DatGetTag (param_3, then the NULL pool texDir)");
        CHECK(g_dgtArg[0] == &g_texDat[0], "dgt[0] = param_3");
        CHECK(g_dgtArg[1] == nullptr, "dgt[1] = NULL (the pool's texDirPtr)");
        CHECK(g_pktN == 0, "null piVar: no packets (the original would fault)");
        CHECK(g_flushN == 1, "the flush still runs");
    }

    if (failures == 0) std::printf("map_pdb_test: all PASS\n");
    return failures;
}
