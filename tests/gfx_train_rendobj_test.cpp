// tests/gfx_train_rendobj_test.cpp
//
// Byte-exact logic check for the per-object render-command producer
// (src/graphics/train_rendobj.h: rendObj, the port of __rendobj @ 0x201478):
// the cull gate (cull < 0 / flags bit 29), the Pdb side-effect bits
// (21/20/19/18 + the ×0.25 colour scale + the ConvTextureUse16/status gate),
// the WinSetDBBaseColorRGBF / WinSetSpecularS gates, the objectId/subHandle
// command branches, the full 112-byte render-command field wiring (pos /
// scale / quat / colour × 1/128 / screen / drawPrio / flag50 / useScale /
// texFlag / visible / active / flag58 / light / uv / modeIndex), the
// subObjPtr slot tokens (pool registry), and the rendPdbDirectWithAttr
// argument order. The seam functions (the four objCalcCoord seams + the ten
// __rendobj seams + the pool registry) are provided here with fixed test
// fixtures so the port's logic is exercised in isolation.

#include "../src/graphics/pdb_link.h"
#include "../src/graphics/train_rendobj.h"
#include "../src/graphics/riltrain.h"

#include <cmath>
#include <cstdio>

using namespace dgf::gfx;

static int g_fails = 0;
static int g_checks = 0;

static int Check(bool ok, const char* what) {
  ++g_checks;
  if (!ok) {
    ++g_fails;
    std::printf("FAIL: %s\n", what);
  }
  return ok ? 1 : 0;
}

static bool feq(float a, float b) { return a == b; }

// ── Test fixtures for the seams ─────────────────────────────────────────────
static TrainObjCtl g_objs[4];  // the object pool (4 slots)
static CameraMatrices g_cam;

// The objCalcCoord cull control: pdbCheckBound's return value.
static int g_cullResult = 0;
// The __rendobj engine-state controls.
static bool g_convUse16 = false;
static int g_status354 = 0;
static uint32_t g_screenToken = 0x40001000;

// The pool registry state (the test's own definitions of the registry seams).
static TrainObjCtl* g_poolBase = nullptr;
static uint32_t g_poolCount = 0;
static uint32_t g_poolToken = 0;

// The recorder: captures the __rendobj side effects.
struct Recorder {
  int onTex = 0, offTex = 0, onLight = 0, offLight = 0;
  uint32_t pdbDat = 0;
  int baseColorCalls = 0;
  float baseR = 0, baseG = 0, baseB = 0;
  int specCalls = 0;
  float spec = 0;
  int rendCalls = 0;
  uint32_t r_hg = 0, r_pdb = 0, r_dat = 0, r_flags = 0;
  int r_cull = 0;
  float r_c3 = 0, r_uv0 = 0, r_uv1 = 0;
};
static Recorder g;

