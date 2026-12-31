// tests/put_wordmenu_msg_test.cpp - lock tests for impl_putWordMenuMsg
// (src/graphics/put_wordmenu_msg.h, 0x224988, 915 instructions).
//
// The message-box engine: a two-instance state machine (instance 0 at
// B=0x85dc, then instance 1 at B=0), dispatching on each instance's
// 7-state field (F_STATE). The tests lock the slot-callback calls
// (addr, type, mode), the state transitions, and the fade/close paths.
//
// Self-contained: header-only, only <cstdint>/<cstdio>/<cstring>/<vector>.
#include "graphics/put_wordmenu_msg.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf;

namespace wmsg = gfx::wmsg;

namespace {

int failures = 0;
void CHECK(bool c, const char* m) {
  if (!c) {
    std::printf("FAIL: %s\n", m);
    ++failures;
  }
}

struct SlotCall {
  uint32_t addr, type, mode;
};
std::vector<SlotCall> g_calls;
int g_menuSe = -1;

int32_t stubSlot(uint32_t addr, int32_t type, int32_t mode) {
  g_calls.push_back({addr, (uint32_t)type, (uint32_t)mode});
  return 0;
}
void stubMenuSe(int32_t v) {
  g_menuSe = v;
}
void stubDrawFPartsInit(void*) {}
int32_t stubCheckZenkaku(const char*) {
  return 0;
}
int32_t stubCheckUsableHankaku(const char*) {
  return 0;
}
void stubCancelKanji(void*) {}

void resetAll() {
  wmsg::resetHost();
  auto& h = wmsg::host();
  for (int i = 0; i < 2; ++i)
    for (int s = 0; s < 7; ++s)
      h.slotCb[i][s] = stubSlot;
  h.menuSe = stubMenuSe;
  h.drawFPartsInit = stubDrawFPartsInit;
  h.checkZenkaku = stubCheckZenkaku;
  h.checkUsableHankaku = stubCheckUsableHankaku;
  h.cancelKanji = stubCancelKanji;
  g_calls.clear();
  g_menuSe = -1;
}

// Zero the arena and set instance `inst`'s F_STATE to `state`.
void setState(int inst, int state) {
  auto& h = wmsg::host();
  std::memset(h.arena, 0, sizeof(h.arena));
  const std::size_t B = (inst == 0) ? wmsg::kInst0Base : 0;
  wmsg::wr32(h.arena, B + wmsg::F_STATE, (uint32_t)state);
}

// Read an instance's F_STATE / F_STATE2.
uint32_t instState(int inst) {
  const std::size_t B = (inst == 0) ? wmsg::kInst0Base : 0;
  return wmsg::rd32(wmsg::host().arena, B + wmsg::F_STATE);
}
uint32_t instState2(int inst) {
  const std::size_t B = (inst == 0) ? wmsg::kInst0Base : 0;
  return wmsg::rd32(wmsg::host().arena, B + wmsg::F_STATE2);
}

}  // namespace

