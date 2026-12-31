// Locks the objLinkPdb (0x200fc4) port against the disassembly.
//
// objLinkPdb is the sub-object PDB linker (17 instructions, ARM mode,
// 0x200fc4..0x201000; no globals, no callees): four gates in the original's
// exact order —
//   1. the obj's flags word (+0x00) SIGNED < 0 (blt; bit31 = active),
//   2. the pdb block non-null (beq),
//   3. subIdx SIGNED >= 0 (blt),
//   4. subIdx UNSIGNED < dataCount (the pdb's +0x1c; bcs — equality fails),
// then three stores in the original's order:
//   1. obj->+0xd0 = subIdx                          (00200fdc str.w r2)
//   2. obj->+0xd4 = the pdb block                   (00200fe0 str.w r1)
//   3. obj->+0xd8 = tag[subIdx*8].word0             (00200fe4 ldr.w /
//                                                    00200fe8 str.w r3)
// where tag = resolve(pdb->+0xc). The +0xd4 pointer store and the tag
// pointer dereference are the port's two seam calls (s_pdbTokenOf at the
// 00200fe0 site, s_resolveTag at the 00200fe4 site — after the two stores,
// per the disassembly's store-before-deref order).
//
// Phases:
//   1. Happy path — the three stores with exact values + the exact
//      2-seam call sequence (args + order).
//   2. Gate matrix — each gate violated one at a time (the others valid):
//      zero stores, zero seam calls. Includes the signed/unsigned
//      boundaries (flags=0x7fffffff rejected; subIdx=-1 rejected;
//      subIdx=dataCount rejected by the bcs-on-equality; subIdx=dataCount-1
//      accepted).
//   3. Hardening — null obj (the original would fault at its first
//      instruction); resolveTag returning nullptr / unbound (the +0xd8
//      store is skipped but +0xd0/+0xd4 ARE written, per the store-before-
//      dereference order); both seams unbound (only the +0xd0 store).
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "graphics/obj_link_pdb.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The fixture blocks (the host-mirror layouts) ────────────────────────────
// g_obj: the 0x130-byte _objctl host mirror (72 u32 words). This port
// touches only +0x00 (read), +0xd0/+0xd4/+0xd8 (writes) — the rest are
// sentinels.
static std::array<uint32_t, 0x130 / 4> g_obj;
// g_pdb: the 0x30-byte _pdbctl host mirror (12 u32 words). This port touches
// only +0x0c (read, the dataTag token) and +0x1c (read, dataCount).
static std::array<uint32_t, 0x30 / 4> g_pdb;
// The tag array: 8-byte entries (2 u32 each); entry n word0 is the DAT
// pointer word stored at the obj's +0xd8.
static uint32_t g_tag[4][2];

constexpr uint32_t kFlagsWord = 0x00 / 4;
constexpr uint32_t kDataIdxWord = 0xd0 / 4;
constexpr uint32_t kModelPtrWord = 0xd4 / 4;
constexpr uint32_t kDatPtrWord = 0xd8 / 4;
constexpr uint32_t kDataTagWord = 0x0c / 4;
constexpr uint32_t kDataCountWord = 0x1c / 4;

// ── Seam recorders ──────────────────────────────────────────────────────────
enum { CALL_NONE = -1, CALL_PDBTOKEN = 0, CALL_RESOLVE = 1 };
struct SeamRec {
  int call;
  const void* ptrArg;  // f_pdbTokenOf's block pointer
  uint32_t intArg;     // f_resolveTag's token
};
static SeamRec g_log[8];
static int g_logN = 0;
static uint32_t g_pdbToken = 0x5A5A5A5A;  // the token f_pdbTokenOf returns
static const uint32_t kKnownTagToken = 7;
static bool g_resolveNull = false;        // f_resolveTag returns nullptr

static void record(int call, const void* ptrArg, uint32_t intArg) {
  if (g_logN < 8) g_log[g_logN] = {call, ptrArg, intArg};
  ++g_logN;
}

// s_pdbTokenOf (the 00200fe0 store site): RECORD + return the fixture token.
static uint32_t f_pdbTokenOf(const void* pdb) {
  record(CALL_PDBTOKEN, pdb, 0);
  return g_pdbToken;
}
// s_resolveTag (the 00200fe4 deref site): RECORD + resolve the fixture
// token (nullptr for unknown tokens / the g_resolveNull flag).
static const uint32_t* f_resolveTag(uint32_t token) {
  record(CALL_RESOLVE, nullptr, token);
  if (g_resolveNull) return nullptr;
  return token == kKnownTagToken ? g_tag[0] : nullptr;
}