namespace dgf { namespace gfx {

// ── The objCalcCoord seams (train_objcalc.h) ────────────────────────────────
const CameraMatrices& wgpGetCamera(uint32_t) { return g_cam; }
int pdbCheckBound(uint32_t, const ALMatrix&, uint32_t) { return g_cullResult; }
TrainObjCtl* resolveObj(uint32_t) { return nullptr; }
uint32_t* resolveSubArray(uint32_t) { return nullptr; }

// ── The __rendobj seams (train_rendobj.h) ───────────────────────────────────
void pdbOnTexture(uint32_t d) { ++g.onTex; g.pdbDat = d; }
void pdbOffTexture(uint32_t d) { ++g.offTex; g.pdbDat = d; }
void pdbOnLight(uint32_t d) { ++g.onLight; g.pdbDat = d; }
void pdbOffLight(uint32_t d) { ++g.offLight; g.pdbDat = d; }
bool convTextureUse16() { return g_convUse16; }
int gameStatusWord354() { return g_status354; }
void winSetDBBaseColorRGBF(float r, float gg, float b) {
  ++g.baseColorCalls;
  g.baseR = r; g.baseG = gg; g.baseB = b;
}
void winSetSpecularS(float s) { ++g.specCalls; g.spec = s; }
uint32_t winScreenPtr(uint32_t) { return g_screenToken; }
void rendPdbDirectWithAttr(uint32_t hg, uint32_t pdb, uint32_t dat,
                           const ALMatrix&, float c3, float uv0, float uv1,
                           uint32_t flags, int cull) {
  ++g.rendCalls;
  g.r_hg = hg; g.r_pdb = pdb; g.r_dat = dat;
  g.r_c3 = c3; g.r_uv0 = uv0; g.r_uv1 = uv1;
  g.r_flags = flags; g.r_cull = cull;
}

// ── The pool token registry (train_rendobj.h) ───────────────────────────────
void bindObjPool(TrainObjCtl* base, uint32_t count, uint32_t baseToken) {
  g_poolBase = base; g_poolCount = count; g_poolToken = baseToken;
}
uint32_t subObjToken(const TrainObjCtl* obj) {
  if (!g_poolBase || !obj) return 0;
  const ptrdiff_t slot = obj - g_poolBase;
  if (slot < 0 || slot >= static_cast<ptrdiff_t>(g_poolCount)) return 0;
  return g_poolToken + static_cast<uint32_t>(slot) * 0x130u + 0x118u;
}
TrainObjCtl* objFromSubObjToken(uint32_t token) {
  if (!g_poolBase) return nullptr;
  if (token < g_poolToken + 0x118u) return nullptr;
  const uint32_t off = token - g_poolToken - 0x118u;
  if (off % 0x130u) return nullptr;
  const uint32_t slot = off / 0x130u;
  if (slot >= g_poolCount) return nullptr;
  return g_poolBase + slot;
}

// ── The entryRilTrain seams (riltrain.h) ────────────────────────────────────
static int qmt_way = 0, qmt_entry = 0, qmt_tid = 0, qmt_a11 = 0, qmt_a12 = 0;
static int qmt_ret = -1;
static int qmt_calls = 0;
static int qmtWay(int way, int entry, int tid, int a11, int a12) {
  ++qmt_calls;
  qmt_way = way; qmt_entry = entry; qmt_tid = tid; qmt_a11 = a11; qmt_a12 = a12;
  return qmt_ret;
}
static int wno_slot = -1, wno_a = -1, wno_b = -1;
static uint32_t attr_mask = 0;
static int attr_slot = -1;
static int setWnoCalls = 0, attrCalls = 0;
static void setWno(int slot, int a, int b) {
  ++setWnoCalls; wno_slot = slot; wno_a = a; wno_b = b;
}
static void setAttr(int slot, uint32_t mask) {
  ++attrCalls; attr_slot = slot; attr_mask = mask;
}
static void* entryTs(int slot) {
  // Distinguishable per-slot fake trainsys pointers (u32-token checkable).
  static char fake[3 * 8];
  return fake + slot * 8;
}
}}  // namespace dgf::gfx

// The slot token for pool index `slot` (pool bound at base token 0).
static uint32_t tok(int slot) { return 0x130u * static_cast<uint32_t>(slot) + 0x118u; }

static void setIdentityCam() {
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c)
      g_cam.view.m[r][c] = (r == c) ? 1.0f : 0.0f;
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c)
      g_cam.proj.m[r][c] = (r == c) ? 1.0f : 0.0f;
}

// Full reset: recorder + command queue + pool + objects + controls.
static void resetAll() {
  g = Recorder{};
  g_convUse16 = false;
  g_status354 = 0;
  g_cullResult = 0;
  g_screenToken = 0x40001000;
  clearObjectCommands();
  for (int i = 0; i < 4; ++i) g_objs[i] = TrainObjCtl{};
  bindObjPool(g_objs, 4, 0);
  setIdentityCam();
}

// A base render object in pool slot 1: computedFlag bit 3 set (objCalcCoord
// skips the local/world matrix rebuild, so the fixture's worldMatrix stands),
// model + DAT set (the cull block runs), bound left at its default 0 (so
// objCalcCoord returns 0 — in bounds, no cull, no flag mutation).
static TrainObjCtl& baseObj() {
  TrainObjCtl& o = g_objs[1];
  o.computedFlag = 0x8;
  o.modelPtr = 0x1111;
  o.datPtr = 0x2222;
  o.hWinGroup = 0x5555;
  return o;
}

