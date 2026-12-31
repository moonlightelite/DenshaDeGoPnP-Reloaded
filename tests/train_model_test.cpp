// train_model_test.cpp — regression for the original trm/trm2 resource shape.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/train_formation.h"
#include "assets/train_model.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            ++failures;                                                         \
            std::printf("[FAIL] %s\n", msg);                                  \
        } else {                                                                \
            std::printf("[PASS] %s\n", msg);                                  \
        }                                                                       \
    } while (0)

static std::string dataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* candidates[] = {"Data", "../dgtyp3zzzz.tar/Data",
                                "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* candidate : candidates) {
        std::ifstream probe(std::string(candidate) + "/cddata/trm/osa01_1.dat",
                            std::ios::binary);
        if (probe) return candidate;
    }
    return {};
}

int main() {
    const std::string dir = dataDir();
    CHECK(!dir.empty(), "trm data directory is reachable");
    if (dir.empty()) return failures == 0 ? 0 : 1;

    CHECK(std::string(originalTrainArchiveName(0, 0)) == "Yam15_1.aar",
          "Yamanote A00 selects its recovered Yam15_1 archive");
    CHECK(std::string(originalTrainArchiveName(0, 2)) == "Yam10_4.aar",
          "Yamanote A02 selects its recovered Yam10_4 archive");
    CHECK(std::string(originalTrainArchiveName(0, 4)) == "Yam15_2.aar",
          "Yamanote A04 selects its recovered Yam15_2 archive");
    CHECK(std::string(originalTrainArchiveName(0, 5)) == "Yam02_1.aar",
          "Yamanote A05 selects its recovered Yam02_1 archive");
    const auto yamFormation = originalYamanoteFormation(0);
    CHECK(yamFormation.formationId == 130 && yamFormation.carCount == 11,
          "Yamanote A00 preserves its authored 11-car formation");
    CHECK(yamFormation.carModelIds[0] == 180 &&
              yamFormation.carModelIds[yamFormation.carCount - 1] == 0x2bb,
          "Yamanote A00 preserves raw trainmdl IDs and alias tail");
    // The tables are the ELF's (train_tables.h): the A02/A03 formation 120 is trainform key 26 (0x56acc4) whose last cars are
    // 130, 131, 133 (slot 5 of Yam10_4) and the alias 647 (the old hand transcription had 128, 129, 135 there; the running
    // original's row dump agrees with the ELF: lane run tk1, TFORM key26).
    {
        const auto f120 = originalYamanoteFormation(2);
        static constexpr int kKey26[11] = {128, 130, 131, 132, 130, 131, 132, 130, 131, 133, 647};
        bool same = f120.formationId == 120 && f120.carCount == 11;
        for (size_t i = 0; same && i < 11; ++i) same = f120.carModelIds[i] == kKey26[i];
        CHECK(same, "Yamanote A02 formation 120 is the ELF trainform row key 26");
        const auto m133 = originalTrainModel(133);
        CHECK(m133.valid() && std::string(m133.archiveName) == "Yam10_4.aar" && m133.auxiliaryIndex == 5,
              "model 133 is slot 5 of Yam10_4 (trainmdl 0x57715c)");
        CHECK(originalTrainFormSign(120) == -1 && originalTrainFormSign(97) == -1 && originalTrainFormSign(93) == 1,
              "getTrainFormByID reports sign -1 for ids >= 0x5f");
        // Every car id of every trainform row resolves in trainmdl and names a shipped archive.
        int unresolved = 0;
        for (const TrainFormRow& row : kTrainForm) {
            for (int c = 0; c < row.carCount; ++c) {
                const auto ref = originalTrainModel(row.cars[c]);
                if (!ref.valid()) {
                    std::printf("  trainform key %d car %d (id %d) unresolved\n", row.key, c, row.cars[c]);
                    ++unresolved;
                }
            }
        }
        CHECK(unresolved == 0, "every trainform car id resolves to a trainmdl row and an archive");
        // Every trainform row (the formations the other trains spawn with) decodes as a formation of ONE archive with its own colour atlas and
        // alpha plane (queueTrainModelTime 0x1b3a64 loads that archive's TexD once per train); mixed-archive rows would break the single-atlas draw.
        {
            std::deque<std::pair<std::string, std::vector<uint8_t>>> cache;
            auto reader = [&](const std::string& name) -> const std::vector<uint8_t>* {
                for (auto& e : cache)
                    if (e.first == name) return e.second.empty() ? nullptr : &e.second;
                std::ifstream f(dir + "/" + name, std::ios::binary);
                std::vector<uint8_t> raw;
                if (f) {
                    raw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                    if (raw.size() > 4 && std::memcmp(raw.data(), "ALLZ", 4) == 0) {
                        try { raw = allzDecompress(raw.data(), raw.size()); } catch (...) { raw.clear(); }
                    }
                }
                cache.emplace_back(name, std::move(raw));
                return cache.back().second.empty() ? nullptr : &cache.back().second;
            };
            int failed = 0, mixed = 0, badLamps = 0, lampGroups = 0;
            for (const TrainFormRow& row : kTrainForm) {
                const OriginalTrainFormation f{row.key, row.cars, static_cast<size_t>(row.carCount)};
                std::set<std::string> archives;
                for (int c = 0; c < row.carCount; ++c) archives.insert(originalTrainModel(row.cars[c]).archiveName);
                if (archives.size() != 1) ++mixed;
                DecodedTrainFormation d;
                const bool ok = decodeTrainFormationAms(f, TrainModelVariant::Primary, reader, true, true, d);
                // The light-slot groups ride in the shared pool as ranges of their own (the other trains draw them at trans + scale * local).
                for (const auto& part : d.parts) {
                    for (const auto& lamp : part.lamps) {
                        const auto& r = lamp.range;
                        if (r.vertexFirst < 0 || r.vertexCount <= 0 || r.vertexFirst + r.vertexCount > static_cast<int>(d.xyz.size() / 3) ||
                            r.triangleFirst < 0 || r.triangleCount < 3 || r.triangleFirst + r.triangleCount > static_cast<int>(d.triangles.size()) ||
                            lamp.rear == lamp.bright) {
                            ++badLamps;
                            continue;
                        }
                        for (int t = r.triangleFirst; t < r.triangleFirst + r.triangleCount; ++t)
                            if (d.triangles[static_cast<size_t>(t)] < r.vertexFirst || d.triangles[static_cast<size_t>(t)] >= r.vertexFirst + r.vertexCount) {
                                ++badLamps;
                                break;
                            }
                        ++lampGroups;
                    }
                }
                if (!ok || d.cars != row.carCount || d.atlasW <= 0 || d.atlasRgb.size() != static_cast<size_t>(d.atlasW) * d.atlasH * 3 ||
                    d.atlasMask.size() != static_cast<size_t>(d.atlasW) * d.atlasH || d.parts.size() != static_cast<size_t>(row.carCount)) {
                    std::printf("  trainform key %d: formation decode failed (ok=%d cars=%d/%d atlas=%dx%d mask=%zu)\n", row.key, ok ? 1 : 0, d.cars,
                                row.carCount, d.atlasW, d.atlasH, d.atlasMask.size());
                    ++failed;
                }
            }
            CHECK(mixed == 0, "no trainform row mixes archives (one atlas per train)");
            CHECK(failed == 0, "all 93 trainform rows decode as formations with an atlas and alpha plane");
            std::printf("  light-slot groups across the 93 formations: %d (bad ranges %d)\n", lampGroups, badLamps);
            CHECK(lampGroups > 0 && badLamps == 0, "every light-slot group is a well-formed range of its formation's pool");
        }
    }
    const auto shortFormation = originalYamanoteFormation(5);
    CHECK(shortFormation.formationId == 97 && shortFormation.carCount == 10,
          "Yamanote A05 preserves its authored 10-car formation");
    const auto modelAlias = originalYamanoteTrainModel(0x2bb);
    CHECK(normalizeOriginalTrainModelId(0x2bb) == 181 &&
              modelAlias.valid() && modelAlias.auxiliaryIndex == 1,
          "Yamanote alias car ID normalizes to the original model branch");
    const auto mixedArchiveModel = originalYamanoteTrainModel(135);
    CHECK(mixedArchiveModel.valid() &&
              std::string(mixedArchiveModel.archiveName) == "Chu10_5.aar" &&
              mixedArchiveModel.auxiliaryIndex == 1,
          "Yamanote A02 preserves its cross-archive model-135 mapping");
    CHECK(originalYamanoteTrainCarPitchMeters(180) == 20.0f &&
              originalYamanoteTrainCarPitchMeters(0x2bb) == 20.0f &&
              originalYamanoteTrainCarPitchMeters(135) == 20.0f,
          "recovered trainmdl rows preserve the original 20 m car pitch");

    const auto chuoB00 = originalTrainFormation(1, 0);
    CHECK(chuoB00.formationId == 18 && chuoB00.carCount == 10 &&
              chuoB00.carModelIds[0] == 89 &&
              chuoB00.carModelIds[chuoB00.carCount - 1] == 608,
          "Chuo B00 preserves its authored form 18 consist");
    // trainmdl rows read from the ELF (train_tables.h, tools/extract_train_tables.py): id 89 {aux 0, file 287} at 0x57526c,
    // id 92 {aux 3, file 287} at 0x575488, id 94 {aux 0, file 288} at 0x5755f0 (file 287 = Chu09_1.aar, 288 = Chu09_1a.aar).
    CHECK(originalTrainModel(89).valid() &&
              std::string(originalTrainModel(89).archiveName) == "Chu09_1.aar" &&
              originalTrainModel(89).auxiliaryIndex == 0 &&
              std::string(originalTrainModel(92).archiveName) == "Chu09_1.aar" &&
              originalTrainModel(92).auxiliaryIndex == 3 &&
              std::string(originalTrainModel(94).archiveName) == "Chu09_1a.aar" &&
              originalTrainModel(94).auxiliaryIndex == 0,
          "Chuo B00 model branches are the ELF trainmdl rows");

    const auto osakaC01 = originalTrainFormation(2, 1);
    CHECK(osakaC01.formationId == 2 && osakaC01.carCount == 8 &&
              osakaC01.carModelIds[0] == 5 &&
              osakaC01.carModelIds[osakaC01.carCount - 1] == 524,
          "Osaka C01 normalizes form 96 to its authored form 2 consist (the ELF row 0x5687a4 ends in alias 524 = 0x20c)");
    CHECK(osakaC01.carModelIds[1] == 7 && osakaC01.carModelIds[2] == 8 &&
              osakaC01.carModelIds[3] == 9 && osakaC01.carModelIds[4] == 10,
          "Osaka form 2 preserves its authored trainmdl references");
    CHECK(originalTrainModel(5).valid() &&
              std::string(originalTrainModel(5).archiveName) == "Osa01_2.aar" &&
              originalTrainModel(5).auxiliaryIndex == 0 &&
              originalTrainModel(238).valid() &&
              std::string(originalTrainModel(238).archiveName) == "Tok19_3.aar" &&
              originalTrainModel(238).auxiliaryIndex == 0,
          "recovered low and sparse trainmdl rows preserve archive selectors");

    const auto tokaidoD00 = originalTrainFormation(3, 0);
    CHECK(tokaidoD00.formationId == 21 && tokaidoD00.carCount == 7 &&
              tokaidoD00.carModelIds[0] == 102 &&
              tokaidoD00.carModelIds[tokaidoD00.carCount - 1] == 621,
          "Tokaido D00 is the ELF trainform row key 21 (row 0x56a508 ends in alias 621 = 0x26d, model 103 flipped)");
    CHECK(originalTrainFormationById(0).carModelIds == nullptr &&
              originalTrainFormationById(0).carCount == 0 &&
              originalTrainFormation(1, 1).carCount == 0,
          "zero-form diagrams preserve the original empty trainform fallback");

    struct FormationArchive {
        std::string name;
        TrainModelArchive archive;
    };
    std::vector<FormationArchive> nonYamanoteArchives;
    int nonYamanoteFormationFailures = 0;
    int nonYamanoteCarFailures = 0;
    const int nonYamanoteDiagramCounts[] = {0, 19, 13, 18};
    for (int line = 1; line <= 3; ++line) {
        for (int diagram = 0; diagram < nonYamanoteDiagramCounts[line];
             ++diagram) {
            const auto formation = originalTrainFormation(line, diagram);
            if (formation.carCount == 0) {
                // The original has diagrams with formation ID zero; those
                // retain the existing no-formation fallback until their
                // route-specific train object is recovered.
                continue;
            }
            for (size_t car = 0; car < formation.carCount; ++car) {
                const auto ref = originalTrainModel(formation.carModelIds[car]);
                if (!ref.valid()) {
                    std::printf("  non-Yamanote unresolved line=%d diagram=%d car=%zu raw=%d\n",
                                line, diagram, car, formation.carModelIds[car]);
                    ++nonYamanoteCarFailures;
                    continue;
                }
                auto it = std::find_if(
                    nonYamanoteArchives.begin(), nonYamanoteArchives.end(),
                    [&](const FormationArchive& entry) {
                        return entry.name == ref.archiveName;
                    });
                if (it == nonYamanoteArchives.end()) {
                    FormationArchive entry;
                    entry.name = ref.archiveName;
                    if (!loadTrainModelArchive(
                            trainModelDatPath(dir, ref.archiveName,
                                              TrainModelVariant::Primary),
                            entry.archive)) {
                        std::printf("  non-Yamanote archive load failed line=%d diagram=%d raw=%d archive=%s\n",
                                    line, diagram, formation.carModelIds[car],
                                    ref.archiveName);
                        ++nonYamanoteCarFailures;
                        continue;
                    }
                    nonYamanoteArchives.push_back(std::move(entry));
                    it = std::prev(nonYamanoteArchives.end());
                }
                TrainModelCarGeometry carGeometry;
                if (!decodeTrainModelCar(
                        it->archive, static_cast<size_t>(ref.auxiliaryIndex),
                        carGeometry, 4096)) {
                    std::printf("  non-Yamanote branch decode failed line=%d diagram=%d car=%zu raw=%d model=%d archive=%s branch=%d roots=%zu\n",
                                line, diagram, car, formation.carModelIds[car],
                                normalizeOriginalTrainModelId(formation.carModelIds[car]),
                                ref.archiveName, ref.auxiliaryIndex,
                                it->archive.auxiliaryDirectories.size());
                    ++nonYamanoteCarFailures;
                }
            }
            if (nonYamanoteCarFailures != 0) {
                ++nonYamanoteFormationFailures;
            }
        }
    }
    CHECK(nonYamanoteFormationFailures == 0 && nonYamanoteCarFailures == 0,
          "all authored Chuo/Osaka/Tokaido nonzero formations decode every car branch");
    CHECK(!nonYamanoteArchives.empty(),
          "non-Yamanote formation recovery loads route-named train archives");

    int formationMappingFailures = 0;
    for (int diagram = 0; diagram < 11; ++diagram) {
        const auto formation = originalYamanoteFormation(diagram);
        for (size_t car = 0; car < formation.carCount; ++car) {
            const auto ref = originalYamanoteTrainModel(
                formation.carModelIds[car]);
            TrainModelArchive branchArchive;
            if (!ref.valid() ||
                !loadTrainModelArchive(trainModelDatPath(
                                           dir, ref.archiveName,
                                           TrainModelVariant::Primary),
                                       branchArchive)) {
                std::printf("  Yamanote unresolved diagram=%d raw=%d archive=%s branch=%d\n",
                            diagram, formation.carModelIds[car],
                            ref.archiveName ? ref.archiveName : "<none>",
                            ref.auxiliaryIndex);
                ++formationMappingFailures;
                continue;
            }
            TrainModelCarGeometry branchCar;
            if (!decodeTrainModelCar(branchArchive,
                                     static_cast<size_t>(ref.auxiliaryIndex),
                                     branchCar, 4096)) {
                std::printf("  Yamanote branch decode failed diagram=%d raw=%d archive=%s branch=%d branches=%zu\n",
                            diagram, formation.carModelIds[car],
                            ref.archiveName ? ref.archiveName : "<none>",
                            ref.auxiliaryIndex,
                            branchArchive.auxiliaryDirectories.size());
                ++formationMappingFailures;
            }
        }
    }
    CHECK(formationMappingFailures == 0,
          "all Yamanote diagrams resolve every authored car branch");

    const std::string primary = trainModelDatPath(
        dir, "Osa01_1.aar", TrainModelVariant::Primary);
    const std::string alternate = trainModelDatPath(
        dir, "Osa01_1.aar", TrainModelVariant::Alternate);
    CHECK(primary == dir + "/cddata/trm/osa01_1.dat",
          "archive name maps to the primary trm path");
    CHECK(alternate == dir + "/cddata/trm2/osa01_1.dat",
          "archive name maps to the alternate trm2 path");

    TrainModelArchive a;
    TrainModelArchive b;
    CHECK(loadTrainModelArchive(primary, a),
          "primary train-model DAT decodes");
    CHECK(loadTrainModelArchive(alternate, b),
          "alternate train-model DAT decodes");
    CHECK(a.valid() && b.valid(),
          "decoded resources expose a model stream and auxiliary branches");
    CHECK(a.modelDirectory.size() > 100000 && a.modelStream.size() > 100000,
          "model branch contains the packed train stream");
    CHECK(a.auxiliaryDirectories.size() == 4 &&
              b.auxiliaryDirectories.size() == 4,
          "all four original auxiliary branches are recursive DATs");
    CHECK(a.modelStream.size() == b.modelStream.size(),
          "primary and alternate variants preserve model-stream shape");
    CHECK(a.modelStream != b.modelStream,
          "primary and alternate variants carry distinct authored data");

    const auto cars = decodeTrainModelCars(b, 32, 4096);
    CHECK(!cars.empty(), "trm2 auxiliary branches expose train PDB records");
    if (!cars.empty()) {
        const auto* exterior = cars.front().exteriorPass();
        CHECK(exterior != nullptr, "first train record has an exterior pass");
        if (exterior != nullptr) {
            CHECK(exterior->quadCount() > 100,
                  "first train exterior pass contains real quad geometry");
            CHECK(exterior->xyz.size() == exterior->quads.size() * 3,
                  "train quad geometry has four xyz vertices per quad");
        }
    }

    TrainModelArchive yam15;
    CHECK(loadTrainModelArchive(
              trainModelDatPath(dir, "Yam15_1.aar", TrainModelVariant::Primary),
              yam15),
          "Yam15_1 train-model archive decodes");
    if (yam15.valid()) {
        TrainModelCarGeometry carType0;
        CHECK(decodeTrainModelCar(yam15, 0, carType0, 4096),
              "Yam15_1 model-type branch zero decodes directly");
        if (carType0.exteriorPass() != nullptr) {
            CHECK(carType0.exteriorPass()->quadCount() > 0,
                  "Yam15_1 model-type branch zero has authored geometry");
            const auto& raw = carType0.exteriorPass()->rawPacket;
            CHECK(raw.size() > kTrainModelBoundVectorBytes,
                  "Yam15_1 retains the raw packet after its bound-vector prefix");
            TrainModelCarGeometry carType5;
            CHECK(decodeTrainModelCar(yam15, 5, carType5, 4096) &&
                      carType5.exteriorPass() != nullptr &&
                      carType5.exteriorPass()->quadCount() > 100,
                  "Yam15_1 model-type branch five has authored exterior geometry");
            CHECK(carType5.passes[1].textureBindingCount == 10 &&
                      carType5.passes[2].textureBindingCount == 7 &&
                      carType5.passes[3].textureBindingCount == 2 &&
                      carType5.passes[1].textureFlags == 1 &&
                      carType5.passes[2].textureFlags == 1 &&
                      carType5.passes[3].textureFlags == 1,
                  "TDB pass headers preserve original texture-binding counts");
            if (!carType5.passes[1].textureBindings.empty()) {
                const auto& binding = carType5.passes[1].textureBindings.front();
                CHECK(binding.textureIndex == 0 && binding.textureId0 == 15019 &&
                          binding.textureId1 == 15027,
                      "TDB pass header preserves the authored first TXM binding");
            }
            CHECK(!carType5.passes[1].db2Elements.empty(),
                  "Yam15_1 model-type branch five exposes a bounded DB2-shaped packet chain");
            if (!carType5.passes[1].db2Elements.empty()) {
                const auto& element = carType5.passes[1].db2Elements.front();
                CHECK(element.headerOffset == kTrainModelBoundVectorBytes + 0x20 &&
                          element.gifTagOffset > element.headerOffset &&
                          element.vertexDataOffset == element.gifTagOffset + 0x10,
                      "DB2-shaped packet preserves header, GIFtag, and vertex boundaries");
                CHECK(element.registerCount >= 1 && element.registerCount <= 16 &&
                          element.gifFlag == 1 && element.loopCount == 1 &&
                          !element.preEnabled && element.primitive == 0 &&
                          element.registerCount == 2 && element.registers[0] == 6 &&
                          element.registers[1] == 8 &&
                          element.registerDataOffset == element.vertexDataOffset &&
                          element.registerDataSize == 16 &&
                          element.registerValueCount == 2 &&
                          element.registerValues[6] == 0x20073d451140b9e9ULL &&
                          element.registerValues[8] == 0,
                      "GIFtag metadata preserves authored control/list and setup values");
                size_t attributeElements = 0;
                for (const auto& candidate : carType5.passes[1].db2Elements) {
                    if (candidate.vertexCount > 0 && candidate.hasStuvTable) {
                        ++attributeElements;
                    }
                }
                CHECK(attributeElements > 0,
                      "DB2 accessor arithmetic locates an authored attribute-table element");
            }
            std::vector<float> cookedXyz;
            std::vector<uint16_t> cookedTriangles;
            CHECK(appendOriginalTrainExterior(carType0, 0.0f, cookedXyz,
                                               cookedTriangles) &&
                      cookedTriangles.size() >=
                          carType0.exteriorPass()->quads.size() * 3 / 2,
                  "Yam15_1 preserves all authored exterior PDB passes");
        }
    }

    TrainModelArchive yam;
    const std::string yamPath = trainModelDatPath(
        dir, "Yam02_1.aar", TrainModelVariant::Primary);
    CHECK(loadTrainModelArchive(yamPath, yam),
          "Yamanote train-model DAT with an extra branch decodes");
    if (yam.valid()) {
        CHECK(yam.auxiliaryDirectories.size() == 5,
              "Yamanote primary resource preserves all five auxiliary branches");
        const auto yamCars = decodeTrainModelCars(yam, 1, 4096);
        CHECK(!yamCars.empty(),
              "Yamanote auxiliary branches expose train PDB records");
        std::printf("  Yamanote auxiliary branches=%zu, first car records=%zu\n",
                    yam.auxiliaryDirectories.size(), yamCars.size());
    }

    // ── AMS train-car path (the ARM/GLES original's real train renderer) ──
    // Locks three separate things: the 4-byte vertex-stream pad rule that
    // unlocks the large car bodies, the 1/4096 normalized UV constant, and the
    // vertex counts of blocks that already decoded before the pad change.
    {
        std::ifstream af(dir + "/Yam15_1.aar", std::ios::binary);
        std::vector<uint8_t> araw((std::istreambuf_iterator<char>(af)),
                                  std::istreambuf_iterator<char>());
        CHECK(araw.size() > 8, "Yam15_1.aar train archive is readable");
        if (araw.size() > 8) {
            auto entries = loadAlar(araw.data(), araw.size());
            auto blockOf = [&](const char* wanted) {
                std::vector<uint8_t> block;
                for (const auto& e : entries) {
                    if (e.name != wanted) continue;
                    auto payload = extractAlarEntry(araw.data(), araw.size(), e);
                    if (payload.size() < 4 ||
                        std::memcmp(payload.data(), "ALMS", 4) != 0) {
                        break;
                    }
                    auto res = parseAmsResource(payload.data(), payload.size());
                    if (!res.blocks.empty()) block = res.blocks[0].raw;
                    break;
                }
                return block;
            };

            // Body block: span 11092 bytes = 853*13 + 3 alignment bytes. The
            // old exact-divisibility test rejected it outright.
            const auto body = blockOf("Yam15_1S00_b_0.ams");
            const AmsCarMesh bodyMesh =
                decodeAmsV10CarMesh(body.data(), body.size());
            CHECK(bodyMesh.vertexCount == 853,
                  "Yam15_1 S00 body decodes 853 vertices through the 4-byte pad");
            // The block's own index count (the u16 at the end of the stride-word table, GetStripVertexCount 0x331f6c) is 1749 = 583 triangles; the 1750 this test used to expect was the
            // record's alignment word read as one more index by the earlier walk to the end of the record (no triangle came of it).
            CHECK(bodyMesh.indexCount == 1749 && bodyMesh.indexCount % 3 == 0,
                  "Yam15_1 S00 body exposes its 1749-index strip (583 triangles)");
            bool uvInUnitRange = !bodyMesh.uv.empty();
            for (float t : bodyMesh.uv) {
                if (!(t >= 0.0f && t <= 1.0f)) uvInUnitRange = false;
            }
            CHECK(uvInUnitRange,
                  "Yam15_1 S00 body UVs land in [0,1] under the 1/4096 scale");
            uint16_t rawU = 0, rawV = 0;
            if (!body.empty()) {
                uint32_t w0 = 0;
                std::memcpy(&w0, body.data() + 0x30, 4);
                const uint32_t voff = w0 & 0xfffffu;
                std::memcpy(&rawU, body.data() + voff + 9, 2);
                std::memcpy(&rawV, body.data() + voff + 11, 2);
            }
            CHECK(!bodyMesh.uv.empty() &&
                      bodyMesh.uv[0] == static_cast<float>(rawU) / 4096.0f &&
                      bodyMesh.uv[1] == static_cast<float>(rawV) / 4096.0f,
                  "decoded UV is exactly the authored u16 divided by 4096");

            // Blocks that already decoded before the pad change keep their
            // counts (span exactly divisible by 13).
            const auto bn = blockOf("Yam15_1S00_bn_0.ams");
            const auto bsh = blockOf("Yam15_1S00_bsh_0.ams");
            CHECK(decodeAmsV10CarMesh(bn.data(), bn.size()).vertexCount == 64,
                  "Yam15_1 S00 bn keeps its 64 vertices after the pad change");
            CHECK(decodeAmsV10CarMesh(bsh.data(), bsh.size()).vertexCount == 52,
                  "Yam15_1 S00 bsh keeps its 52 vertices after the pad change");

            // ── carTypeDef[+0xb0] draw-gate table (2026-08-11d) ──
            //
            // The authored `flags` words below are the literal little-endian
            // words in the shipped ELF's link tables, at 0x0058917c (the
            // 14-record light-bearing end-car type, pointed to live by
            // carTypeDef 0x0057931c / 0x00579268) and 0x0058820c (the
            // 6-record intermediate type).  `initTrainMdlTable` (0x001b5a20)
            // writes each record's ORIGINAL authored index into `+0xc`, which
            // is the AMS part ordinal, so authored order == part order:
            //   0 b, 1 bn, 2 bre, 3 bsh, 4 bsp, 5 fb0, 6 fb1, 7 ff0, 8 ff1,
            //   9 lb, 10 lf, 11 mb, 12 mf, 13 zz00.
            // Live gdb dump at `__settrainattr` entry (0x001b259c) on the
            // original ARM binary, title-screen 11-car Yamanote consist,
            // confirmed every runtime assetIndex equals that authored index.
            CHECK(trainCarAmsPartDrawFlags("b") == 0x00000001u &&
                      trainCarAmsPartDrawFlags("bn") == 0x00008000u &&
                      trainCarAmsPartDrawFlags("bre") == 0x00000008u &&
                      trainCarAmsPartDrawFlags("bsh") == 0x00002000u &&
                      trainCarAmsPartDrawFlags("bsp") == 0x00010000u,
                  "body-group flags match ELF link table 0x58917c idx 0..4");
            CHECK(trainCarAmsPartDrawFlags("fb0") == 0x00000804u &&
                      trainCarAmsPartDrawFlags("fb1") == 0x00001004u &&
                      trainCarAmsPartDrawFlags("ff0") == 0x00000022u &&
                      trainCarAmsPartDrawFlags("ff1") == 0x00000042u,
                  "light-slot flags match ELF link table 0x58917c idx 5..8");
            CHECK(trainCarAmsPartDrawFlags("lb") == 0x00000004u &&
                      trainCarAmsPartDrawFlags("lf") == 0x00000002u &&
                      trainCarAmsPartDrawFlags("mb") == 0x00000004u &&
                      trainCarAmsPartDrawFlags("mf") == 0x00000002u,
                  "flare/marker flags match ELF link table 0x58917c idx 9..12");
            CHECK(trainCarAmsPartDrawFlags("zz00") == 0x00028000u &&
                      trainCarAmsPartDrawFlags("zz07") == 0x00028000u,
                  "the zz record is the 0x20000 variant-bank class (idx 13)");

            // `__settrainattr`'s hide rule, branch for branch.  0x2 is
            // front-only, 0x4 rear-only, either one hides on middle cars;
            // 0x10 is middle-only; 0x100000 never draws.  The first-car test
            // precedes the last-car test, so a one-car consist is "first".
            CHECK(trainCarAmsPartIsVisible(0x2u, true, false) &&
                      !trainCarAmsPartIsVisible(0x2u, false, true) &&
                      !trainCarAmsPartIsVisible(0x2u, false, false),
                  "flags 0x2 draws on the first car only");
            CHECK(!trainCarAmsPartIsVisible(0x4u, true, false) &&
                      trainCarAmsPartIsVisible(0x4u, false, true) &&
                      !trainCarAmsPartIsVisible(0x4u, false, false),
                  "flags 0x4 draws on the last car only");
            CHECK(trainCarAmsPartIsVisible(0x2u, true, true),
                  "a one-car consist takes the first-car branch");
            CHECK(!trainCarAmsPartIsVisible(0x10u, true, false) &&
                      !trainCarAmsPartIsVisible(0x10u, false, true) &&
                      trainCarAmsPartIsVisible(0x10u, false, false),
                  "flags 0x10 draws on middle cars only");
            CHECK(!trainCarAmsPartIsVisible(0x100000u, true, false),
                  "flags 0x100000 never draws");
            CHECK(trainCarAmsPartIsVisible(0x1u, false, false) &&
                      trainCarAmsPartIsVisible(0x28000u, false, false),
                  "records with no end bits draw on every car");

            // The light slots stay out of the opaque merge on purpose: they
            // are repositioned from carTypeDef+0x30 and rescaled per frame by
            // `_lightscale` (0x001b4868).
            CHECK(!trainCarAmsPartIsMerged("ff0", true, false) &&
                      !trainCarAmsPartIsMerged("fb1", false, true),
                  "light-slot parts are never merged into the body mesh");
            CHECK(trainCarAmsPartIsMerged("mf", true, false) &&
                      trainCarAmsPartIsMerged("lf", true, false) &&
                      !trainCarAmsPartIsMerged("mb", true, false),
                  "the first car merges the front markers, not the rear ones");
            CHECK(trainCarAmsPartIsMerged("mb", false, true) &&
                      trainCarAmsPartIsMerged("lb", false, true) &&
                      !trainCarAmsPartIsMerged("lf", false, true),
                  "the last car merges the rear markers, not the front ones");
            CHECK(trainCarAmsPartIsMerged("zz00", false, false) &&
                      !trainCarAmsPartIsMerged("zz01", false, false),
                  "exactly one zz variant is merged (all 13 are identical)");

            // The car-slot loader merges the gated part set into renderer axes.
            TrainCarAmsMesh car;
            CHECK(decodeTrainCarAmsMesh(araw.data(), araw.size(), 0, car),
                  "Yam15_1 car slot 0 decodes its AMS body group");
            CHECK(car.partCount == 4,
                  "a middle car merges bsh, b, bn and one zz sign (bre/bsp are the env-map parts, not drawn opaque)");
            TrainCarAmsMesh head, tail;
            CHECK(decodeTrainCarAmsMesh(araw.data(), araw.size(), 0, head,
                                        true, false) &&
                      decodeTrainCarAmsMesh(araw.data(), araw.size(), 0, tail,
                                            false, true),
                  "Yam15_1 slot 0 decodes as a head car and as a tail car");
            CHECK(head.partCount == 6 && tail.partCount == 6,
                  "an end car adds its two consist-end markers (lf+mf / lb+mb)");
            CHECK(head.triangles.size() > car.triangles.size() &&
                      tail.triangles.size() > car.triangles.size(),
                  "the end-car sets are strictly additive over the middle set");
            // The exact car draw issues the parts in the original's order (the link records' type tags: bsh 0, b 1, mf 7, lf 9, bn 10, zz 14; Osaka 32 trace: 78 / 1923 / 6 / 24 / 120 / 54):
            // every part carries its own law entry with that order.
            {
                auto orders = [](const TrainCarAmsMesh& m) {
                    std::vector<int> v;
                    for (const TrainPartLaw& l : m.laws) v.push_back(l.order);
                    std::sort(v.begin(), v.end());
                    return v;
                };
                CHECK(orders(car) == std::vector<int>({0, 1, 10, 14}), "a middle car's part laws carry the orders bsh 0, b 1, bn 10, zz 14");
                CHECK(orders(head) == std::vector<int>({0, 1, 7, 9, 10, 14}), "a head car adds mf 7 and lf 9");
                int partOrder = 0, partClass = 0;
                trainCarAmsPartDrawOrder("mf", partOrder, partClass);
                CHECK(partOrder == 7, "mf draws before lf (7 < 9) and both before bn (10) and zz (14)");
            }
            CHECK(head.alongSpan == car.alongSpan &&
                      tail.alongSpan == car.alongSpan,
                  "alongSpan stays a body measurement, so car pitch is unmoved");
            // The gate is keyed by PART NAME, so it must hold for more than
            // the one train that was traced live.  Six further authored link
            // tables were read out of the ELF and every one keeps the same
            // flags word for the same part name, with the part name coming
            // from the authored index under the alphabetical ordinal ring:
            //   0x0058827c (12 rec, no bsh/zz): idx 4..11 =
            //       fb0 0x804, fb1 0x1004, ff0 0x22, ff1 0x42,
            //       lb 0x4, lf 0x2, mb 0x4, mf 0x2
            //   0x0058834c / 0x005883ec (9 rec, REAR-only car types):
            //       idx 5..8 = fb0 0x804, fb1 0x1004, lb 0x4, zz00 0x28000
            //   0x0058848c (7 rec, FRONT-only car type):
            //       idx 3..6 = ff0 0x22, ff1 0x42, lf 0x2, mf 0x2
            //   0x00587f5c / 0x00587fac / 0x00587fec / 0x005881ac: body-only
            //       types (b/bn/bre/bsh/bsp subsets), all 0x1/0x8000/0x8/
            //       0x2000/0x10000 as above.
            // The second letter of the name IS the end selector everywhere:
            // `f` -> 0x2 (front), `b` -> 0x4 (rear).  Locked as a rule here.
            CHECK((trainCarAmsPartDrawFlags("ff0") & 0x6u) == 0x2u &&
                      (trainCarAmsPartDrawFlags("ff1") & 0x6u) == 0x2u &&
                      (trainCarAmsPartDrawFlags("lf") & 0x6u) == 0x2u &&
                      (trainCarAmsPartDrawFlags("mf") & 0x6u) == 0x2u,
                  "every `*f*` marker/light part is front-only in every table");
            CHECK((trainCarAmsPartDrawFlags("fb0") & 0x6u) == 0x4u &&
                      (trainCarAmsPartDrawFlags("fb1") & 0x6u) == 0x4u &&
                      (trainCarAmsPartDrawFlags("lb") & 0x6u) == 0x4u &&
                      (trainCarAmsPartDrawFlags("mb") & 0x6u) == 0x4u,
                  "every `*b*` marker/light part is rear-only in every table");

            std::printf("  AMS gate: middle parts=%d tris=%zu | head parts=%d "
                        "tris=%zu | tail parts=%d tris=%zu\n",
                        car.partCount, car.triangles.size() / 3,
                        head.partCount, head.triangles.size() / 3,
                        tail.partCount, tail.triangles.size() / 3);
            CHECK(car.xyz.size() / 3 == car.uv.size() / 2 &&
                      car.triangles.size() % 3 == 0 && !car.triangles.empty(),
                  "AMS car mesh yields one UV per vertex and whole triangles");
            CHECK(car.alongSpan > 15.0f && car.alongSpan < 21.0f,
                  "AMS car body spans a real car length along track");
            // The assembler position law (trainPosLaw: raw * bounds[3] / 32768 + bounds[0..2]) makes the body exactly the authored car
            // length: 2 x trainmdl +0x20 = 20.0 m for Yam15_1 slot 0 (180, row 0x579268). Without it the file units gave 15.88 m.
            CHECK(std::fabs(car.alongSpan - 2.0f * originalTrainMdlRow(180)->length) < 0.1f,
                  "the position law makes the Yam15_1 body 2 x trainmdl length (20.0 m)");
            std::printf("  AMS car slot 0: parts=%d verts=%zu tris=%zu span=%.2f m\n",
                        car.partCount, car.xyz.size() / 3,
                        car.triangles.size() / 3, car.alongSpan);
            int slot = -1;
            std::string part;
            CHECK(parseTrainCarAmsName("Yam15_1S03_bre_0.ams", slot, part) &&
                      slot == 3 && part == "bre",
                  "car-slot AMS names parse into {slot, part}");
            CHECK(trainCarAmsTextureArchiveName("Yam15_1.aar",
                                                TrainModelVariant::Primary) ==
                      "Yam15_1TexD.aar" &&
                  trainCarAmsTextureArchiveName("Yam15_1.aar",
                                                TrainModelVariant::Alternate) ==
                      "Yam15_1TexN.aar",
                  "train atlas archive name follows the D/N variant");

            // ── 2026-08-11c: the `.aod` sub-object records carry NO
            // transform, and every car-slot block shares one vertex format.
            //
            // The `.aod` is a fixed 84-byte ALOD v2 record with exactly two
            // properties (`ParentNodeID`, `MeshID`).  MeshID is a u32 at
            // +0x4e and runs contiguously in steps of 2 across ALL of a
            // slot's parts, with a stride of 0x40 per slot — the exact shape
            // of `__settrainobjlink`'s (0x001b2478)
            // `(assetIndex + carTypeDef[+8] * 0x20) * 2`.
            const auto aodOf = [&](const char* name) {
                std::vector<uint8_t> out;
                for (const auto& e : entries) {
                    if (e.name != name) continue;
                    out = extractAlarEntry(araw.data(), araw.size(), e);
                    break;
                }
                return out;
            };
            const auto aodField = [&](const std::vector<uint8_t>& p,
                                      size_t off) {
                uint32_t v = 0;
                if (p.size() >= off + 4) std::memcpy(&v, p.data() + off, 4);
                return v;
            };
            const auto aodParent = [&](const std::vector<uint8_t>& p) {
                for (size_t i = 0; i + 8 <= p.size(); ++i) {
                    if (std::memcmp(p.data() + i, "ND  ", 4) == 0)
                        return aodField(p, i + 4);
                }
                return 0xffffffffu;
            };
            const auto aodB = aodOf("Yam15_1S00_b.aod");
            const auto aodFb0 = aodOf("Yam15_1S00_fb0.aod");
            const auto aodZz12 = aodOf("Yam15_1S00_zz12.aod");
            const auto aodS01B = aodOf("Yam15_1S01_b.aod");
            CHECK(aodB.size() == 84 && aodFb0.size() == 84 &&
                      aodZz12.size() == 84,
                  "train .aod records are a fixed 84 bytes");
            CHECK(aodB.size() >= 4 &&
                      std::memcmp(aodB.data(), "ALOD", 4) == 0,
                  "train .aod carries the ALOD magic");
            CHECK(aodParent(aodB) == 0 && aodParent(aodFb0) == 0 &&
                      aodParent(aodZz12) == 0,
                  "every train .aod ParentNodeID is 0 — no node hierarchy");
            CHECK(aodField(aodB, 0x4e) == 0x609a00u &&
                      aodField(aodFb0, 0x4e) == 0x609a0au &&
                      aodField(aodZz12, 0x4e) == 0x609a32u,
                  "MeshID is one flat +2 run over a slot's parts (b/fb0/zz12)");
            CHECK(aodField(aodS01B, 0x4e) - aodField(aodB, 0x4e) == 0x40u,
                  "MeshID stride per car slot is 0x40 = carTypeDef[+8]*0x20*2");

            // Vertex-format census over every car-slot AMS block in this
            // archive.  Per ALAmsMeshBlockV9Imp::CreateWork (0x00332fc0):
            // pos shift = header[6] >> 4, pos format = header[7] & 0xf;
            // normals at header[10]/[11]; UV at header[18]/[19].
            // ALMeshBlockImp::GetPos (0x0032fb8c) then divides by
            // (1 << shift).  UV shift 12 reproduces the already-locked
            // u16/4096 scale, which is the cross-check that the V9 (>>4)
            // nibble split is the right one rather than V6's (>>3).
            int blocks = 0, posOk = 0, nrmOk = 0, uvOk = 0;
            for (const auto& e : entries) {
                int s = -1;
                std::string p;
                if (!parseTrainCarAmsName(e.name, s, p)) continue;
                std::vector<uint8_t> payload;
                try {
                    payload = extractAlarEntry(araw.data(), araw.size(), e);
                } catch (...) { continue; }
                if (payload.size() < 4 ||
                    std::memcmp(payload.data(), "ALMS", 4) != 0) continue;
                AmsResource r;
                try {
                    r = parseAmsResource(payload.data(), payload.size());
                } catch (...) { continue; }
                for (const auto& blk : r.blocks) {
                    if (blk.raw.size() < 0x20) continue;
                    ++blocks;
                    if ((blk.raw[6] >> 4) == 0 && (blk.raw[7] & 0xf) == 2)
                        ++posOk;
                    if ((blk.raw[10] >> 4) == 6 && (blk.raw[11] & 0xf) == 1)
                        ++nrmOk;
                    if ((blk.raw[18] >> 4) == 12 && (blk.raw[19] & 0xf) == 2)
                        ++uvOk;
                }
            }
            CHECK(blocks == 111,
                  "Yam15_1 carries 111 car-slot AMS blocks");
            CHECK(posOk == blocks,
                  "every block: position shift 0, format 2 (int16, scale 1)");
            CHECK(nrmOk == blocks,
                  "every block: normal shift 6, format 1 (int8)");
            CHECK(uvOk == blocks,
                  "every block: UV shift 12, format 2 — the u16/4096 scale");
            std::printf(
                "  AMS format census: blocks=%d pos=%d nrm=%d uv=%d\n",
                blocks, posOk, nrmOk, uvOk);
        }
    }

    // ── Tok32_1_1b.aar: car slots start at S01, not S00 ──
    // Exactly one trainmdl row (model 410 → FileNameData 346) names this
    // archive and asks for auxiliary index 0, so the absolute-vs-ordinal
    // reading is UNDECIDED by the shipped data.  resolveTrainCarAmsSlot
    // prefers the absolute slot and only falls back to the n-th present
    // slot, which is enough to stop the whole formation silently reverting
    // to the PDB path.
    {
        std::ifstream f(dir + "/Tok32_1_1b.aar", std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        CHECK(!raw.empty(), "Tok32_1_1b.aar is readable");
        if (!raw.empty()) {
            const auto entries = loadAlar(raw.data(), raw.size());
            int lowest = 99, highest = -1;
            for (const auto& e : entries) {
                int s = -1;
                std::string p;
                if (!parseTrainCarAmsName(e.name, s, p)) continue;
                if (s < lowest) lowest = s;
                if (s > highest) highest = s;
            }
            CHECK(lowest == 1 && highest == 7,
                  "Tok32_1_1b car slots run S01..S07, with no S00");
            CHECK(resolveTrainCarAmsSlot(entries, 0) == 1,
                  "auxiliary index 0 resolves to the first present slot S01");
            CHECK(resolveTrainCarAmsSlot(entries, 3) == 3,
                  "a present slot index is used as-is, not remapped");
            // An index past the end must NOT be remapped onto some other
            // slot: decoding the wrong car silently is worse than the
            // visible PDB fallback the caller already has.
            CHECK(resolveTrainCarAmsSlot(entries, 9) == 9,
                  "an out-of-range slot index is left alone, not clamped");
            TrainCarAmsMesh missing;
            CHECK(!decodeTrainCarAmsMesh(raw.data(), raw.size(), 9, missing),
                  "an out-of-range slot still fails so the PDB fallback runs");
            TrainCarAmsMesh car;
            CHECK(decodeTrainCarAmsMesh(raw.data(), raw.size(), 0, car),
                  "Tok32_1_1b auxiliary index 0 now decodes an AMS body");
            CHECK(car.partCount >= 3 && car.alongSpan > 15.0f &&
                      car.alongSpan < 30.0f,
                  "Tok32_1_1b slot decodes its body parts at car length");
            // 21.30 m = 2 x 10.65, the trainmdl +0x20 length of these models (31 rows carry 10.65): the position law again.
            CHECK(std::fabs(car.alongSpan - 21.30f) < 0.1f, "Tok32_1_1b body span = 2 x its trainmdl length (21.30 m)");
            std::printf(
                "  Tok32_1_1b slot0->S%02d: parts=%d verts=%zu span=%.2f m\n",
                resolveTrainCarAmsSlot(entries, 0), car.partCount,
                car.xyz.size() / 3, car.alongSpan);
        }
    }

    // ── How many authored formations reach the AMS path, measured ──
    // The 2026-08-11b session measured 60 of 61.  Re-measure rather than
    // assume the Tok32_1_1b fix moved it to 61: resolve every car of every
    // authored formation to its archive + slot and require a real AMS body.
    {
        std::vector<std::pair<std::string, std::vector<uint8_t>>> cache;
        const auto archiveBytes = [&](const std::string& name)
            -> const std::vector<uint8_t>& {
            for (auto& e : cache) if (e.first == name) return e.second;
            std::ifstream f(dir + "/" + name, std::ios::binary);
            cache.emplace_back(name,
                               std::vector<uint8_t>(
                                   (std::istreambuf_iterator<char>(f)),
                                   std::istreambuf_iterator<char>()));
            return cache.back().second;
        };
        const int diagramCounts[4] = {11, 19, 13, 18};
        int authored = 0, fullyDecoding = 0;
        std::string firstFailure;
        for (int line = 0; line < 4; ++line) {
            for (int diagram = 0; diagram < diagramCounts[line]; ++diagram) {
                const auto formation = originalTrainFormation(line, diagram);
                if (formation.carCount == 0) continue;
                ++authored;
                bool allOk = true;
                std::string why;
                for (size_t car = 0; car < formation.carCount; ++car) {
                    const auto ref =
                        originalTrainModel(formation.carModelIds[car]);
                    if (!ref.valid()) {
                        allOk = false;
                        why = "unresolved model";
                        break;
                    }
                    const auto& bytes = archiveBytes(ref.archiveName);
                    TrainCarAmsMesh mesh;
                    if (bytes.size() < 8 ||
                        !decodeTrainCarAmsMesh(bytes.data(), bytes.size(),
                                               ref.auxiliaryIndex, mesh)) {
                        allOk = false;
                        why = std::string(ref.archiveName) + " aux " +
                              std::to_string(ref.auxiliaryIndex);
                        break;
                    }
                }
                if (allOk) ++fullyDecoding;
                else if (firstFailure.empty())
                    firstFailure = "line " + std::to_string(line) +
                                   " diagram " + std::to_string(diagram) +
                                   ": " + why;
            }
        }
        std::printf("  AMS formation census: %d of %d authored formations "
                    "decode fully%s%s\n",
                    fullyDecoding, authored,
                    firstFailure.empty() ? "" : "; first failure: ",
                    firstFailure.c_str());
        // NOTE the denominator: this counts diagrams whose trainform row is
        // non-empty (zero-form diagrams keep their documented no-formation
        // fallback and are skipped), which yields 57 -- NOT the 61 the
        // 2026-08-11b entry quotes under a different counting.  Do not read
        // this as "60/61 became 61/61"; it is a differently-defined census
        // that happens to be complete after the Tok32_1_1b slot fix.
        CHECK(authored == 57,
              "57 authored non-empty formations across the four lines");
        CHECK(fullyDecoding == authored,
              "every authored non-empty formation decodes fully via AMS");

        // End-to-end through the real formation lookup main.cpp uses, so the
        // gate is exercised on the slot a head car actually resolves to and
        // not only on hand-picked flags.  Yamanote A00: car 0 is the head,
        // car 1 a middle car.
        const auto a00 = originalTrainFormation(0, 0);
        if (a00.carCount > 2) {
            const auto headRef = originalTrainModel(a00.carModelIds[0]);
            const auto midRef = originalTrainModel(a00.carModelIds[1]);
            const auto& headBytes = archiveBytes(headRef.archiveName);
            const auto& midBytes = archiveBytes(midRef.archiveName);
            TrainCarAmsMesh headCar, headAsMiddle, midCar;
            const bool ok =
                decodeTrainCarAmsMesh(headBytes.data(), headBytes.size(),
                                      headRef.auxiliaryIndex, headCar, true,
                                      false) &&
                decodeTrainCarAmsMesh(headBytes.data(), headBytes.size(),
                                      headRef.auxiliaryIndex, headAsMiddle,
                                      false, false) &&
                decodeTrainCarAmsMesh(midBytes.data(), midBytes.size(),
                                      midRef.auxiliaryIndex, midCar, false,
                                      false);
            CHECK(ok, "Yamanote A00 head and middle cars decode via AMS");
            CHECK(headCar.triangles.size() > headAsMiddle.triangles.size(),
                  "A00 car 0's real slot gains geometry from the head gate");
            std::printf("  A00 gate through the formation lookup: head=%zu "
                        "tris (same slot as middle=%zu), car1 middle=%zu\n",
                        headCar.triangles.size() / 3,
                        headAsMiddle.triangles.size() / 3,
                        midCar.triangles.size() / 3);
        }
    }

    // ── 2026-08-11f: the light-slot glow pass ──────────────────────────
    {
        // `_lightscale` (0x001b4868), against the literal float constants at
        // 0x001b4950 (0x381408C5 = 3/85000) and 0x001b4954 (0x37456107 =
        // 1/85000).  Break points and both plateaus are the decompiled
        // branches, not a fit.
        CHECK(trainLightGlowScale(0, true) == 4.0f,
              "_lightscale: bright plateau is 4.0 below d=15000");
        CHECK(trainLightGlowScale(14999, true) == 4.0f,
              "_lightscale: bright plateau holds to d=14999");
        CHECK(trainLightGlowScale(15000, true) == 4.0f,
              "_lightscale: bright ramp starts at exactly 4.0");
        CHECK(std::fabs(trainLightGlowScale(100000, true) - 1.0f) < 1e-6f,
              "_lightscale: bright ramp reaches 1.0 at d=100000");
        CHECK(trainLightGlowScale(1000000, true) == 1.0f,
              "_lightscale: bright plateau is 1.0 above d=100000");
        CHECK(trainLightGlowScale(0, false) == 2.0f,
              "_lightscale: dim plateau is 2.0 below d=15000");
        CHECK(std::fabs(trainLightGlowScale(100000, false) - 1.0f) < 1e-6f,
              "_lightscale: dim ramp reaches 1.0 at d=100000");
        // Midpoint: 4 - 42500*(3/85000) = 2.5, and 2 - 42500*(1/85000) = 1.5.
        CHECK(std::fabs(trainLightGlowScale(57500, true) - 2.5f) < 1e-5f,
              "_lightscale: bright midpoint is 2.5");
        CHECK(std::fabs(trainLightGlowScale(57500, false) - 1.5f) < 1e-5f,
              "_lightscale: dim midpoint is 1.5");
        CHECK(trainLightGlowScale(50000, true) > trainLightGlowScale(50000, false),
              "_lightscale: the bright curve sits above the dim one");

        // `__settrainattr` (0x001b259c) slot selection, on the literal flags
        // words in the shipped link tables.
        CHECK(trainLightSlotIndexForFlags(0x00000804u) == 0, "fb0 -> dimLight1");
        CHECK(trainLightSlotIndexForFlags(0x00001004u) == 1, "fb1 -> dimLight2");
        CHECK(trainLightSlotIndexForFlags(0x00000022u) == 2, "ff0 -> bright[0]");
        CHECK(trainLightSlotIndexForFlags(0x00000042u) == 3, "ff1 -> bright[1]");
        CHECK(trainLightSlotIndexForFlags(0x00000001u) == -1, "b is not a light");
        CHECK(!trainLightSlotIsBright(0) && !trainLightSlotIsBright(1) &&
                  trainLightSlotIsBright(2) && trainLightSlotIsBright(3),
              "slots 0/1 are dim, 2..7 bright");

        // Projected Z is monotonically DECREASING with distance (it is the
        // PS2 inverse-depth z/w), which is what makes far lights scale up.
        const int32_t nearZ = trainLightProjectedZ(20.0f, 0.5f, 1000.0f);
        const int32_t farZ = trainLightProjectedZ(500.0f, 0.5f, 1000.0f);
        CHECK(nearZ > farZ, "projected Z falls off with distance");
        CHECK(trainLightGlowScale(farZ, true) >
                  trainLightGlowScale(nearZ, true),
              "a distant car's lights are scaled up relative to a near one");

        // The `carTypeDef+0x30` table, against the 08-11d live gdb readout of
        // the running original: FileNameData 305 = Yam15_1.aar, car slot 0.
        float t[3] = {0.0f, 0.0f, 0.0f};
        CHECK(originalTrainFileIdForArchive("Yam15_1.aar") == 305,
              "Yam15_1.aar is FileNameData 305");
        CHECK(trainLightSlotTranslation(305, 0, 0, t) &&
                  std::fabs(t[0] - 0.656f) < 1e-4f &&
                  std::fabs(t[1] - 1.452f) < 1e-4f &&
                  std::fabs(t[2] - 9.84f) < 1e-3f,
              "slot 0 (fb0) = (+0.656, 1.452, 9.84), the live-traced value");
        CHECK(trainLightSlotTranslation(305, 0, 1, t) &&
                  std::fabs(t[0] + 0.656f) < 1e-4f,
              "slot 1 (fb1) mirrors fb0 across the centreline");
        CHECK(trainLightSlotTranslation(305, 0, 2, t) &&
                  std::fabs(t[0] - 0.890f) < 1e-4f,
              "slot 2 (ff0) = +0.890, the bright pair outboard of the dim one");
        CHECK(trainLightSlotTranslation(305, 0, 3, t) &&
                  std::fabs(t[0] + 0.890f) < 1e-4f,
              "slot 3 (ff1) mirrors ff0");
        CHECK(!trainLightSlotTranslation(305, 3, 0, t),
              "an intermediate car slot carries no light translation");

        // Table shape, measured from the ELF dump: every shipped archive is
        // covered, and every entry lands in a real FileNameData id.
        size_t slotCount = 0;
        const TrainLightSlotEntry* slots = trainLightSlotTable(slotCount);
        CHECK(slotCount == 775, "775 nonzero carTypeDef+0x30 slot entries");
        bool idsValid = true;
        int distinctFiles = 0;
        int lastFile = -1;
        for (size_t i = 0; i < slotCount; ++i) {
            if (slots[i].fileNameDataId < 270 ||
                slots[i].fileNameDataId > 362 || slots[i].slot > 7) {
                idsValid = false;
            }
            if (slots[i].fileNameDataId != lastFile) {
                lastFile = slots[i].fileNameDataId;
                ++distinctFiles;
            }
        }
        CHECK(idsValid, "every slot entry names a shipped FileNameData id");
        CHECK(distinctFiles == 93,
              "all 93 shipped train archives carry light-slot data");

        // End to end: the Yamanote A00 head car's ff0/ff1 groups decode, land
        // in front of the body, and the tail car's fb0/fb1 land behind.
        std::vector<std::pair<std::string, std::vector<uint8_t>>> cache;
        const auto archiveBytes = [&](const std::string& name)
            -> const std::vector<uint8_t>& {
            for (auto& e : cache) if (e.first == name) return e.second;
            std::ifstream f(dir + "/" + name, std::ios::binary);
            cache.emplace_back(name,
                               std::vector<uint8_t>(
                                   (std::istreambuf_iterator<char>(f)),
                                   std::istreambuf_iterator<char>()));
            return cache.back().second;
        };
        const auto a00 = originalTrainFormation(0, 0);
        if (a00.carCount > 1) {
            const auto headRef = originalTrainModel(a00.carModelIds[0]);
            const auto tailRef =
                originalTrainModel(a00.carModelIds[a00.carCount - 1]);
            const auto& headBytes = archiveBytes(headRef.archiveName);
            const auto& tailBytes = archiveBytes(tailRef.archiveName);
            const int headFile =
                originalTrainFileIdForArchive(headRef.archiveName);
            const int tailFile =
                originalTrainFileIdForArchive(tailRef.archiveName);
            TrainCarLightMesh head, tail, middle;
            const bool headOk = decodeTrainCarLightMesh(
                headBytes.data(), headBytes.size(), headRef.auxiliaryIndex,
                headFile, head, true, false);
            const bool tailOk = decodeTrainCarLightMesh(
                tailBytes.data(), tailBytes.size(), tailRef.auxiliaryIndex,
                tailFile, tail, false, true);
            const bool midOk = decodeTrainCarLightMesh(
                headBytes.data(), headBytes.size(), headRef.auxiliaryIndex,
                headFile, middle, false, false);
            CHECK(headOk && head.parts.size() == 2,
                  "A00 head car emits exactly the two ff* light groups");
            CHECK(tailOk && tail.parts.size() == 2,
                  "A00 tail car emits exactly the two fb* light groups");
            CHECK(!midOk && middle.parts.empty(),
                  "a middle car emits no light groups at all");
            {
                // allEnds (the other trains: the host picks the end by the car's position in the train's car list): every group visible on at
                // least one end, tagged front (ff*, flag 0x2, bright curve) / rear (fb*, flag 0x4, dim curve) (__settrainattr 0x1b259c).
                TrainCarLightMesh both, asLast;
                decodeTrainCarLightMesh(headBytes.data(), headBytes.size(), headRef.auxiliaryIndex, headFile, both, false, false, true);
                decodeTrainCarLightMesh(headBytes.data(), headBytes.size(), headRef.auxiliaryIndex, headFile, asLast, false, true);
                size_t nFront = 0, nRear = 0;
                bool tagsOk = true;
                for (const auto& p : both.parts) {
                    (p.rear ? nRear : nFront) += 1;
                    if (p.rear == p.bright) tagsOk = false;   // rear = dim, front = bright
                }
                CHECK(nFront == head.parts.size() && nRear == asLast.parts.size() && nFront + nRear == both.parts.size(),
                      "allEnds keeps the front pair and the rear pair of a car");
                CHECK(tagsOk, "front groups take the bright curve, rear groups the dim one");
            }
            bool headBright = headOk;
            for (const auto& p : head.parts) if (!p.bright) headBright = false;
            bool tailDim = tailOk;
            for (const auto& p : tail.parts) if (p.bright) tailDim = false;
            CHECK(headBright, "the head car's groups take the bright curve");
            CHECK(tailDim, "the tail car's groups take the dim curve");
            if (headOk) {
                float bmin[3] = {1e9f, 1e9f, 1e9f}, bmax[3] = {-1e9f, -1e9f, -1e9f};
                for (size_t v = 0; v + 2 < head.xyz.size(); v += 3) {
                    for (int k = 0; k < 3; ++k) {
                        bmin[k] = std::min(bmin[k], head.xyz[v + k]);
                        bmax[k] = std::max(bmax[k], head.xyz[v + k]);
                    }
                }
                TrainCarAmsMesh headBody;
                decodeTrainCarAmsMesh(headBytes.data(), headBytes.size(),
                                      headRef.auxiliaryIndex, headBody, true,
                                      false);
                std::printf("  LIGHT-GEOM PROBE: local bbox along[%.3f,%.3f] "
                            "lat[%.3f,%.3f] up[%.3f,%.3f]; body alongSpan=%.3f "
                            "vs 2*trans.along=%.3f\n",
                            bmin[0], bmax[0], bmin[1], bmax[1], bmin[2],
                            bmax[2], headBody.alongSpan,
                            2.0f * head.parts[0].trans[0]);
                // The composition `world = trans + scale*local` is only right
                // if the light geometry is authored AT ITS OWN ORIGIN and
                // `objTransAbs` is what places it.  Measured: the fb/ff groups
                // straddle the origin (along -2.42..0.45), they are NOT
                // pre-placed at 9.84, so adding the translation is correct and
                // not a double offset.  Lock that, or a future decode change
                // could silently float the lights off the nose.
                CHECK(bmin[0] < 1.0f && bmax[0] < 2.0f,
                      "light-slot geometry is authored at its own origin");
                CHECK(head.parts[0].trans[0] > 9.0f,
                      "the head lights sit at the far end of the car body");
                CHECK(std::fabs(head.parts[0].trans[1]) > 0.5f,
                      "and off the centreline");
                CHECK(head.triangles.size() >= 3 && !head.xyz.empty(),
                      "the head light groups carry real geometry");
                std::printf("  A00 head lights: %zu groups, %zu tris, "
                            "slot0 trans=(%.3f, %.3f, %.3f)\n",
                            head.parts.size(), head.triangles.size() / 3,
                            head.parts[0].trans[0], head.parts[0].trans[1],
                            head.parts[0].trans[2]);
            }
        }
    }

    std::printf("  primary model=%zu bytes, alternate model=%zu bytes\n",
                a.modelStream.size(), b.modelStream.size());
    std::printf("  decoded train PDB records=%zu\n", cars.size());
    std::printf("\nRESULT: %s\n", failures == 0 ? "ALL PASS" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