static void reset() {
  g_logN = 0;
  g_resolveNull = false;
  g_pdbToken = 0x5A5A5A5A;
  for (size_t i = 0; i < g_obj.size(); ++i) g_obj[i] = 0x5A000000u + i;
  for (size_t i = 0; i < g_pdb.size(); ++i) g_pdb[i] = 0x6B000000u + i;
  for (int n = 0; n < 4; ++n) {
    g_tag[n][0] = 0xC0DE0000u + static_cast<uint32_t>(n);
    g_tag[n][1] = 0x0BEE0000u + static_cast<uint32_t>(n);
  }
  // The valid baseline: the record active (flags bit31), the pdb with
  // dataTag token 7 and 4 entries.
  g_obj[kFlagsWord] = 0x80000000u;
  g_pdb[kDataTagWord] = kKnownTagToken;
  g_pdb[kDataCountWord] = 4;
}

static bool storesAllSentinel() {
  return g_obj[kDataIdxWord] == 0x5A000000u + kDataIdxWord &&
         g_obj[kModelPtrWord] == 0x5A000000u + kModelPtrWord &&
         g_obj[kDatPtrWord] == 0x5A000000u + kDatPtrWord;
}

static void bindBoth() {
  obj_link_pdb_detail::bindPdbTokenOf(f_pdbTokenOf);
  obj_link_pdb_detail::bindTagResolve(f_resolveTag);
}