int main() {
  // 1. State 0 (idle): no slot calls, no state change (both instances).
  {
    resetAll();
    setState(0, 0);
    impl_putWordMenuMsg();
    CHECK(g_calls.empty(), "state0: no slot calls");
    CHECK(instState(0) == 0, "state0: instance 0 state unchanged");
    CHECK(instState(1) == 0, "state0: instance 1 state unchanged");
  }

  // 2. State 3 (instance 0): 6 slot calls (1,0;0,0;3,0;4,0;5,0;6,0),
  //    state2 incremented from 0 to 1 (8<1 false, no transition).
  {
    resetAll();
    setState(0, 3);
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 6, "state3: six slot calls");
    if (g_calls.size() == 6) {
      const uint32_t A0 = wmsg::ADDR0;
      CHECK(g_calls[0].addr == A0 && g_calls[0].type == 1 && g_calls[0].mode == 0,
            "state3: slot1(1,0)");
      CHECK(g_calls[1].addr == A0 && g_calls[1].type == 0 && g_calls[1].mode == 0,
            "state3: slot0(0,0)");
      CHECK(g_calls[2].addr == A0 && g_calls[2].type == 3 && g_calls[2].mode == 0,
            "state3: slot3(3,0)");
      CHECK(g_calls[3].addr == A0 && g_calls[3].type == 4 && g_calls[3].mode == 0,
            "state3: slot4(4,0)");
      CHECK(g_calls[4].addr == A0 && g_calls[4].type == 5 && g_calls[4].mode == 0,
            "state3: slot5(5,0)");
      CHECK(g_calls[5].addr == A0 && g_calls[5].type == 6 && g_calls[5].mode == 0,
            "state3: slot6(6,0)");
    }
    CHECK(instState2(0) == 1, "state3: state2 = 1");
  }

  // 3. State 4 (instance 0): 6 slot calls (2,5;0,0;3,0;4,0;5,0;6,0),
  //    state2 incremented from 0 to 1 (8<1 false, no transition).
  {
    resetAll();
    setState(0, 4);
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 6, "state4: six slot calls");
    if (g_calls.size() == 6) {
      const uint32_t A0 = wmsg::ADDR0;
      CHECK(g_calls[0].addr == A0 && g_calls[0].type == 2 && g_calls[0].mode == 5,
            "state4: slot2(2,5)");
      CHECK(g_calls[1].addr == A0 && g_calls[1].type == 0 && g_calls[1].mode == 0,
            "state4: slot0(0,0)");
    }
    CHECK(instState2(0) == 1, "state4: state2 = 1");
  }

  // 4. State 5 (instance 0): 2 slot calls (2,6;0,0), state2 incremented
  //    from 0 to 1 (0x20<1 false, no transition).
  {
    resetAll();
    setState(0, 5);
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 2, "state5: two slot calls");
    if (g_calls.size() == 2) {
      const uint32_t A0 = wmsg::ADDR0;
      CHECK(g_calls[0].addr == A0 && g_calls[0].type == 2 && g_calls[0].mode == 6,
            "state5: slot2(2,6)");
      CHECK(g_calls[1].addr == A0 && g_calls[1].type == 0 && g_calls[1].mode == 0,
            "state5: slot0(0,0)");
    }
    CHECK(instState2(0) == 1, "state5: state2 = 1");
  }

  // 5. State 5 with state2 = 0x20: 0x20 < 0x21 true -> setTrans(2),
  //    F_8680 set (F_8684==0 so F_8680=1), state2 reset to 1.
  {
    resetAll();
    setState(0, 5);
    auto& h = wmsg::host();
    wmsg::wr32(h.arena, wmsg::kInst0Base + wmsg::F_STATE2, 0x20);
    impl_putWordMenuMsg();
    CHECK(instState(0) == 2, "state5-overflow: state = 2");
    CHECK(instState2(0) == 1, "state5-overflow: state2 = 1");
    CHECK(wmsg::rd32(h.arena, wmsg::kInst0Base + wmsg::F_8680) == 1,
          "state5-overflow: F_8680 = 1");
  }

  // 6. State 6 (instance 0), state2 = 0: the fade path. F_STATE (fixed
  //    global W+0x74) = 0, so the kanji path is the else branch (no
  //    cancelKanji). fade.mode=1, fade.frm=1, state2=1, then fadeLoop:
  //    alpha=(int16)(1*-0x80+0x80)=0, frm=2 (>=2), so fade.mode=state2=1,
  //    fade.frm=1, setTrans(7) -> state=7 state2=0, then cleanupBb8:
  //    slot0(0,1), partsInit, cancelKanji, state=0 state2=0.
  {
    resetAll();
    setState(0, 6);
    auto& h = wmsg::host();
    impl_putWordMenuMsg();
    CHECK(h.fade.mode == 1, "state6: fade.mode = 1");
    CHECK(h.fade.frm == 1, "state6: fade.frm = 1");
    // After cleanupBb8: state = 0, state2 = 0.
    CHECK(instState(0) == 0, "state6: state = 0 after fadeLoop+cleanup");
    CHECK(instState2(0) == 0, "state6: state2 = 0 after fadeLoop+cleanup");
    // cleanupBb8 calls slot0(addr, 0, 1) (F_8600==0).
    CHECK(g_calls.size() == 1, "state6: one slot call (slot0(0,1))");
    if (!g_calls.empty()) {
      CHECK(g_calls[0].addr == wmsg::ADDR0 && g_calls[0].type == 0 &&
            g_calls[0].mode == 1,
            "state6: slot0(0,1)");
    }
  }

  // 7. State 7 (instance 0), state2 != 0: closeEba path. slot0(0,0)
  //    returns 0 (not 1), so no further action (state unchanged).
  {
    resetAll();
    setState(0, 7);
    wmsg::wr32(wmsg::host().arena, wmsg::kInst0Base + wmsg::F_STATE2, 1);
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 1, "state7: one slot call (slot0(0,0))");
    if (!g_calls.empty()) {
      CHECK(g_calls[0].addr == wmsg::ADDR0 && g_calls[0].type == 0 &&
            g_calls[0].mode == 0,
            "state7: slot0(0,0)");
    }
    CHECK(instState(0) == 7, "state7: state unchanged (slot0 returned 0)");
  }

  // 8. State 7 (instance 0), state2 == 0: cleanupBb8 path. slot0(0,1),
  //    partsInit, cancelKanji, state=0 state2=0.
  {
    resetAll();
    setState(0, 7);
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 1, "state7-cleanup: one slot call (slot0(0,1))");
    if (!g_calls.empty()) {
      CHECK(g_calls[0].addr == wmsg::ADDR0 && g_calls[0].type == 0 &&
            g_calls[0].mode == 1,
            "state7-cleanup: slot0(0,1)");
    }
    CHECK(instState(0) == 0, "state7-cleanup: state = 0");
    CHECK(instState2(0) == 0, "state7-cleanup: state2 = 0");
  }

  // 9. Instance 1 (B = 0) state 3: the second instance runs. Instance 0
  //    is state 0 (no calls), instance 1 is state 3 (6 calls at ADDR1).
  {
    resetAll();
    auto& h = wmsg::host();
    std::memset(h.arena, 0, sizeof(h.arena));
    wmsg::wr32(h.arena, 0 + wmsg::F_STATE, 3);  // instance 1, B = 0.
    impl_putWordMenuMsg();
    CHECK(g_calls.size() == 6, "inst1-state3: six slot calls");
    if (g_calls.size() == 6) {
      CHECK(g_calls[0].addr == wmsg::ADDR1 && g_calls[0].type == 1 &&
            g_calls[0].mode == 0,
            "inst1-state3: slot1(1,0) at ADDR1");
      CHECK(g_calls[5].addr == wmsg::ADDR1 && g_calls[5].type == 6 &&
            g_calls[5].mode == 0,
            "inst1-state3: slot6(6,0) at ADDR1");
    }
    CHECK(instState2(1) == 1, "inst1-state3: instance 1 state2 = 1");
  }

  std::printf("put_wordmenu_msg_test: %d failures\n", failures);
  return failures;
}