// An identity world matrix with the given translation column.
static void setIdentityWorld(TrainObjCtl& o, float tx, float ty, float tz) {
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c)
      o.worldMatrix[r * 4 + c] = (r == c) ? 1.0f : 0.0f;
  o.worldMatrix[3] = tx;
  o.worldMatrix[7] = ty;
  o.worldMatrix[11] = tz;
}

int main() {
  // ── The pool token registry ──────────────────────────────────────────────
  {
    resetAll();
    // ── objLinkPdb (0x200fc4) — the sub-object linker ──────────────────────
    {
        // The parent _pdbctl: the dataTag registered as a u32 token, the
        // sub entries 8 bytes; entry 1's first word = 0x52e.
        alignas(4) static uint32_t subs[4] = {0x51d, 0, 0x52e, 0};
        PdbCtl parent;
        parent.dataTag = pdbHostTagRegister(subs);
        parent.dataCount = 2;
        Check(parent.dataTag != 0, "objLinkPdb: the tag registered");
        // The registry policy: idempotent re-registration, growth past any
        // fixed capacity, and the reset.
        Check(pdbHostTagRegister(subs) == parent.dataTag,
              "registry: the idempotent re-registration returns the same token");
        {
            alignas(4) static uint32_t extra[16];
            uint32_t last = parent.dataTag;
            for (int i = 0; i < 12; ++i) {
                last = pdbHostTagRegister(extra + i);
                Check(last != 0, "registry: the growth slot registered");
            }
            Check(pdbHostTagRegister(extra + 11) == last,
                  "registry: the post-growth idempotence");
            Check(pdbHostTagResolve(0) == nullptr, "registry: token 0 = null");
            Check(pdbHostTagResolve(static_cast<uint32_t>(parent.dataTag + 9999)) == nullptr,
                  "registry: the out-of-range token = null");
            pdbHostTagReset();
            Check(pdbHostTagResolve(parent.dataTag) == nullptr,
                  "registry: the reset clears the tokens");
            parent.dataTag = pdbHostTagRegister(subs);   // re-arm for the link locks
        }
        TrainObjCtl& o = g_objs[1];
        o = TrainObjCtl{};
        o.flags = 0x80000000u;               // active (bit 31)
        objLinkPdb(o, parent, 1);
        Check(o.dataIdx == 1, "objLinkPdb: dataIdx = 1");
        Check(o.modelPtr != 0 && pdbFromToken(o.modelPtr) == &parent,
              "objLinkPdb: modelPtr resolves back to the pdb block");
        Check(o.datPtr == 0x52e, "objLinkPdb: datPtr = the resolved tag entry 1");
        // Gate: the inactive record untouched.
        o.flags = 0x7fffffffu;
        objLinkPdb(o, parent, 0);
        Check(o.dataIdx == 1, "objLinkPdb: the inactive record untouched");
        // Gate: the index out of range.
        o.flags = 0x80000000u;
        objLinkPdb(o, parent, 2);
        Check(o.datPtr == 0x52e, "objLinkPdb: the out-of-range index untouched");
        // Gate: the unresolved tag (token 0).
        o.flags = 0x80000000u;
        PdbCtl untagged{};
        untagged.dataCount = 2;
        objLinkPdb(o, untagged, 0);
        Check(o.dataIdx == 1, "objLinkPdb: the unresolved-tag parent untouched");
        o.flags = 0;
    }

    Check(subObjToken(&g_objs[0]) == tok(0), "token slot 0 = base + 0*0x130 + 0x118");
    Check(subObjToken(&g_objs[2]) == tok(2), "token slot 2 = base + 2*0x130 + 0x118");
    Check(objFromSubObjToken(tok(2)) == &g_objs[2], "inverse: token slot 2 -> &g_objs[2]");
    Check(objFromSubObjToken(tok(0)) == &g_objs[0], "inverse: token slot 0 -> &g_objs[0]");
    Check(objFromSubObjToken(0x100) == nullptr, "inverse: below base + 0x118 -> null");
    Check(objFromSubObjToken(0x119) == nullptr, "inverse: misaligned -> null");
    Check(objFromSubObjToken(tok(4)) == nullptr, "inverse: out of range -> null");
    Check(subObjToken(g_objs) == tok(0), "token: the pool base itself = slot 0");
    // A nonzero base token (mirroring a runtime pool base).
    bindObjPool(g_objs, 4, 0x40000000);
    Check(subObjToken(&g_objs[1]) == 0x40000000 + 0x130 + 0x118, "token: nonzero base");
    Check(objFromSubObjToken(0x40000000 + 0x130 + 0x118) == &g_objs[1],
          "inverse: nonzero base");
  }

  // ── Cull: out of bounds + subHandle 0 -> nothing ─────────────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.bound = 0xfffffffe;  // unchecked sentinel -> pdbCheckBound
    g_cullResult = -1;     // out of bounds
    o.subHandle = 0;
    rendObj(o);
    Check(objectCommandCount() == 0, "cull (oob, no sub) -> no command");
    Check(g.rendCalls == 0, "cull (oob, no sub) -> no rendPdb");
    Check(g.baseColorCalls == 0, "cull -> no WinSetDBBaseColor");
    Check(g.specCalls == 0, "cull -> no WinSetSpecularS");
    Check(g.onTex == 0 && g.offTex == 0 && g.onLight == 0 && g.offLight == 0,
          "cull -> no Pdb side effects");
  }

  // ── Cull: out of bounds + subHandle -> the cull command ──────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 9, 8, 7);
    o.bound = 0xfffffffe;
    g_cullResult = -1;
    o.subHandle = 0x77;
    o.color[0] = 128; o.color[1] = 64; o.color[2] = 32; o.color[3] = 16;
    rendObj(o);
    Check(objectCommandCount() == 1, "cull command emitted");
    const DALObjectCommand& c = objectCommandList().back();
    Check(c.objectId == 0, "cull: objectId = 0");
    Check(c.visible == 0, "cull: visible = 0");
    Check(c.texFlag == 0, "cull: texFlag = 0");
    Check(c.active == 0, "cull: active = 0");
    Check(c.flag58 == 0, "cull: flag58 = 0");
    Check(c.modeIndex == 3, "cull: modeIndex = 3");
    Check(c.light == 0.0f, "cull: light = 0");
    Check(c.subObjPtr == tok(1), "cull: subObjPtr = the slot token");
    Check(g.rendCalls == 0, "cull -> no rendPdb");
  }

  // ── Cull: flags bit 29 (cull = 0, in bounds) -> the cull command ─────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.flags = 0x20000000;
    o.subHandle = 5;
    rendObj(o);
    Check(objectCommandCount() == 1, "bit 29 -> the cull command");
    Check(objectCommandList().back().visible == 0, "bit 29 cull: visible = 0");
    Check(objectCommandList().back().subObjPtr == tok(1), "bit 29 cull: subObjPtr token");
    Check(g.rendCalls == 0, "bit 29 cull -> no rendPdb");
  }

  // ── Render: basic (sub + object id, identity world) ──────────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 1, 2, 3);
    o.subHandle = 0x77;
    o.objectId = 0xABC;
    o.light = 0.5f;
    o.modeIndex = 5;
    o.color[0] = 128; o.color[1] = 64; o.color[2] = 32; o.color[3] = 16;
    rendObj(o);
    Check(objectCommandCount() == 1, "render command emitted");
    const DALObjectCommand& c = objectCommandList().back();
    Check(c.objectId == 0xABC, "render: objectId");
    Check(feq(c.posX, 1.0f) && feq(c.posY, 2.0f) && feq(c.posZ, 3.0f),
          "render: pos = the world translation");
    Check(feq(c.scaleX, 1.0f) && feq(c.scaleY, 1.0f) && feq(c.scaleZ, 1.0f),
          "render: identity scale");
    Check(c.flag58 == 0, "render: identity scale -> flag58 = 0");
    Check(feq(c.quatX, 0.0f) && feq(c.quatY, 0.0f) && feq(c.quatZ, 0.0f) && feq(c.quatW, 1.0f),
          "render: identity quat (0,0,0,1)");
    Check(feq(c.color0, 1.0f) && feq(c.color1, 0.5f) && feq(c.color2, 0.25f) &&
          feq(c.color3, 0.125f),
          "render: colour × 1/128");
    Check(c.subObjPtr == tok(1), "render: subObjPtr = the slot token");
    Check(c.screenPtr == g_screenToken, "render: screenPtr = the seam token");
    Check(c.visible == 1 && c.texFlag == 1 && c.active == 0,
          "render: visible/texFlag/active");
    Check(c.useScale == 1 && feq(c.drawPrio, 0.0f) && c.flag50 == 0,
          "render: 0x8030000 clear -> unit scale");
    Check(c.light == 0.5f, "render: light from the object");
    Check(c.modeIndex == 5, "render: modeIndex from the object");
    Check(feq(c.uvOffsetX, 0.0f) && feq(c.uvOffsetY, 0.0f),
          "render: uv unset (no 0x30000)");
    // The side effects.
    Check(g.baseColorCalls == 1 && feq(g.baseR, 128.0f) && feq(g.baseG, 64.0f) &&
          feq(g.baseB, 32.0f),
          "render: WinSetDBBaseColor (non-specular) = the raw colour");
    Check(g.specCalls == 0, "render: no WinSetSpecularS (no bit 17)");
    Check(g.rendCalls == 1, "render: rendPdb called");
    Check(g.r_hg == 0x5555 && g.r_pdb == 0x1111 && g.r_dat == 0x2222,
          "rendPdb: (hg, pdbctl, DAT)");
    Check(feq(g.r_c3, 16.0f) && feq(g.r_uv0, 0.0f) && feq(g.r_uv1, 0.0f),
          "rendPdb: colour3 / uv (raw, un-scaled)");
    Check(g.r_flags == 0, "rendPdb: the flags word (unmutated)");
    Check(g.r_cull == 0, "rendPdb: the cull result");
    Check(g.onTex == 0 && g.offTex == 0 && g.onLight == 0 && g.offLight == 0,
          "render: no Pdb side effects");
  }

  // ── Render: non-identity scale -> flag58 = 1 ─────────────────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    for (int i = 0; i < 12; ++i) o.worldMatrix[i] = 0.0f;
    o.worldMatrix[0] = 2.0f; o.worldMatrix[5] = 3.0f; o.worldMatrix[10] = 4.0f;
    o.worldMatrix[3] = 1.0f; o.worldMatrix[7] = 2.0f; o.worldMatrix[11] = 3.0f;
    o.subHandle = 1;
    o.objectId = 1;
    rendObj(o);
    const DALObjectCommand& c = objectCommandList().back();
    Check(feq(c.scaleX, 2.0f) && feq(c.scaleY, 3.0f) && feq(c.scaleZ, 4.0f),
          "diagonal world: Decompose scale (2,3,4)");
    Check(c.flag58 == 1, "non-identity scale -> flag58 = 1");
    Check(feq(c.quatW, 1.0f) && feq(c.quatX, 0.0f) && feq(c.quatY, 0.0f) &&
          feq(c.quatZ, 0.0f),
          "diagonal world: the rotation quat is still identity");
    Check(feq(c.posX, 1.0f) && feq(c.posY, 2.0f) && feq(c.posZ, 3.0f),
          "diagonal world: the translation survives");
  }

  // ── Pdb side-effect bits 21/20/19/18 + the ×0.25 scale ───────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1;
    o.objectId = 1;
    o.flags = 0x200000u | 0x100000u | 0x80000u | 0x40000u;
    o.color[0] = 100.0f; o.color[1] = 200.0f; o.color[2] = 300.0f; o.color[3] = 400.0f;
    rendObj(o);
    Check(g.onTex == 1 && g.offTex == 1 && g.onLight == 1 && g.offLight == 1,
          "all four Pdb calls");
    Check(g.pdbDat == 0x2222, "Pdb: the DAT (+0xd8) argument");
    Check(o.flags == 0x40000u, "flags: bits 21/20/19 cleared, bit 18 stays");
    Check(feq(o.color[0], 25.0f) && feq(o.color[1], 50.0f) && feq(o.color[2], 75.0f) &&
          feq(o.color[3], 400.0f),
          "×0.25 applied to colour[0..2] only (convUse16 = 0 fallback)");
    const DALObjectCommand& c = objectCommandList().back();
    Check(feq(c.color0, 25.0f / 128.0f) && feq(c.color1, 50.0f / 128.0f) &&
          feq(c.color2, 75.0f / 128.0f) && feq(c.color3, 400.0f / 128.0f),
          "command colour = the scaled colour × 1/128");
    Check(feq(g.baseR, 25.0f) && feq(g.baseG, 50.0f) && feq(g.baseB, 75.0f),
          "WinSetDBBase = the scaled colour");
    Check(c.useScale == 1 && feq(c.drawPrio, 0.0f) && c.flag50 == 0,
          "bit 18 alone does not trip 0x8030000");
    Check(g.r_flags == 0x40000u, "rendPdb: the flags after the 21/20/19 clears");
  }

  // ── The ×0.25 skip: convUse16 = 1 and status354 != 1 ─────────────────────
  {
    resetAll();
    g_convUse16 = true;
    g_status354 = 0;
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1; o.objectId = 1;
    o.flags = 0x40000u;
    o.color[0] = 100.0f; o.color[1] = 200.0f; o.color[2] = 300.0f; o.color[3] = 400.0f;
    rendObj(o);
    Check(feq(o.color[0], 100.0f) && feq(o.color[1], 200.0f) && feq(o.color[2], 300.0f),
          "×0.25 skipped (convUse16 = 1, status354 = 0)");
  }

  // ── The ×0.25 apply: convUse16 = 1 and status354 == 1 ────────────────────
  {
    resetAll();
    g_convUse16 = true;
    g_status354 = 1;
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1; o.objectId = 1;
    o.flags = 0x40000u;
    o.color[0] = 100.0f; o.color[1] = 200.0f; o.color[2] = 300.0f; o.color[3] = 400.0f;
    rendObj(o);
    Check(feq(o.color[0], 25.0f) && feq(o.color[1], 50.0f) && feq(o.color[2], 75.0f),
          "×0.25 applied (status354 = 1)");
  }

  // ── WinSetDBBaseColor specular (bit 23) + the 0x8030000 gate ─────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1; o.objectId = 1;
    o.flags = 0x8000000u;
    o.color[0] = 100.0f; o.color[1] = 200.0f; o.color[2] = 300.0f; o.color[3] = 64.0f;
    rendObj(o);
    const float spec = 64.0f * 0.0078125f;  // 0.5
    Check(g.baseColorCalls == 1 && feq(g.baseR, spec * 100.0f) &&
          feq(g.baseG, spec * 200.0f) && feq(g.baseB, spec * 300.0f),
          "WinSetDBBase specular = colour × (c3 × 1/128)");
    const DALObjectCommand& c = objectCommandList().back();
    Check(c.useScale == 0 && feq(c.drawPrio, -1.0f) && c.flag50 == 1,
          "0x8030000 set -> useScale 0 / drawPrio -1 / flag50 1");
  }

  // ── WinSetSpecularS (bit 17) + the WinSetDBBase specular gate ────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1; o.objectId = 1;
    o.flags = 0x20000u;
    o.uvOffset[0] = 0.25f; o.uvOffset[1] = 0.5f;
    o.color[0] = 10.0f; o.color[1] = 20.0f; o.color[2] = 30.0f; o.color[3] = 64.0f;
    rendObj(o);
    Check(g.specCalls == 1 && feq(g.spec, 0.25f),
          "WinSetSpecularS (bit 17) = +0x110");
    const float spec = 64.0f * 0.0078125f;
    Check(feq(g.baseR, spec * 10.0f) && feq(g.baseG, spec * 20.0f) &&
          feq(g.baseB, spec * 30.0f),
          "WinSetDBBase specular via bit 17 (0x8020000)");
  }

  // ── The UV gate (bit 16) + the 0x8030000 gate ────────────────────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 1; o.objectId = 1;
    o.flags = 0x10000u;
    o.uvOffset[0] = 0.125f; o.uvOffset[1] = 0.375f;
    rendObj(o);
    const DALObjectCommand& c = objectCommandList().back();
    Check(feq(c.uvOffsetX, 0.125f) && feq(c.uvOffsetY, 0.375f),
          "uv set (bit 16) = +0x110/+0x114");
    Check(c.useScale == 0 && feq(c.drawPrio, -1.0f) && c.flag50 == 1,
          "bit 16 trips 0x8030000");
  }

  // ── subHandle != 0, objectId == 0 -> the cull defaults, a render command ─
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 0x77;
    o.objectId = 0;
    o.light = 0.9f;
    o.modeIndex = 9;
    rendObj(o);
    Check(objectCommandCount() == 1, "command emitted (subHandle != 0)");
    const DALObjectCommand& c = objectCommandList().back();
    Check(c.objectId == 0 && c.light == 0.0f && c.modeIndex == 3,
          "objectId 0 -> light 0 / modeIndex 3 (the object's are ignored)");
    Check(c.visible == 1, "still a render command");
  }

  // ── subHandle == 0, objectId != 0 -> the object's light/mode ─────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.subHandle = 0;
    o.objectId = 0xDEF;
    o.light = 0.25f;
    o.modeIndex = 7;
    rendObj(o);
    Check(objectCommandCount() == 1, "command emitted (objectId != 0)");
    const DALObjectCommand& c = objectCommandList().back();
    Check(c.objectId == 0xDEF && c.light == 0.25f && c.modeIndex == 7,
          "objectId != 0 -> the object's light/mode");
    Check(c.subObjPtr == tok(1), "subObjPtr = the slot token (even with subHandle 0)");
    Check(c.visible == 1, "render command");
  }

  // ── subHandle == 0, objectId == 0 -> no command, rendPdb only ────────────
  {
    resetAll();
    TrainObjCtl& o = baseObj();
    setIdentityWorld(o, 0, 0, 0);
    o.color[3] = 8.0f;
    rendObj(o);
    Check(objectCommandCount() == 0, "no command (no sub, no object id)");
    Check(g.rendCalls == 1, "but rendPdb is called");
    Check(feq(g.r_c3, 8.0f), "rendPdb: the raw colour3");
  }

  // ── entryRilTrain (0x1b5774) ─────────────────────────────────────────────
  BindQueueTrainModelTime(&qmtWay);
  BindSetTrainWayno(&setWno);
  BindSetTrainAttr(&setAttr);
  BindEntryGetTrainSys(&entryTs);
  {
    resetAll();
    qmt_calls = qmt_ret = 0; setWnoCalls = attrCalls = 0;
    for (int i = 0; i < 3; ++i) riltrainInstances()[i] = RilTrain{};
    // A DISTINCT route triple — locks the r12/lr reload for route[2]
    // (0x1b5826/0x1b582a re-read [r5,#0x10]/[#0x14] before the +0x68/+0x6c
    // stores; route[2] is NOT a copy of route[0]).
    const dgf::RoutePosition rp[3] = {{0x111u, 1.5f}, {0x222u, 2.5f}, {0x333u, 3.5f}};
    qmt_ret = 1;
    // moveF[4] = __on (bound); [2] = NULL.
    RilTrainFn onFn = +[](RilTrain*) {};
    moveFTable()[4] = onFn;
    moveFTable()[2] = nullptr;
    const uint32_t tsToken =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(entryTs(1)));
    RilTrain* rt = entryRilTrain(7, 9, rp, 5, 42, 4, 11.0f, 216.0f, 3, 4, 0x55, 0x66);
    Check(rt == &riltrainInstances()[1], "entry: slot 1 -> the instance");
    Check(qmt_calls == 1, "queueTrainModelTime called once");
    Check(qmt_way == 7 && qmt_entry == 9, "queueTrainModelTime(waylineId, entryId)");
    Check(qmt_tid == 42, "trainId 42 forwarded (nonzero not rewritten)");
    Check(qmt_a11 == 0x55 && qmt_a12 == 0x66, "params 11/12 forwarded");
    Check(rt->index == 1, "index = slot");
    Check(rt->negTrainId == -42, "negTrainId = -trainId");
    Check(rt->trainType == 5, "trainType -> +0x70");
    Check(rt->runState == 1, "runState = 1");
    Check(rt->pendingState == 0, "pendingState = 0");
    Check(rt->speed == 0.0f, "speed zeroed");
    Check(rt->cumDist == 0.0f && rt->accelPhase == 0.0f, "cumDist/accelPhase zeroed");
    Check(rt->frontX == 0.0f && rt->frontY == 0.0f && rt->frontZ == 0.0f,
          "front vector zeroed");
    Check(rt->posParamA == 11.0f, "posParamA = param_7 raw");
    const float scaled = 216.0f * entryPosBScale();
    Check(rt->posParamB == scaled, "posParamB = param_8 * 0x3b97b425");
    Check(entryPosBScale() == 0.004629629198461771f, "the literal-pool bit pattern");
    Check(rt->trainSysPtr == tsToken, "trainSysPtr = getTrainSys(slot) token");
    Check(rt->route0RouteID == 0x111u && rt->route0Dist == 1.5f, "route[0]");
    Check(rt->route1RouteID == 0x222u && rt->route1Dist == 2.5f, "route[1]");
    Check(rt->route2RouteID == 0x333u && rt->route2Dist == 3.5f,
          "route[2] distinct from route[0] (the r12/lr reload)");
    Check(rt->moveMode == 4, "moveMode -> +0x08");
    Check(rt->moveFunc == static_cast<uint32_t>(reinterpret_cast<uintptr_t>(onFn)),
          "moveFunc = moveF[moveMode] token");
    Check(setWnoCalls == 1 && wno_slot == 1 && wno_a == 3 && wno_b == 4,
          "setTrainWayno(slot, param_9, param_10)");
    Check(attrCalls == 1 && attr_slot == 1 && attr_mask == 0x20000000u,
          "setTrainAttr(slot, 0x20000000)");
  }
  {
    // trainId == 0 -> -1 before the allocator call (it eq / mov.eq.w).
    resetAll();
    qmt_calls = 0; qmt_ret = 2; setWnoCalls = attrCalls = 0;
    for (int i = 0; i < 3; ++i) riltrainInstances()[i] = RilTrain{};
    const dgf::RoutePosition rp[3] = {{1u, 1.f}, {2u, 2.f}, {3u, 3.f}};
    moveFTable()[2] = nullptr;
    RilTrain* rt = entryRilTrain(0, 0, rp, 1, 0, 2, 0.f, 0.f, 0, 0, 0, 0);
    Check(qmt_tid == -1, "trainId 0 -> -1 (the it-eq rewrite)");
    Check(rt == &riltrainInstances()[2], "slot 2 instance");
    Check(rt->negTrainId == 1, "negTrainId = -(-1) = 1");
    Check(rt->moveMode == 2 && rt->moveFunc == 0, "moveF[2] = NULL -> moveFunc 0");
    Check(setWnoCalls == 1 && attrCalls == 1, "wayno/attr still called");
  }
  {
    // slot < 0 -> nullptr, no stores, no hooks.
    resetAll();
    qmt_calls = 0; qmt_ret = -3; setWnoCalls = attrCalls = 0;
    const dgf::RoutePosition rp[3] = {};
    RilTrain* rt = entryRilTrain(1, 2, rp, 3, 4, 0, 0.f, 0.f, 0, 0, 0, 0);
    Check(rt == nullptr, "negative slot -> nullptr");
    Check(setWnoCalls == 0 && attrCalls == 0, "no hooks on the fail path");
  }
  {
    // Unbound allocator -> treated as slot -1 (nullptr).
    resetAll();
    setWnoCalls = attrCalls = 0;
    BindQueueTrainModelTime(nullptr);
    const dgf::RoutePosition rp[3] = {};
    Check(entryRilTrain(1, 2, rp, 3, 4, 0, 0.f, 0.f, 0, 0, 0, 0) == nullptr,
          "unbound allocator -> nullptr");
    BindQueueTrainModelTime(&qmtWay);
  }
  std::printf("gfx_train_rendobj_test: %d checks, %d failures\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
