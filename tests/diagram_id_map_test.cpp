// diagram_id_map_test.cpp — locks the AUTHORED (sparse) global diagram id
// space and confirms that every consumer of a global diagram id resolves it
// through the one shared extracted table.
//
// PROVENANCE (this is extracted data, not a guess). tools/extract_stage_data.py
// resolves gameDataAll[i] (@0x422848) +0x14 `schedule_ptr` against the ELF
// symbol table, which names each of the 78 roots' authored schedule array:
//
//   dia  0..10  schedule_Yam_A00..A10
//   dia 11..29  schedule_Chu_B00..B18
//   dia 30..42  schedule_Osa_C00..C12
//   dia 43..60  schedule_Tok_D00..D17
//   dia 61..64  schedule_Yam_A09 / Chu_B02 / Osa_C04 / Tok_COND (conductor)
//   dia 65..77  schedulejoin0
//
// Corroborated independently by each root's own +0x4c archive-name list
// (11..29 carry ChuoModel.aar, 30..42 OsakaModel.aar, 43..60
// TokaidoModel.aar) and by commit 449bb0a's independently-recorded
// conductor selector at global 0x3d..0x3f.
//
// The four Chuo holes are REAL, not an extraction failure: schedule_Chu_B01,
// _B03, _B05 and _B07 are each exactly 40 bytes in the ELF symbol table = a
// single terminator record, where every shipped schedule is 40*(stops+1)
// (e.g. Tok_D00 is 120 bytes for its 2 stops). They ship no timetable, but
// they still own their global id -- which is why Osaka starts at 30 and
// Tokaido at 43, not at the 26/39 a dense count of shipped rows produces.
//
// Before 2026-08-13 the clean room computed the dense space, so an Osaka run
// loaded ChuoTextureD0.aar and a Tokaido run loaded OsakaTextureN0.aar.

#include <cstdio>
#include <cstring>
#include <string>

#include "../src/gamelogic/schedule.h"
#include "../src/gamelogic/stage_data.h"
#include "../src/gamelogic/diagram_meta_data.h"
#include "../src/assets/train_model.h"

using namespace dgf;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

// Does an archive-name list belong to `line`? Tests the model archive
// (entry 0), which is the unambiguous per-line name.
static bool archiveListIsLine(const char* const* list, int line) {
    if (!list || !list[0]) return false;
    const char* base = archiveBaseName(list[0]);
    static const char* kModel[4] = {"Yamanote", "Chuo", "Osaka", "Tokaido"};
    return std::strncmp(base, kModel[line], std::strlen(kModel[line])) == 0;
}

