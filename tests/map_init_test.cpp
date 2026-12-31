// Locks the MapInit (0x1ed219) port against the disassembly
// (local/research/dumps/disasm_MapInit.txt, 373 Thumb instructions).
// Covers the one-shot map/render global reset:
// - prologue: getStationStatus() -> st (held for the tail).
// - the 103-store zero-init block over three global regions, in exact
//   assembly order: the 0x6f0418..0x6f05a8 map/render block (101 words,
//   103 stores counting the two 0x6d5xxx view stores separately), the
//   0x6c7c88/0x6c7c8c core-time pair, and the 0x6d55dc/0x6d56f0/0x6d5744
//   view trio. oldViewType gets 0xffffffff (not 0); wallRendFlag is a
//   byte store. The untouched words (0x6f04bc RailTableMax, 0x6f0524 and
//   0x6f0528 Assemble*) must keep their sentinel.
// - epilogue: WgpEntry(-1,1,6) -> WgpAddr/HwgpMain; WgpGetWin0 called
//   THREE times (never cached) around three Assign44 calls (+0xb0,
//   +0x70, +0x30 on the win's matrix block, all with the same src word
//   loaded once from the 0x7337a4 slot); DALScreenAdd of a 6-word command
//   (cmd[0] = [HwgpMain+0x08][0] + 0x334 via RAW loads, cmd[5] = 3, words
//   1..4 zero); WgpEntry(-1,0,7) -> WgpHmAddr/HwgpHuman;
//   WinSetClearType(winHuman, 0); WinOpen(5) -> HwinFar;
//   WinSetClearType(HwinFar, 0); InitMainGame; trRilSetRendWindow with
//   HwgpMain/HwgpHuman READ AGAIN from the mirror (so a seam side effect
//   on them is picked up); BgInitWork; DenEnableSend; initGameData(st[0]);
//   setGameData(st[2]); getRendPow(1, 0.65f); GetStageDir;
//   GetLineDir(LineName READ AGAIN, stageDir) -> RunDir store;
//   getCurProc() == 2 ? startDemo(-1) : CdSyncRead().
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "graphics/map_init.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── fixtures ────────────────────────────────────────────────────────────────
static MapRenderGlobals  rg;
static MapCoreTimes      ct;
static MapViewGlobals    vg;
static MapInitStationStatus station = {0x1111, 0x2222, 0x3333};

static HWinMatBlock matMain;
static HWin  winMain, winHuman, winFar;
static HWinGroup grpMain, grpHuman;
static void* winsMain[1];
static void* winsHuman[1];
static WgpSlot slot1, slot2;
static float  srcMatrix[16];
static void*  matrixSrcHolder = nullptr;   // the 0x7337a4 mirror
static WgpSlot* wgpAddrSlot   = nullptr;   // the 0x6d8af4 mirror
static WgpSlot* wgpHmAddrSlot = nullptr;   // the 0x6d8af8 mirror
static uintptr_t capturedCmd[6] = {0, 0, 0, 0, 0, 0};

static std::vector<std::string> calls;
static int  curProcRet = 3;       // getCurProc return (branch select)
static bool initMainMutates = false;  // run-3 re-read lock

