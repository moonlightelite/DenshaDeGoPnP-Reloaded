// station_trainlen_test.cpp - the STATION train length (trainLen 0x6ec178), pinned to the ORIGINAL's registers.
//
// setGameData 0x1a0cd0 stores getTrainLen_direct 0x1c06b8's total (the sum of 2 * trainmdl +0x20 over the cars of the train form) in trainStatus+0xc and calls
// setStationTrainLen(it); checkEventFunc 0x1bb3f4 puts the tail scan at _RunPos - trainLen * _RunDir. The original's registers of the natural-drive census captures
// (tools/lane/orig_nat_census.sh stations.json: the 0x48 bytes at 0x6ec138, the float at +0x40 = 0x6ec178 read at the run start):
//   Yamanote 01 / 02 / 06  220.0   Tokaido 44  140.0   Osaka 32  160.0   Chuo 13  200.0
// The port's camera code has its OWN static of the same name (0x6d5de8, clearCameraLib zeroes it): the two were one field, which setGameData filled with
// 1101004800 (the float 20.0's bits converted as an int) and clearCameraLib zeroed after the first station walk.
#include <cstdio>

#include "assets/train_model.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/stage_data.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } else std::printf("PASS %s\n", msg); } while (0)

static GameState gs;

static float formationLength(int diagram) {
    const OriginalTrainFormation form = originalTrainFormation(diagramLineId(diagram), diagramLineOrdinal(diagram));
    float len = 0.0f;
    for (size_t c = 0; c < form.carCount; ++c) len = len + originalTrainCarPitchMeters(form.carModelIds[c]);
    return len;
}

int main() {
    // the formation sums against the original's register values of the census captures
    CHECK(formationLength(1) == 220.0f, "Yamanote 01: 220.0 m (the original's trainLen register)");
    CHECK(formationLength(2) == 220.0f, "Yamanote 02: 220.0 m");
    CHECK(formationLength(6) == 220.0f, "Yamanote 06: 220.0 m");
    CHECK(formationLength(44) == 140.0f, "Tokaido 44: 140.0 m");
    CHECK(formationLength(32) == 160.0f, "Osaka 32: 160.0 m");
    CHECK(formationLength(13) == 200.0f, "Chuo 13: 200.0 m");

    // setStationTrainLen writes a float (no truncation, no int conversion of the bit pattern) and clearCameraLib leaves it alone
    nativeGameSession() = &gs;
    gs.stationTrainLen = 0.0f;
    CHECK(setStationTrainLen(-1.0f) == 0.0f, "the query (a negative argument) returns the length without setting it");
    CHECK(setStationTrainLen(220.0f) == 220.0f && gs.stationTrainLen == 220.0f, "setStationTrainLen(220) stores 220.0");
    CHECK(setStationTrainLen(20.5f) == 20.5f, "the length is a float (20.5 m is kept)");
    setStationTrainLen(220.0f);
    gs.trainLen = 5;
    clearCameraLib();
    CHECK(gs.trainLen == 0, "clearCameraLib zeroes the camera's trainLen (0x6d5de8)");
    CHECK(gs.stationTrainLen == 220.0f && setStationTrainLen(-1.0f) == 220.0f, "clearCameraLib leaves the station train length (0x6ec178) alone");
    CHECK(getRunPos_back() == gs.runPos - 220.0f * gs.train.runDir, "getRunPos_back 0x1bb239 = _RunPos - trainLen * _RunDir");
    nativeGameSession() = nullptr;
    std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
