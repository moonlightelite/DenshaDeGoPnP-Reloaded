// sig_bridge_test.cpp - the signal animation bridge (gamelogic/sig_bridge.h): SetSigAnimData 0x213b88, SetSigAnim 0x213c08, GetSigAnimNo 0x213c20
// and the variant selection of trRilRendOki's EMIT_B (model token + 8 * animNo). Fixtures are synthetic sigtrig tables; the variant counts are the
// ELF's GetSigAnimTbl records (assets/stage_sig_variants.h).
#include <cstdio>
#include <vector>

#include "gamelogic/sig_bridge.h"

using namespace dgf;
using namespace dgf::sigbridge;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

static SigTriggerEntry trig(int type, int route, float dist, int model, float x, float y, float z) {
    SigTriggerEntry e{};
    e.eventType = type; e.routeId = route; e.routeDistance = dist; e.modelId = model;
    e.triggerPosX = x; e.triggerPosY = y; e.triggerPosZ = z;
    return e;
}

int main() {
    // The Chuo records (sigtrig entries 5 and 6 of chuoa_d: kind 0x24 on route 2200 / 2202, model 21) plus a record with no model and the terminator.
    std::vector<SigTriggerEntry> t;
    t.push_back(trig(0x24, 2526, 112.424f, -1, 0.0f, 0.0f, 0.0f));
    t.push_back(trig(0x24, 2200, 17.473f, 21, 16222.540f, 4.0f, 1086.485f));
    t.push_back(trig(0x24, 2202, 12.542f, 21, 16227.036f, 4.0f, 1088.607f));
    t.push_back(trig(0x25, 2636, 15.431f, 25, 12902.211f, -3.5f, 719.650f));
    t.push_back(trig(-1, 0, 0.0f, 0, 0.0f, 0.0f, 0.0f));
    int slots[0x80];
    initSigAnimData(slots, &t);
    for (int i = 0; i < 0x80; ++i) if (slots[i] != 0) { CHECK(false, "InitSigAnimData clears the 64 slots"); break; }

    // SetSigAnimData: type, route and (int)(dist * 100) must all match; a slot above 63 is refused.
    CHECK(setSigAnimData(slots, 0, 0x24, 2200, 17.473f) == 1 && slots[0] == 2, "slot 0 <- the record of route 2200 / 17.473 (token = index + 1)");
    CHECK(setSigAnimData(slots, 1, 0x24, 2202, 12.5424f) == 1 && slots[2] == 3, "slot 1 <- route 2202; the distance compares as (int)(dist * 100)");
    CHECK(setSigAnimData(slots, 2, 0x25, 2200, 17.473f) == 0 && slots[4] == 0, "a type mismatch matches nothing");
    CHECK(setSigAnimData(slots, 2, 0x24, 2200, 17.49f) == 0, "a distance 1.7 cm off matches nothing");
    CHECK(setSigAnimData(slots, 64, 0x24, 2200, 17.473f) == 0, "slot 64 is out of range");
    CHECK(setSigAnimData(slots, 2, 0x24, 2526, 112.424f) == 1 && slots[4] == 1, "the model-less record still binds (its xyz is 0)");

    // SetSigAnim only writes a slot that holds a record.
    setSigAnim(slots, 0, 3);
    setSigAnim(slots, 5, 3);
    CHECK(slots[1] == 3 && slots[11] == 0, "SetSigAnim: slot 0 holds a record, slot 5 does not");

    // GetSigAnimNo: the stage list must hold the record's model; animNo 0 and an unmatched xyz give -1.
    const int16_t stage[] = {21, 25, 31, -1};
    CHECK(getSigAnimNo(slots, stage, 16222.540f, 4.0f, 1086.485f) == 3, "GetSigAnimNo: slot 0's head at its exact xyz returns animNo 3");
    CHECK(getSigAnimNo(slots, stage, 16222.541f, 4.0f, 1086.485f) == -1, "an xyz 1 mm off matches no slot");
    CHECK(getSigAnimNo(slots, stage, 16227.036f, 4.0f, 1088.607f) == -1, "animNo 0 (the base model) returns -1");
    const int16_t stageOther[] = {99, -1};
    CHECK(getSigAnimNo(slots, stageOther, 16222.540f, 4.0f, 1086.485f) == -1, "a model that is not in the stage list returns -1");
    CHECK(getSigAnimNo(slots, nullptr, 16222.540f, 4.0f, 1086.485f) == -1, "no stage table returns -1");
    setSigAnim(slots, 1, 2);
    CHECK(getSigAnimNo(slots, stage, 16227.036f, 4.0f, 1088.607f) == 2, "slot 1 set to 2 returns 2");

    // The trigger lookup of the pack stager.
    CHECK(hasTriggerAt(16222.540f, 4.0f, 1086.485f) && !hasTriggerAt(1.0f, 2.0f, 3.0f), "hasTriggerAt matches the exact xyz only");

    // Variant counts: Chuo (stage row 4 / 5) 21 -> 3, 25 -> 4, 31 -> 5; Osaka (6..9) 4394 -> 5; Tokaido (10..12) 11009 -> 3; a Yamanote row has none.
    CHECK(variantCount(4, 21) == 3 && variantCount(5, 25) == 4 && variantCount(4, 31) == 5 && variantCount(4, 22) == 0, "Chuo head variant counts");
    CHECK(variantCount(6, 4394) == 5 && variantCount(9, 4385) == 3, "Osaka head variant counts");
    CHECK(variantCount(10, 11009) == 3 && variantCount(12, 11006) == 5, "Tokaido head variant counts");
    CHECK(variantCount(0, 21) == 0 && variantCount(13, 21) == 0, "Yamanote and join rows have no signal heads");

    // The drawn variant: the base object for animNo -1 / 0, variant k for animNo k.
    CHECK(variantVisible(-1, -1) && variantVisible(-1, 0) && !variantVisible(-1, 3), "the base object is drawn for animNo -1 and 0");
    CHECK(variantVisible(3, 3) && !variantVisible(3, -1) && !variantVisible(2, 3), "variant 3 is drawn for animNo 3 only");

    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