// ── recording seams ─────────────────────────────────────────────────────────
static MapInitStationStatus* fx_getStationStatus() {
  calls.push_back("getStationStatus");
  return &station;
}
static WgpSlot* fx_wgpEntry(int idx, int kind, int count) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "WgpEntry %d %d %d", idx, kind, count);
  calls.push_back(buf);
  return kind == 1 ? &slot1 : &slot2;
}
static void* fx_wgpGetWin0(const HWinGroup* g) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "WgpGetWin0 %p", (const void*)g);
  calls.push_back(buf);
  if (g == &grpMain) return &winMain;
  if (g == &grpHuman) return &winHuman;
  return nullptr;
}
static void fx_assign44(void* dest, const void* src) {
  char buf[96];
  std::snprintf(buf, sizeof(buf), "Assign44 %p %p", dest, src);
  calls.push_back(buf);
  std::memcpy(dest, src, 16 * sizeof(float));  // 64-byte ALMatrix44
}
static void fx_dalScreenAdd(const void* cmd) {
  const uintptr_t* c = static_cast<const uintptr_t*>(cmd);
  for (int i = 0; i < 6; i++) capturedCmd[i] = c[i];
  calls.push_back("DALScreenAdd <cmd>");
}
static void fx_winSetClearType(void* w, int t) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "WinSetClearType %p %d", w, t);
  calls.push_back(buf);
}
static void* fx_winOpen(int id) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "WinOpen %d", id);
  calls.push_back(buf);
  return &winFar;
}
static void fx_initMainGame() {
  calls.push_back("InitMainGame");
  if (initMainMutates) {  // seam side effect the mirror re-reads must catch
    rg.hwgpMain = &station;
    rg.lineName = 0x55;
  }
}
static void fx_trRilSetRendWindow(void* g) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "trRilSetRendWindow %p", g);
  calls.push_back(buf);
}
static void fx_bgInitWork() { calls.push_back("BgInitWork"); }
static void fx_denEnableSend() { calls.push_back("DenEnableSend"); }
static void fx_initGameData(int v) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "initGameData 0x%x", (unsigned)v);
  calls.push_back(buf);
}
static void fx_setGameData(int v) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "setGameData 0x%x", (unsigned)v);
  calls.push_back(buf);
}
static float fx_getRendPow(int p, float f) {
  union { float f; uint32_t u; } b;
  b.f = f;
  char buf[40];
  std::snprintf(buf, sizeof(buf), "getRendPow %d 0x%08x", p, b.u);
  calls.push_back(buf);
  return 0.75f;
}
static int fx_getStageDir() {
  calls.push_back("GetStageDir");
  return 7;
}
static int fx_getLineDir(int ln, int sd) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "GetLineDir %d %d", ln, sd);
  calls.push_back(buf);
  return 0x2a;
}
static int fx_getCurProc() {
  calls.push_back("getCurProc");
  return curProcRet;
}
static void fx_cdSyncRead() { calls.push_back("CdSyncRead"); }
static void fx_startDemo(int v) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "startDemo %d", v);
  calls.push_back(buf);
}

// ── setup ───────────────────────────────────────────────────────────────────
static void resetAll() {
  std::memset(&rg, 0xAB, sizeof(rg));  // sentinel: any word MapInit writes
  std::memset(&ct, 0xAB, sizeof(ct));  // must become 0 (or 0xffffffff).
  std::memset(&vg, 0xAB, sizeof(vg));
  calls.clear();
  for (int i = 0; i < 6; i++) capturedCmd[i] = 0;
  std::memset(&matMain, 0, sizeof(matMain));
  for (int i = 0; i < 16; i++) srcMatrix[i] = (float)(i + 1) * 1.5f;

  using namespace mapinit_detail;
  g_renderGlobals = &rg;
  g_coreTimes = &ct;
  g_viewGlobals = &vg;
  g_wgpAddrSlot = &wgpAddrSlot;
  g_wgpHmAddrSlot = &wgpHmAddrSlot;
  g_matrixSrcSlot = &matrixSrcHolder;
  wgpAddrSlot = nullptr;
  wgpHmAddrSlot = nullptr;
  matrixSrcHolder = srcMatrix;

  bindGetStationStatus(fx_getStationStatus);
  bindWgpEntry(fx_wgpEntry);
  bindWgpGetWin0(fx_wgpGetWin0);
  bindAssign44(fx_assign44);
  bindDalScreenAdd(fx_dalScreenAdd);
  bindWinSetClearType(fx_winSetClearType);
  bindWinOpen(fx_winOpen);
  bindInitMainGame(fx_initMainGame);
  bindTrRilSetRendWindow(fx_trRilSetRendWindow);
  bindBgInitWork(fx_bgInitWork);
  bindDenEnableSend(fx_denEnableSend);
  bindInitGameData(fx_initGameData);
  bindSetGameData(fx_setGameData);
  bindGetRendPow(fx_getRendPow);
  bindGetStageDir(fx_getStageDir);
  bindGetLineDir(fx_getLineDir);
  bindGetCurProc(fx_getCurProc);
  bindCdSyncRead(fx_cdSyncRead);
  bindStartDemo(fx_startDemo);

  winsMain[0] = &winMain;
  winsHuman[0] = &winHuman;
  std::memset(&grpMain, 0, sizeof(grpMain));
  std::memset(&grpHuman, 0, sizeof(grpHuman));
  grpMain.winArray = winsMain;
  grpHuman.winArray = winsHuman;
  std::memset(&winMain, 0, sizeof(winMain));
  std::memset(&winHuman, 0, sizeof(winHuman));
  std::memset(&winFar, 0, sizeof(winFar));
  winMain.matBlock = &matMain;
  winHuman.matBlock = nullptr;  // never dereferenced by MapInit
  slot1.group = &grpMain;
  slot1.kind = 1;
  slot2.group = &grpHuman;
  slot2.kind = 0;
}

static std::string P(const void* p) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%p", p);
  return buf;
}