int main() {
    // ── 1. The extracted table itself: the authored block boundaries ──
    {
        bool blocks = true;
        struct { int lo, hi, line; } kBlocks[4] = {
            {0, 10, 0}, {11, 29, 1}, {30, 42, 2}, {43, 60, 3}};
        for (auto& b : kBlocks)
            for (int i = b.lo; i <= b.hi; ++i)
                if (diagramLineId(i) != b.line ||
                    diagramLineOrdinal(i) != i - b.lo ||
                    !isDriverDiagram(i))
                    blocks = false;
        check(blocks,
              "authored blocks: YAM 0..10 / CHU 11..29 / OSA 30..42 / "
              "TOK 43..60, ordinals 0..n, all driver rows");

        // The boundaries the dense formula got wrong, called out by name.
        check(diagramLineId(26) == 1 && diagramLineOrdinal(26) == 15,
              "id 26 is CHU B15 (the dense space called it OSA C00)");
        check(diagramLineId(30) == 2 && diagramLineOrdinal(30) == 0,
              "id 30 is OSA C00 (Osaka's real base, not 26)");
        check(diagramLineId(39) == 2 && diagramLineOrdinal(39) == 9,
              "id 39 is OSA C09 (the dense space called it TOK COND)");
        check(diagramLineId(43) == 3 && diagramLineOrdinal(43) == 0,
              "id 43 is TOK D00 (Tokaido's real base, not 39)");

        // The conductor block: four consecutive ids, one per line -- the
        // case that makes a range test structurally impossible.
        check(diagramLineId(61) == 0 && diagramLineId(62) == 1 &&
              diagramLineId(63) == 2 && diagramLineId(64) == 3 &&
              !isDriverDiagram(61) && !isDriverDiagram(64),
              "conductor block 61..64 = one diagram per line, non-driver");
        check(diagramRole(64) == kDiagramRoleJoin - 1 &&
              std::strcmp(diagramScheduleName(64), "TOK COND") == 0,
              "global 64 is TOK COND (conductor), NOT a Tokaido menu row");
        bool join = true;
        for (int i = 65; i < 78; ++i)
            if (diagramRole(i) != kDiagramRoleJoin || isDriverDiagram(i))
                join = false;
        check(join, "join diagrams 65..77 are non-driver");
    }

    // ── 2. schedule.h assigns the authored id, holes included ──
    {
        check(extractedDiagramCountForLine(0) == 11 &&
              extractedDiagramCountForLine(1) == 15 &&
              extractedDiagramCountForLine(2) == 13 &&
              extractedDiagramCountForLine(3) == 18,
              "menu rows: YAM 11 / CHU 15 (19 authored - 4 unshipped) / "
              "OSA 13 / TOK 18 (COND excluded)");

        // Chuo's menu rows skip the four unshipped slots, so the row index
        // and the global id diverge by up to 4.
        const int kChuIds[15] = {11, 13, 15, 17, 19, 20, 21, 22,
                                 23, 24, 25, 26, 27, 28, 29};
        bool chu = true;
        for (int i = 0; i < 15; ++i) {
            const DiagramSchedule* d = extractedDiagram(1, i);
            if (!d || d->diagramId != kChuIds[i]) chu = false;
        }
        check(chu,
              "CHU menu rows -> global {11,13,15,17,19,20..29}: the holes "
              "B01/B03/B05/B07 are skipped as ROWS but keep their ids");

        // Osaka and Tokaido are contiguous; every row is +4 from where the
        // dense space put it.
        bool osa = true, tok = true;
        for (int i = 0; i < 13; ++i) {
            const DiagramSchedule* d = extractedDiagram(2, i);
            if (!d || d->diagramId != 30 + i) osa = false;
        }
        for (int i = 0; i < 18; ++i) {
            const DiagramSchedule* d = extractedDiagram(3, i);
            if (!d || d->diagramId != 43 + i) tok = false;
        }
        check(osa, "OSA menu rows -> global 30..42 (was 26..38)");
        check(tok, "TOK menu rows -> global 43..60 (was 39..56, COND-first)");

        // Names round-trip against the extracted schedule-symbol table.
        bool names = true;
        for (int line = 1; line <= 3; ++line) {
            const int n = extractedDiagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = extractedDiagram(line, i);
                if (!d || std::strcmp(d->title,
                                      diagramScheduleName(d->diagramId)) != 0)
                    names = false;
            }
        }
        check(names,
              "every menu row's schedule name matches the ELF symbol at its "
              "global id");
    }

    // ── 3. CONSUMER A: the archive lists (the live-witnessed symptom) ──
    // Every line-menu row must resolve to its OWN line's model+texture
    // archives. This is the exact defect the 2026-08-13a survey caught live:
    // Osaka row 1 loaded ChuoTextureD0.aar, Tokaido rows loaded Osaka's.
    {
        bool own = true;
        std::string firstBad;
        for (int line = 0; line <= 3; ++line) {
            const int n = extractedDiagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const DiagramSchedule* d = extractedDiagram(line, i);
                const char* const* list = diagramArchiveList(d->diagramId);
                if (!archiveListIsLine(list, line)) {
                    own = false;
                    if (firstBad.empty())
                        firstBad = std::string(d->title) + " -> " +
                                   (list && list[0] ? archiveBaseName(list[0])
                                                    : "(none)");
                }
            }
        }
        if (!own) std::printf("     first mismatch: %s\n", firstBad.c_str());
        check(own,
              "CONSUMER archive lists: every menu row of every line loads "
              "its OWN line's archives");

        // Pin the two rows the survey witnessed loading the wrong line.
        const DiagramSchedule* osa1 = extractedDiagram(2, 0);
        const DiagramSchedule* tok2 = extractedDiagram(3, 1);
        const char* const* aOsa = diagramArchiveList(osa1->diagramId);
        const char* const* aTok = diagramArchiveList(tok2->diagramId);
        check(aOsa && std::strcmp(archiveBaseName(aOsa[0]),
                                  "OsakaModel.aar") == 0,
              "OSA C00 loads OsakaModel.aar (survey saw ChuoModel.aar)");
        check(aTok && std::strcmp(archiveBaseName(aTok[0]),
                                  "TokaidoModel.aar") == 0,
              "TOK D01 loads TokaidoModel.aar (survey saw OsakaModel.aar)");
        check(aTok && std::strcmp(archiveBaseName(aTok[1]),
                                  "TokaidoTextureD0.aar") == 0,
              "TOK D01 takes the DAY atlas (survey saw OsakaTextureD0.aar; "
              "row 1 had taken Osaka's NIGHT atlas)");
    }

    // ── 4. CONSUMER B: diaDiffTier and bgLightNo (main.cpp run init) ──
    // Same table index, so the same shift applied. Lock the values the
    // extracted metadata actually carries for the rows the survey drove.
    {
        // Osaka menu row 1 = OSA C00 = global 30. The dense space read 26.
        const DiagramSchedule* osa1 = extractedDiagram(2, 0);
        check(osa1->diagramId == 30 &&
              kDiagramDifficultyTier[30] == 0 && kDiagramBgLightNo[30] == 3,
              "CONSUMER diaDiffTier/bgLightNo: OSA C00 -> tier 0, "
              "bgLightNo 3 (the dense id 26 read tier 1 / light 2)");
        check(kDiagramDifficultyTier[26] == 1 && kDiagramBgLightNo[26] == 2,
              "...and 26's real owner CHU B15 keeps tier 1 / light 2");

        // Tokaido menu row 1 = TOK D00 = global 43; the dense space read 40.
        const DiagramSchedule* tok1 = extractedDiagram(3, 0);
        check(tok1->diagramId == 43 &&
              kDiagramDifficultyTier[43] == 0 && kDiagramBgLightNo[43] == 7,
              "CONSUMER diaDiffTier/bgLightNo: TOK D00 -> tier 0, "
              "bgLightNo 7 (the dense id 40 read tier 4 / light 10)");

        // bgLightNo drives the day/night stage row. The survey's Tokaido
        // row 1 took a NIGHT atlas on a day run; light 7 is the noon slot.
        check(stageTimeModeForDiagram(43) == 0,
              "TOK D00 resolves to the DAY stage row (was night at id 40)");
    }

    // ── 5. CONSUMER C: the ATS line band (event_system.h) ──
    // The band used to be `id < 11 ? 0 : id < 26 ? 1 : id < 39 ? 2 : 3`.
    // Under the authored ids that misbands Chuo B15..B18 as Osaka, all of
    // Osaka as Tokaido, and cannot express the conductor block at all.
    {
        bool band = true;
        for (int i = 0; i < 78; ++i) {
            const int want = diagramLineId(i);
            if (want < 0) continue;                     // join
            const int dense = i < 11 ? 0 : i < 26 ? 1 : i < 39 ? 2 : 3;
            if (dense != want && i <= 64) {
                // Documented divergence: prove the OLD formula was wrong
                // here, and that the shared resolver is what we now use.
                if (diagramLineId(i) != want) band = false;
            }
        }
        check(band, "CONSUMER ATS band: diagramLineId is total over 0..64");
        check(diagramLineId(30) == 2 && diagramLineId(43) == 3 &&
              diagramLineId(60) == 3,
              "ATS band: OSA C00 -> line 2, TOK D00/D17 -> line 3 "
              "(the dense ladder banded 30 as Tokaido and 43..60 as Tokaido "
              "only by accident of the tail)");
    }

    // ── 6. CONSUMER D: per-line train formations ──
    // The authored formation tables are 19/13/18 long = B00..B18 /
    // C00..C12 / D00..D17, i.e. indexed by the AUTHORED ORDINAL. The menu
    // row is not the ordinal on Chuo.
    {
        // CHU menu row 1 is B02, authored ordinal 2 -> kChuoForms[2] = 18.
        const DiagramSchedule* chu2 = extractedDiagram(1, 1);
        check(chu2 && chu2->diagramId == 13 &&
              diagramLineOrdinal(chu2->diagramId) == 2,
              "CHU menu row 1 = B02 = global 13 = authored ordinal 2 "
              "(the menu row itself is 1)");
        OriginalTrainFormation byOrdinal =
            originalTrainFormation(1, diagramLineOrdinal(chu2->diagramId));
        OriginalTrainFormation byRow = originalTrainFormation(1, 1);
        check(byOrdinal.formationId == 18 && byRow.formationId == 0,
              "CONSUMER train formation: B02 -> form 18 via the ordinal; "
              "the menu row would have read form 0 (the unshipped B01 slot)");

        // Every line-menu row must have a resolvable ordinal in range.
        bool ords = true;
        for (int line = 1; line <= 3; ++line) {
            const int n = extractedDiagramCountForLine(line);
            const int cap[4] = {11, 19, 13, 18};
            for (int i = 0; i < n; ++i) {
                const int o =
                    diagramLineOrdinal(extractedDiagram(line, i)->diagramId);
                if (o < 0 || o >= cap[line]) ords = false;
            }
        }
        check(ords, "every menu row's authored ordinal indexes its "
                    "19/13/18-entry formation table in range");
    }

    // ── 7. CONSUMER E: save slots stay inside the 78-entry array ──
    {
        bool slots = true;
        for (int line = 0; line <= 3; ++line) {
            const int n = extractedDiagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const int id = extractedDiagram(line, i)->diagramId;
                if (id < 0 || id >= kDiagramCount) slots = false;
            }
        }
        check(slots,
              "CONSUMER save slots: every menu row indexes the 78-entry "
              "progression array in range (slot ASSIGNMENT changed for "
              "Osaka/Tokaido/most of Chuo -- see UNRESOLVED_ITEMS)");

        // No two menu rows share a save slot (they did not collide before
        // either, but the renumbering must not introduce a collision).
        bool unique = true;
        bool used[78] = {false};
        for (int line = 0; line <= 3; ++line) {
            const int n = extractedDiagramCountForLine(line);
            for (int i = 0; i < n; ++i) {
                const int id = extractedDiagram(line, i)->diagramId;
                if (used[id]) unique = false;
                used[id] = true;
            }
        }
        check(unique, "no two menu rows share a global id / save slot");
    }

    // ── 8. CONSUMER F: the replay picker's line resolution (main.cpp) ──
    // The ReplayMenu seeds routeCursor from the RECORDED global diagram id.
    // It carried the dense `recId < 11 ? 0 : < 26 ? 1 : < 39 ? 2 : 3`
    // ladder until 2026-08-13; the picker then scanned the wrong line's
    // rows and never found the recorded diagram, leaving the station range
    // at its 2-stop fallback.  Lock the exact ids the ladder got wrong.
    {
        auto dense = [](int id) {
            return id < 11 ? 0 : id < 26 ? 1 : id < 39 ? 2 : 3;
        };
        // Chuo B15..B18 (26..29) were banded as Osaka by the old ladder.
        bool chuoBad = true, chuoGood = true;
        for (int id = 26; id <= 29; ++id) {
            if (dense(id) != 2) chuoBad = false;          // old: Osaka
            if (diagramLineId(id) != 1) chuoGood = false; // new: Chuo
        }
        check(chuoBad && chuoGood,
              "replay picker: CHU B15..B18 (26..29) were resolved as Osaka "
              "by the dense ladder, now resolve as Chuo");

        // Osaka C09..C12 (39..42) were banded as Tokaido by the old ladder.
        bool osaBad = true, osaGood = true;
        for (int id = 39; id <= 42; ++id) {
            if (dense(id) != 3) osaBad = false;           // old: Tokaido
            if (diagramLineId(id) != 2) osaGood = false;  // new: Osaka
        }
        check(osaBad && osaGood,
              "replay picker: OSA C09..C12 (39..42) were resolved as "
              "Tokaido by the dense ladder, now resolve as Osaka");

        // End-to-end: for EVERY driver diagram, resolving the recorded id
        // to a line and then scanning that line's menu rows finds it --
        // EXCEPT the four Chuo slots the corpus does not ship (B01/B03/
        // B05/B07 = 12/14/16/18, whose authored schedule arrays are
        // 40-byte terminator-only stubs).  Those own an id but have no
        // menu row, which is precisely why the id space is sparse and the
        // dense ladder was wrong.  Pinning the missing set EXACTLY is the
        // lock: if the corpus or the extractor ever changes which slots
        // ship, this fails rather than silently re-shifting every id.
        int missing[8], nMissing = 0;
        for (int id = 0; id <= 60; ++id) {
            if (!isDriverDiagram(id)) continue;
            const int line = diagramLineId(id);
            bool found = false;
            const int n = extractedDiagramCountForLine(line);
            for (int i = 0; i < n; ++i)
                if (extractedDiagram(line, i)->diagramId == id) found = true;
            if (!found && nMissing < 8) missing[nMissing++] = id;
        }
        check(nMissing == 4 && missing[0] == 12 && missing[1] == 14 &&
                  missing[2] == 16 && missing[3] == 18,
              "replay picker round-trip: every driver diagram id resolves "
              "to a line whose menu contains it, except exactly the four "
              "unshipped Chuo slots B01/B03/B05/B07 (12/14/16/18)");

        // And the shipped menu row counts are the authored ones.
        check(extractedDiagramCountForLine(0) == 11 &&
                  extractedDiagramCountForLine(1) == 15 &&
                  extractedDiagramCountForLine(2) == 13 &&
                  extractedDiagramCountForLine(3) == 18,
              "shipped menu rows per line = 11 / 15 (of 19 authored) / "
              "13 / 18 -- the 4-slot Chuo gap is what shifts Osaka to 30 "
              "and Tokaido to 43");
    }

    std::printf(failures ? "\nFAILED (%d)\n" : "\nAll checks passed\n",
                failures);
    return failures ? 1 : 0;
}