int main() {
  // ── Phase 1: the happy path — the three stores + the exact seam sequence ─
  reset();
  bindBoth();
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 2);

  CHECK(g_obj[kDataIdxWord] == 2, "phase1: +0xd0 = subIdx (2)");
  CHECK(g_obj[kModelPtrWord] == g_pdbToken, "phase1: +0xd4 = the pdb token");
  CHECK(g_obj[kDatPtrWord] == g_tag[2][0], "phase1: +0xd8 = tag[2].word0");
  CHECK(g_logN == 2, "phase1: exactly 2 seam calls");
  CHECK(g_log[0].call == CALL_PDBTOKEN, "phase1: seam call 1 = pdbTokenOf");
  CHECK(g_log[0].ptrArg == g_pdb.data(), "phase1: pdbTokenOf arg = the pdb block");
  CHECK(g_log[1].call == CALL_RESOLVE, "phase1: seam call 2 = resolveTag");
  CHECK(g_log[1].intArg == kKnownTagToken, "phase1: resolveTag arg = the +0xc token (7)");
  // A swapped order must NOT match the expected log (checker discriminates).
  {
    const SeamRec expect[2] = {
        {CALL_PDBTOKEN, g_pdb.data(), 0},
        {CALL_RESOLVE, nullptr, kKnownTagToken},
    };
    bool swappedMatches = true;
    for (int i = 0; i < 2; ++i) {
      const SeamRec got = (i == 0) ? g_log[1] : g_log[0];  // swapped view
      if (got.call != expect[i].call || got.ptrArg != expect[i].ptrArg ||
          got.intArg != expect[i].intArg)
        swappedMatches = false;
    }
    CHECK(!swappedMatches, "phase1: swapped seam order is rejected by the checker");
  }
  // The gate-1 read word + the sentinel words are untouched; the pdb block
  // is never written by objLinkPdb.
  CHECK(g_obj[kFlagsWord] == 0x80000000u, "phase1: +0x00 word not written");
  CHECK(g_obj[1] == 0x5A000001u, "phase1: sentinel word 1 untouched");
  CHECK(g_obj[kDataIdxWord - 1] == 0x5A000000u + (kDataIdxWord - 1),
        "phase1: word before +0xd0 untouched");
  CHECK(g_obj[kDatPtrWord + 1] == 0x5A000000u + (kDatPtrWord + 1),
        "phase1: word after +0xd8 untouched");
  CHECK(g_obj[g_obj.size() - 1] == 0x5A000000u + (g_obj.size() - 1),
        "phase1: last word untouched");
  CHECK(g_pdb[kDataTagWord] == kKnownTagToken, "phase1: pdb +0x0c not written");
  CHECK(g_pdb[kDataCountWord] == 4, "phase1: pdb +0x1c not written");

  // ── Phase 2: the gate matrix — one gate violated at a time ────────────────
  // 2a: gate 1 — flags = 0 (positive) -> no stores, no seam calls.
  reset();
  g_obj[kFlagsWord] = 0;
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 2);
  CHECK(storesAllSentinel(), "phase2a: flags=0 -> no stores");
  CHECK(g_logN == 0, "phase2a: flags=0 -> no seam calls");

  // 2b: gate 1 boundary — flags = 0x7fffffff (the largest positive int32;
  // the SIGNED compare rejects it; an unsigned read would accept it).
  reset();
  g_obj[kFlagsWord] = 0x7FFFFFFFu;
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 2);
  CHECK(storesAllSentinel(), "phase2b: flags=0x7fffffff -> no stores (signed gate)");
  CHECK(g_logN == 0, "phase2b: flags=0x7fffffff -> no seam calls");

  // 2c: gate 2 — pdb = null -> no stores, no seam calls.
  reset();
  impl_objLinkPdb(g_obj.data(), nullptr, 0);
  CHECK(storesAllSentinel(), "phase2c: pdb=null -> no stores");
  CHECK(g_logN == 0, "phase2c: pdb=null -> no seam calls");

  // 2d: gate 3 — subIdx = -1 (SIGNED) -> no stores, no seam calls.
  reset();
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), -1);
  CHECK(storesAllSentinel(), "phase2d: subIdx=-1 -> no stores (signed gate)");
  CHECK(g_logN == 0, "phase2d: subIdx=-1 -> no seam calls");

  // 2e: gate 4 boundary — subIdx = dataCount (bcs on equality) -> no stores.
  reset();
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 4);
  CHECK(storesAllSentinel(), "phase2e: subIdx=dataCount -> no stores (bcs equality)");
  CHECK(g_logN == 0, "phase2e: subIdx=dataCount -> no seam calls");

  // 2f: gate 4 — dataCount = 0, subIdx = 0 -> no stores.
  reset();
  g_pdb[kDataCountWord] = 0;
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 0);
  CHECK(storesAllSentinel(), "phase2f: dataCount=0 -> no stores");
  CHECK(g_logN == 0, "phase2f: dataCount=0 -> no seam calls");

  // 2g: gate 4 accept boundary — subIdx = dataCount-1 (3) -> the link
  // happens; datPtr = tag[3].word0.
  reset();
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 3);
  CHECK(g_obj[kDataIdxWord] == 3, "phase2g: subIdx=dataCount-1 -> +0xd0 = 3");
  CHECK(g_obj[kModelPtrWord] == g_pdbToken, "phase2g: subIdx=dataCount-1 -> +0xd4 = token");
  CHECK(g_obj[kDatPtrWord] == g_tag[3][0], "phase2g: subIdx=dataCount-1 -> +0xd8 = tag[3].word0");
  CHECK(g_logN == 2, "phase2g: subIdx=dataCount-1 -> 2 seam calls");

  // ── Phase 3: hardening (not in the original) ──────────────────────────────
  // 3a: null obj -> the original faults at its first instruction (00200fc4);
  // the port skips: no seam calls, no crash.
  reset();
  impl_objLinkPdb(nullptr, g_pdb.data(), 0);
  CHECK(g_logN == 0, "phase3a: obj=null -> no seam calls (hardened skip)");

  // 3b: resolveTag bound but returns nullptr -> the +0xd8 store is skipped,
  // but +0xd0/+0xd4 ARE written first (the disassembly's store-before-deref
  // order: 00200fdc/00200fe0 precede the 00200fe4 deref).
  reset();
  g_resolveNull = true;
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 1);
  CHECK(g_obj[kDataIdxWord] == 1, "phase3b: resolve null -> +0xd0 still written");
  CHECK(g_obj[kModelPtrWord] == g_pdbToken, "phase3b: resolve null -> +0xd4 still written");
  CHECK(g_obj[kDatPtrWord] == 0x5A000000u + kDatPtrWord, "phase3b: resolve null -> +0xd8 NOT written");
  CHECK(g_logN == 2, "phase3b: resolve null -> both seams still called");
  CHECK(g_log[1].call == CALL_RESOLVE, "phase3b: resolve null -> resolveTag still called");

  // 3c: resolveTag UNBOUND -> only the +0xd0/+0xd4 stores; the resolve seam
  // is never called.
  reset();
  obj_link_pdb_detail::bindTagResolve(nullptr);
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 0);
  CHECK(g_obj[kDataIdxWord] == 0, "phase3c: resolve unbound -> +0xd0 written");
  CHECK(g_obj[kModelPtrWord] == g_pdbToken, "phase3c: resolve unbound -> +0xd4 written");
  CHECK(g_obj[kDatPtrWord] == 0x5A000000u + kDatPtrWord, "phase3c: resolve unbound -> +0xd8 NOT written");
  CHECK(g_logN == 1, "phase3c: resolve unbound -> pdbTokenOf only");
  CHECK(g_log[0].call == CALL_PDBTOKEN, "phase3c: resolve unbound -> the single call is pdbTokenOf");

  // 3d: BOTH seams unbound -> only the pure +0xd0 store (the wiring is the
  // port's, not the logic's).
  reset();
  obj_link_pdb_detail::bindPdbTokenOf(nullptr);
  obj_link_pdb_detail::bindTagResolve(nullptr);
  impl_objLinkPdb(g_obj.data(), g_pdb.data(), 2);
  CHECK(g_obj[kDataIdxWord] == 2, "phase3d: both seams unbound -> +0xd0 written");
  CHECK(g_obj[kModelPtrWord] == 0x5A000000u + kModelPtrWord, "phase3d: both seams unbound -> +0xd4 NOT written");
  CHECK(g_obj[kDatPtrWord] == 0x5A000000u + kDatPtrWord, "phase3d: both seams unbound -> +0xd8 NOT written");
  CHECK(g_logN == 0, "phase3d: both seams unbound -> no seam calls");

  if (failures == 0) std::printf("obj_link_pdb_test: all checks passed\n");
  return failures;
}