// The full 26-call epilogue+prologue sequence (run 3 mutates two entries).
static std::vector<std::string> expected(bool mutate) {
  union { float f; uint32_t u; } rb;
  rb.f = 0.65f;
  std::vector<std::string> e;
  e.push_back("getStationStatus");
  e.push_back("WgpEntry -1 1 6");
  e.push_back("WgpGetWin0 " + P(&grpMain));
  e.push_back("Assign44 " + P(&matMain.matB0[0]) + " " + P(srcMatrix));
  e.push_back("WgpGetWin0 " + P(&grpMain));
  e.push_back("Assign44 " + P(&matMain.mat70[0]) + " " + P(srcMatrix));
  e.push_back("WgpGetWin0 " + P(&grpMain));
  e.push_back("Assign44 " + P(&matMain.mat30[0]) + " " + P(srcMatrix));
  e.push_back("DALScreenAdd <cmd>");
  e.push_back("WgpEntry -1 0 7");
  e.push_back("WgpGetWin0 " + P(&grpHuman));
  e.push_back("WinSetClearType " + P(&winHuman) + " 0");
  e.push_back("WinOpen 5");
  e.push_back("WinSetClearType " + P(&winFar) + " 0");
  e.push_back("InitMainGame");
  e.push_back("trRilSetRendWindow " +
              P(mutate ? (const void*)&station : (const void*)&grpMain));
  e.push_back("trRilSetRendWindow " + P(&grpHuman));
  e.push_back("BgInitWork");
  e.push_back("DenEnableSend");
  e.push_back("initGameData 0x1111");
  e.push_back("setGameData 0x3333");
  {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "getRendPow 1 0x%08x", rb.u);
    e.push_back(buf);
  }
  e.push_back("GetStageDir");
  e.push_back("GetLineDir " + std::to_string(mutate ? 0x55 : 0) + " 7");
  e.push_back("getCurProc");
  e.push_back(curProcRet == 2 ? "startDemo -1" : "CdSyncRead");
  return e;
}

static void checkSequence(const char* label) {
  std::vector<std::string> e = expected(initMainMutates);
  CHECK(calls.size() == e.size(), label);
  for (size_t i = 0; i < calls.size() && i < e.size(); i++) {
    if (calls[i] != e[i]) {
      std::printf("  seq[%zu] got  %s\n  seq[%zu] want %s\n", i, calls[i].c_str(),
                  i, e[i].c_str());
      ++failures;
      return;
    }
  }
}

int main() {
  // ── run 1: full sequence + full post-state (getCurProc != 2) ─────────
  {
    resetAll();
    initMainMutates = false;
    curProcRet = 3;
    impl_MapInit();

    checkSequence("run1 call sequence");

    // The WgpAddr/WgpHmAddr slot mirrors.
    CHECK(wgpAddrSlot == &slot1, "run1 WgpAddr = p1");
    CHECK(wgpHmAddrSlot == &slot2, "run1 WgpHmAddr = p2");

    // Window globals (the epilogue re-writes after the zero-init).
    CHECK(rg.hwgpMain == &grpMain, "run1 HwgpMain = p1[0]");
    CHECK(rg.hwgpHuman == &grpHuman, "run1 HwgpHuman = p2[0]");
    CHECK(rg.hwinFar == &winFar, "run1 HwinFar = WinOpen(5)");
    CHECK(rg.runDir == 0x2a, "run1 RunDir = GetLineDir result");

    // The 103-store zero-init block — every touched global.
    CHECK((int32_t)rg.systemTime == 0, "systemTime");
    CHECK(rg.wallRendFlag == 0, "wallRendFlag (byte)");
    CHECK((int32_t)rg.idistCm == 0, "idistCm");
    CHECK((int32_t)rg.idistM == 0, "idistM");
    CHECK((int32_t)rg.startRoute == 0, "startRoute");
    CHECK((int32_t)rg.mapBank == 0, "mapBank");
    CHECK((int32_t)rg.mapArea == 0, "mapArea");
    for (int i = 0; i < 6; i++)
      CHECK((int32_t)rg.runRoutePos[i] == 0, "runRoutePos");
    CHECK((int32_t)rg.lineName == 0, "lineName");
    CHECK((int32_t)rg.runMove == 0, "runMove");
    CHECK((int32_t)rg.runDist == 0, "runDist");
    CHECK((int32_t)rg.mainRailTagId == 0, "mainRailTagId");
    CHECK((int32_t)rg.nowRouteId == 0, "nowRouteId");
    for (int i = 0; i < 12; i++)
      CHECK(rg.baseLw[i] == 0.0f, "baseLw");
    CHECK((int32_t)rg.okiCheckNumber == 0, "okiCheckNumber");
    CHECK((int32_t)rg.okiRendNumber == 0, "okiRendNumber");
    CHECK((int32_t)rg.railStart == 0, "railStart");
    CHECK((int32_t)rg.okiPtrTableMax == 0, "okiPtrTableMax");
    CHECK((int32_t)rg.okiTableMax == 0, "okiTableMax");
    CHECK((int32_t)rg.sightPtrTableMax2 == 0, "sightPtrTableMax2");
    CHECK((int32_t)rg.sightTableMax2 == 0, "sightTableMax2");
    CHECK((int32_t)rg.sightPtrTableMax == 0, "sightPtrTableMax");
    CHECK((int32_t)rg.sightTableMax == 0, "sightTableMax");
    CHECK((int32_t)rg.subRailTableMax == 0, "subRailTableMax");
    CHECK((int32_t)rg.routeTableMax == 0, "routeTableMax");
    CHECK(rg.okiPtrTable == 0, "okiPtrTable");
    CHECK(rg.okiTable == 0, "okiTable");
    CHECK(rg.sightPtrTable2 == 0, "sightPtrTable2");
    CHECK(rg.sightTable2 == 0, "sightTable2");
    CHECK(rg.sightPtrTable == 0, "sightPtrTable");
    CHECK(rg.sightTable == 0, "sightTable");
    CHECK(rg.subRailTable == 0, "subRailTable");
    CHECK(rg.railTable == 0, "railTable");
    CHECK(rg.routeTable == 0, "routeTable");
    CHECK(rg.sectionTexWork == 0, "sectionTexWork");
    CHECK(rg.sectionModelWork8 == 0, "sectionModelWork8");
    CHECK(rg.sectionModelWork0 == 0, "sectionModelWork0");
    CHECK(rg.sectionModelWork4 == 0, "sectionModelWork4");
    CHECK(rg.mapWork0 == 0, "mapWork0");
    CHECK(rg.mapWork4 == 0, "mapWork4");
    CHECK((int32_t)rg.modelWork == 0, "modelWork");
    CHECK((int32_t)rg.textureWork == 0, "textureWork");
    CHECK((int32_t)rg.mapTrigMdlRinkData == 0, "mapTrigMdlRinkData");
    CHECK((int32_t)rg.mapAnimTexDatTag == 0, "mapAnimTexDatTag");
    CHECK((int32_t)rg.mapAnimModDatTag == 0, "mapAnimModDatTag");
    CHECK((int32_t)rg.mapAnimTexDatHead == 0, "mapAnimTexDatHead");
    CHECK((int32_t)rg.mapAnimModDatHead == 0, "mapAnimModDatHead");
    CHECK((int32_t)rg.commonTexDatTag == 0, "commonTexDatTag");
    CHECK((int32_t)rg.commonTexDatHead == 0, "commonTexDatHead");
    CHECK((int32_t)rg.eventTable == 0, "eventTable");
    CHECK((int32_t)rg.sectionModelTable0 == 0, "sectionModelTable0");
    CHECK((int32_t)rg.sectionModelTable4 == 0, "sectionModelTable4");
    CHECK((int32_t)rg.okiModelTable == 0, "okiModelTable");
    CHECK((int32_t)rg.wallModelTable == 0, "wallModelTable");
    CHECK((int32_t)rg.railModelTable == 0, "railModelTable");
    CHECK((int32_t)rg.wallModelTableMax == 0, "wallModelTableMax");
    CHECK((int32_t)rg.okiModelTableMax == 0, "okiModelTableMax");
    CHECK((int32_t)rg.railModelTableMax == 0, "railModelTableMax");
    CHECK((int32_t)rg.textureMax == 0, "textureMax");
    CHECK((int32_t)rg.commonModelMax == 0, "commonModelMax");
    CHECK((int32_t)rg.okiModelMax == 0, "okiModelMax");
    CHECK((int32_t)rg.wallModelMax == 0, "wallModelMax");
    CHECK((int32_t)rg.railModelMax == 0, "railModelMax");
    CHECK((int32_t)rg.sectionTextureDatTag == 0, "sectionTextureDatTag");
    CHECK((int32_t)rg.sectionTextureDatHead == 0, "sectionTextureDatHead");
    CHECK((int32_t)rg.textureDatTag == 0, "textureDatTag");
    CHECK((int32_t)rg.textureDatHead == 0, "textureDatHead");
    CHECK((int32_t)rg.refModelDatTag == 0, "refModelDatTag");
    CHECK((int32_t)rg.refModelDatHead == 0, "refModelDatHead");
    CHECK((int32_t)rg.okiModelDatTag == 0, "okiModelDatTag");
    CHECK((int32_t)rg.okiModelDatHead == 0, "okiModelDatHead");
    CHECK((int32_t)rg.commonModelDatTag == 0, "commonModelDatTag");
    CHECK((int32_t)rg.commonModelDatHead == 0, "commonModelDatHead");
    CHECK((int32_t)rg.wallModelDatTag == 0, "wallModelDatTag");
    CHECK((int32_t)rg.wallModelDatHead == 0, "wallModelDatHead");
    CHECK((int32_t)rg.railModelDatTag == 0, "railModelDatTag");
    CHECK((int32_t)rg.railModelDatHead == 0, "railModelDatHead");
    CHECK((int32_t)rg.sysCount == 0, "sysCount");
    // Untouched words keep the 0xAB sentinel (MapInit never stores them).
    // Offsets are derived from the struct layout, not hardcoded: on 32-bit
    // the struct is address-exact (0x6f04bc = +0xa4, 0x6f0524 = +0x10c);
    // on 64-bit the 15-pointer block expands by +0x3c, moving the
    // Assemble* pad to +0x14c.
    const uint8_t* rgu = reinterpret_cast<const uint8_t*>(&rg);
    const size_t railTableMaxOff = offsetof(MapRenderGlobals, routeTableMax) - 4;
    const size_t assembleOff = offsetof(MapRenderGlobals, eventTable) - 8;
    CHECK(*(const int32_t*)(rgu + railTableMaxOff) == 0xabababab,
          "0x6f04bc (RailTableMax) untouched");
    CHECK(*(const int32_t*)(rgu + assembleOff) == 0xabababab,
          "0x6f0524 (Assemble*) untouched");
    CHECK(*(const int32_t*)(rgu + assembleOff + 4) == 0xabababab,
          "0x6f0528 (Assemble*) untouched");

    // Core-time pair + view trio (oldViewType = 0xffffffff, not 0).
    CHECK((int32_t)ct.drawTime == 0, "DrawTime");
    CHECK((int32_t)ct.coreTime == 0, "CoreTime");
    CHECK((int32_t)vg.viewType == 0, "ViewType");
    CHECK((int32_t)vg.viewRailTagId == 0, "ViewRailTagID");
    CHECK(vg.oldViewType == 0xffffffff, "OldViewType = 0xffffffff");

    // The matrix-reset block: all three ALMatrix44s overwritten with the src.
    for (int i = 0; i < 16; i++) {
      CHECK(matMain.mat30[i] == srcMatrix[i], "mat+0x30 == src");
      CHECK(matMain.mat70[i] == srcMatrix[i], "mat+0x70 == src");
      CHECK(matMain.matB0[i] == srcMatrix[i], "mat+0xb0 == src");
    }

    // The DALScreenAdd command: word[0] = first win + 0x334 (RAW load),
    // word[5] = 3, the rest zero.
    CHECK(capturedCmd[0] == reinterpret_cast<uintptr_t>(&winMain) + 0x334,
          "cmd[0] = winArray[0] + 0x334");
    CHECK(capturedCmd[5] == 3, "cmd[5] = 3");
    CHECK(capturedCmd[1] == 0 && capturedCmd[2] == 0 && capturedCmd[3] == 0 &&
              capturedCmd[4] == 0,
          "cmd[1..4] zero");

    // The station block was read, not written.
    CHECK(station.word0 == 0x1111 && station.word1 == 0x2222 &&
              station.word2 == 0x3333,
          "station untouched");
  }

  // ── run 2: getCurProc == 2 -> startDemo(-1), no CdSyncRead ───────────
  {
    resetAll();
    initMainMutates = false;
    curProcRet = 2;
    impl_MapInit();

    checkSequence("run2 call sequence");
    CHECK(calls.back() == "startDemo -1", "run2 tail startDemo(-1)");
    bool sawCd = false;
    for (const auto& c : calls)
      if (c == "CdSyncRead") sawCd = true;
    CHECK(!sawCd, "run2 no CdSyncRead");
    CHECK(rg.runDir == 0x2a, "run2 RunDir");
  }

  // ── run 3: the mirror RE-READS (seam side effects are picked up) ─────
  {
    resetAll();
    initMainMutates = true;  // InitMainGame sets hwgpMain=st, lineName=0x55
    curProcRet = 3;
    impl_MapInit();

    checkSequence("run3 call sequence");
    CHECK(rg.hwgpMain == &station, "run3 HwgpMain holds the mutation");
    CHECK(rg.runDir == 0x2a, "run3 RunDir");
  }

  std::printf(failures ? "map_init_test: %d FAIL\n" : "map_init_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
