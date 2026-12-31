// tests/train_sign_test.cpp - the destination-sign (`zz`) copy selection of __settrainobjlink (0x1b2478).
//
// The rule under test (assets/train_model.h trainSignLinks): per link record of the car type (cTD = the car's trainmdl row; the records are the
// trainmdlattr table of the row, sorted by type tag by initTrainMdlTable 0x1b5a20): bank 0 (flags 0x20000) links ordinal waynoA + r7 when
// cTD+0x10 != 0 (r7 = the record's authored index), bank 1 (0x40000) links cTD+0x10 + r7 + waynoB when cTD+0x14 != 0, bank 2 (0x80000)
// links cTD+0x10 + r7 + cTD+0x14 + pattern when cTD+0x18 != 0, r7 carrying over from the bank-0 record.
//
// The check is made against an independent literal transcription of the decompiled __settrainobjlink / initTrainMdlTable (Ghidra and Binary
// Ninja pseudo-C), run on the ELF's own data when the ELF is reachable (DGF_ELF, default the dev host's dgf, ~/dgf_orig_run/dgf on the lane):
// every one of the 26 link tables, every one of the 514 trainmdl rows (its three bank counts and attr index), a sweep of (waynoA, waynoB,
// pattern), and the generated train_tables.h against the ELF. The archive half (DGF_DATA_DIR) checks that the sign parts of every car slot sit
// at the ordinals the rule produces and that the decoder draws the selected copy (Tokaido 48's ZZ03).
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/train_formation.h"
#include "assets/train_model.h"
#include "gamelogic/taikou_run.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace dgf;

static int g_fails = 0, g_checks = 0, g_skipped = 0;
static void Check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
}

// ───────────────────────────── the ELF ─────────────────────────────
struct Elf {
    std::vector<uint8_t> blob;
    struct Seg { uint32_t va, off, filesz; };
    std::vector<Seg> segs;
    bool load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        blob.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (blob.size() < 0x34 || std::memcmp(blob.data(), "\x7f" "ELF", 4) != 0) return false;
        uint32_t phoff;
        uint16_t phentsize, phnum;
        std::memcpy(&phoff, &blob[0x1c], 4);
        std::memcpy(&phentsize, &blob[0x2a], 2);
        std::memcpy(&phnum, &blob[0x2c], 2);
        for (unsigned i = 0; i < phnum; ++i) {
            const uint8_t* ph = &blob[phoff + i * phentsize];
            uint32_t type, off, va, filesz;
            std::memcpy(&type, ph, 4);
            std::memcpy(&off, ph + 4, 4);
            std::memcpy(&va, ph + 8, 4);
            std::memcpy(&filesz, ph + 16, 4);
            if (type == 1) segs.push_back({va, off, filesz});
        }
        return !segs.empty();
    }
    uint32_t u32(uint32_t va) const {
        for (const Seg& s : segs)
            if (va >= s.va && va + 4 <= s.va + s.filesz) {
                uint32_t v;
                std::memcpy(&v, &blob[s.off + (va - s.va)], 4);
                return v;
            }
        std::fprintf(stderr, "ELF: VA %#x not file backed\n", va);
        std::abort();
    }
};

// ──────────────── literal transcriptions of the decompiled functions ────────────────
// A runtime link table: 0x10-byte records {typeTag, flags, rank, authoredIdx}, sorted by rank (initTrainMdlTable 0x1b5a20).
struct RtRec { int32_t tag; uint32_t flags; int32_t rank; int32_t idx; };

// initTrainMdlTable 0x1b5a20, the per-table part, as in the Ghidra decompile (rank loop with `99` start and strict `<`), then shellSort by rank.
static std::vector<RtRec> refInitTable(const std::vector<std::pair<int, uint32_t>>& authored) {
    std::vector<RtRec> r;
    for (const auto& a : authored) r.push_back({a.first, a.second, 0, -1});     // `piVar4[3] = -1`
    const int n = static_cast<int>(r.size());
    int iVar9 = 0;
    for (int iVar1 = 0; iVar1 != n; ++iVar1) {
        int iVar12 = 99;
        for (int iVar3 = 0; iVar3 != n; ++iVar3) {
            if (r[static_cast<size_t>(iVar3)].idx < 0) {
                const int iVar8 = r[static_cast<size_t>(iVar3)].tag;
                if (iVar8 < iVar12) { iVar12 = iVar8; iVar9 = iVar3; }
            }
        }
        r[static_cast<size_t>(iVar9)].rank = iVar1;
        r[static_cast<size_t>(iVar9)].idx = iVar9;
    }
    std::sort(r.begin(), r.end(), [](const RtRec& a, const RtRec& b) { return a.rank < b.rank; });   // ___sort 0x1b5a10: swap when a.rank > b.rank
    return r;
}

struct RefCall { int ordinal; bool plain; };
// __settrainobjlink 0x1b2478, the record walk of the Ghidra decompile (the objLinkPdb calls only). `unaffR7` starts as a poison value: no
// table may reach a bank-1 / bank-2 record before a bank-0 record (checked separately: the poison would show up as a wrong ordinal).
static std::vector<RefCall> refSetTrainObjLink(const std::vector<RtRec>& rec, int bank0, int bank1, int bank2, int waynoA, int waynoB, int pattern) {
    std::vector<RefCall> calls;
    int unaffR7 = 0x40000000;
    for (size_t u = 0; u < rec.size(); ++u) {
        const uint32_t uVar7 = rec[u].flags;
        if ((uVar7 & 0xe0000) == 0) { calls.push_back({rec[u].idx, true}); continue; }
        int iVar2 = 0;
        bool link = false;
        if ((uVar7 & 0x20000) == 0) {
            if (static_cast<int32_t>(uVar7 << 0xd) < 0) {
                if (bank1 != 0) { iVar2 = bank0 + unaffR7 + waynoB; link = true; }
            } else if (bank2 != 0) {
                iVar2 = bank0 + unaffR7 + bank1 + pattern;
                link = true;
            }
        } else {
            unaffR7 = rec[u].idx;
            if (bank0 != 0) { iVar2 = waynoA + unaffR7; link = true; }
        }
        if (link) calls.push_back({iVar2, false});
    }
    return calls;
}

static std::string dataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* candidates[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : candidates) {
        std::ifstream probe(std::string(c) + "/Tok11_1.aar", std::ios::binary);
        if (probe) return c;
    }
    return {};
}
static std::string elfPath() {
    if (const char* env = std::getenv("DGF_ELF")) return env;
    const char* candidates[] = {"$HOME/code/dgtyp3zzzz.tar/dgf", "$HOME/dgf_orig_run/dgf"};
    for (const char* c : candidates) {
        std::ifstream probe(c, std::ios::binary);
        if (probe) return c;
    }
    return {};
}

static std::vector<uint8_t> readAarFile(const std::string& dir, const std::string& name) {
    std::ifstream f(dir + "/" + name, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.size() > 4 && std::memcmp(raw.data(), "ALLZ", 4) == 0) raw = allzDecompress(raw.data(), raw.size());
    return raw;
}

// ALAR entry names mix the case of the sign part: `Tok11_1S00_ZZ00_0.ams`, `Yam15_1S02_zz10_0.ams`
static bool endsWithNoCase(const std::string& name, const std::string& suffix) {
    return name.size() > suffix.size() && trainCarAmsPartLower(name.substr(name.size() - suffix.size())) == trainCarAmsPartLower(suffix);
}

// The vertex UV pairs (u16 pairs as read) of one ALAR entry's mesh blocks.
static std::set<std::pair<int, int>> entryUvSet(const std::vector<uint8_t>& aar, const ArchiveEntry& e) {
    std::set<std::pair<int, int>> out;
    const std::vector<uint8_t> payload = extractAlarEntry(aar.data(), aar.size(), e);
    const AmsResource res = parseAmsResource(payload.data(), payload.size());
    for (const auto& b : res.blocks) {
        const AmsCarMesh m = decodeAmsV10CarMesh(b.raw.data(), b.raw.size());
        for (int v = 0; v < m.vertexCount; ++v)
            out.insert({static_cast<int>(std::lround(m.uv[2 * v] * 4096.0f)), static_cast<int>(std::lround(m.uv[2 * v + 1] * 4096.0f))});
    }
    return out;
}

// The UV pairs of the sign span(s) of a decoded car mesh (spans whose part is a sign part).
static std::vector<std::set<std::pair<int, int>>> signSpanUvs(const TrainCarAmsMesh& mesh) {
    std::vector<std::set<std::pair<int, int>>> out;
    for (const auto& sp : mesh.spans) {
        if (!trainCarAmsPartIsSign(sp.part)) continue;
        std::set<std::pair<int, int>> s;
        for (int t = sp.first; t < sp.first + sp.count; ++t) {
            const int v = mesh.triangles[static_cast<size_t>(t)];
            s.insert({static_cast<int>(std::lround(mesh.uv[2 * static_cast<size_t>(v)] * 4096.0f)),
                      static_cast<int>(std::lround(mesh.uv[2 * static_cast<size_t>(v) + 1] * 4096.0f))});
        }
        out.push_back(std::move(s));
    }
    return out;
}

static bool sameMesh(const TrainCarAmsMesh& a, const TrainCarAmsMesh& b) {
    return a.xyz == b.xyz && a.uv == b.uv && a.shade == b.shade && a.triangles == b.triangles && a.underframe == b.underframe &&
           a.bodyIndexCount == b.bodyIndexCount && a.spans.size() == b.spans.size() && a.partCount == b.partCount;
}

int main() {
    // ───────── 1. the generated tables: shape facts the rule relies on ─────────
    Check(std::size(kTrainLinkTables) == 26 && std::size(kTrainLinkCounts) == 26, "26 link tables (trainmdlattr 0x425048..0x4250ac)");
    for (int t = 0; t < 26; ++t) {
        const TrainLinkRec* r = kTrainLinkTables[t];
        const int n = kTrainLinkCounts[t];
        const std::string tn = "table " + std::to_string(t);
        Check(n >= 2 && r[0].tag == 1 && r[0].flags == 1u, tn + ": record 0 is `b` (tag 1, flags 1): the ordinal base of the sign parts");
        int banks[3] = {0, 0, 0};
        int firstBank0 = -1, firstBankN = -1;
        for (int i = 0; i < n; ++i) {
            if (r[i].tag == 14) { ++banks[0]; Check(r[i].flags == 0x28000u, tn + ": tag 14 = flags 0x28000"); firstBank0 = i; }
            if (r[i].tag == 15) { ++banks[1]; Check(r[i].flags == 0x48000u, tn + ": tag 15 = flags 0x48000"); if (firstBankN < 0) firstBankN = i; }
            if (r[i].tag == 16) { ++banks[2]; Check(r[i].flags == 0x88000u, tn + ": tag 16 = flags 0x88000"); if (firstBankN < 0) firstBankN = i; }
            if (r[i].tag < 14) Check((r[i].flags & 0xe0000u) == 0, tn + ": tags below 14 are plain links");
            Check((r[i].flags & 0xe0000u) == 0 || r[i].tag >= 14, tn + ": a bank flag only on tags 14..16");
        }
        Check(banks[0] <= 1 && banks[1] <= 1 && banks[2] <= 1, tn + ": at most one record per bank");
        if (banks[1] + banks[2] > 0) Check(banks[0] == 1, tn + ": bank 1 / 2 records come with a bank-0 record (r7 is never the caller's stale value)");
        // the tags are ascending in authored order for 14 < 15 < 16, so the sorted walk meets bank 0 first
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                if (r[i].tag >= 14 && r[j].tag >= 14) Check(r[i].tag < r[j].tag, tn + ": bank records are in ascending tag order");
        (void)firstBank0; (void)firstBankN;
    }

    // ───────── 2. the rule against the literal transcription, on the ELF's own data ─────────
    Elf elf;
    const std::string ep = elfPath();
    const bool haveElf = !ep.empty() && elf.load(ep);
    if (!haveElf) { std::printf("[SKIP] no ELF (DGF_ELF): the rule is checked against the generated header tables only\n"); ++g_skipped; }

    // The runtime tables: from the ELF when present, else from the header.
    std::vector<std::vector<RtRec>> rt(26);
    for (int t = 0; t < 26; ++t) {
        std::vector<std::pair<int, uint32_t>> authored;
        if (haveElf) {
            const uint32_t ptr = elf.u32(0x425048u + 4u * static_cast<uint32_t>(t));
            for (uint32_t o = ptr;; o += 16) {
                const int32_t tag = static_cast<int32_t>(elf.u32(o));
                if (tag < 0) break;
                authored.push_back({tag, elf.u32(o + 4)});
                Check(elf.u32(o + 8) == 0 && elf.u32(o + 12) == 0, "ELF link record rank / authoredIdx words are zero (filled at run time)");
            }
            // the generated header is a verbatim copy
            bool same = static_cast<int>(authored.size()) == kTrainLinkCounts[t];
            for (size_t i = 0; same && i < authored.size(); ++i)
                same = authored[i].first == kTrainLinkTables[t][i].tag && authored[i].second == kTrainLinkTables[t][i].flags;
            Check(same, "train_tables.h link table " + std::to_string(t) + " == the ELF's (trainmdlattr[" + std::to_string(t) + "])");
        } else {
            for (int i = 0; i < kTrainLinkCounts[t]; ++i) authored.push_back({kTrainLinkTables[t][i].tag, kTrainLinkTables[t][i].flags});
        }
        rt[static_cast<size_t>(t)] = refInitTable(authored);
    }
    // the sorted order has the bank records last and ascending (what trainSignLinks' insertion sort must reproduce)
    for (int t = 0; t < 26; ++t) {
        const auto& r = rt[static_cast<size_t>(t)];
        for (size_t i = 1; i < r.size(); ++i) Check(r[i - 1].tag <= r[i].tag, "sorted table " + std::to_string(t) + " ascends by tag");
    }

    int rowsChecked = 0, linksSeen = 0;
    std::map<int, int> attrUse;
    for (const TrainMdlRow& row : kTrainMdl) {
        if (haveElf) {
            // the generated row == the ELF row at its VA (+0x00 id, +0x08 aux, +0x0c file, +0x10 / +0x14 / +0x18 banks, +0x1c attr)
            const uint32_t va = 0x5715f4u + 0xb4u * static_cast<uint32_t>(&row - kTrainMdl);
            const bool same = static_cast<int>(elf.u32(va)) == row.id && static_cast<int>(elf.u32(va + 8)) == row.aux &&
                              static_cast<int>(elf.u32(va + 0xc)) == row.file && static_cast<int>(elf.u32(va + 0x10)) == row.bank0 &&
                              static_cast<int>(elf.u32(va + 0x14)) == row.bank1 && static_cast<int>(elf.u32(va + 0x18)) == row.bank2 &&
                              static_cast<int>(elf.u32(va + 0x1c)) == row.attr;
            Check(same, "trainmdl row " + std::to_string(row.id) + " (ids, banks, attr) == the ELF row");
        }
        Check(row.attr >= 0 && row.attr < 26, "trainmdl attr index in range");
        ++attrUse[row.attr];
        const std::vector<RtRec>& rec = rt[static_cast<size_t>(row.attr)];
        static const int kWay[] = {0, 1, 2, 3, 4, 7, 12};
        for (int wa : kWay)
            for (int wb : kWay)
                for (int pat : {0, 1}) {
                    std::vector<RefCall> ref = refSetTrainObjLink(rec, row.bank0, row.bank1, row.bank2, wa, wb, pat);
                    std::vector<int> want;
                    for (const RefCall& c : ref)
                        if (!c.plain) want.push_back(c.ordinal);
                    TrainSignLink got[3];
                    const int n = trainSignLinks(row, wa, wb, pat, got);
                    bool ok = n == static_cast<int>(want.size());
                    for (int i = 0; ok && i < n; ++i) ok = got[i].ordinal == want[static_cast<size_t>(i)];
                    linksSeen += n;
                    if (!ok)
                        Check(false, "trainSignLinks == the decompile transcription: model " + std::to_string(row.id) + " attr " + std::to_string(row.attr) +
                                         " wayno " + std::to_string(wa) + "/" + std::to_string(wb) + " pattern " + std::to_string(pat));
                    else
                        Check(true, "rule");
                }
        ++rowsChecked;
    }
    std::printf("rule checked on %d trainmdl rows (%zu attr tables used), %d sign links compared\n", rowsChecked, attrUse.size(), linksSeen);
    Check(rowsChecked == 514, "all 514 trainmdl rows");
    Check(attrUse.size() == 26, "all 26 link tables are used by some trainmdl row");
    // no shipped row has a bank-2 count: the pattern words (which are 0 in every trainform row) never matter
    bool anyBank2 = false;
    for (const TrainMdlRow& row : kTrainMdl) anyBank2 = anyBank2 || row.bank2 != 0;
    Check(!anyBank2, "no trainmdl row has bank 2 (the per-car pattern word of the bank-2 rule is unused)");

    // hand-checked values (decompile arithmetic): model 138 (head car of the Tokaido form 28, attr 1, bank0 4, zz record at authored index 14),
    // model 140 (middle car, attr 18, bank0 4, zz at 5), model 320 (Chu26_1 head: attr 5, bank0 2, bank1 8, zz at 14), model 360 (Chu29_1:
    // attr 7, bank0 4, bank1 4, zz at 15); a row with bank 1 only (attr 20: bank0 0, bank1 2 or 4, zz at 5).
    {
        const TrainMdlRow* m138 = originalTrainMdlRow(138);
        const TrainMdlRow* m140 = originalTrainMdlRow(140);
        const TrainMdlRow* m320 = originalTrainMdlRow(320);
        const TrainMdlRow* m360 = originalTrainMdlRow(360);
        Check(m138 && m138->attr == 1 && m138->bank0 == 4 && m138->bank1 == 0, "model 138: attr 1, 4 bank-0 copies");
        Check(m140 && m140->attr == 18 && m140->bank0 == 4, "model 140: attr 18, 4 bank-0 copies");
        TrainSignSelect s = trainSignSelectFor(*m138, 3, 3);
        Check(s.count == 1 && s.ordinal[0] == 14 + 3, "model 138, waynoA 3 -> ordinal 17 (ZZ03 of the 14-record end-car type)");
        s = trainSignSelectFor(*m138, 0, 0);
        Check(s.count == 1 && s.ordinal[0] == 14, "model 138, waynoA 0 -> ordinal 14 (ZZ00)");
        s = trainSignSelectFor(*m140, 3, 3);
        Check(s.count == 1 && s.ordinal[0] == 5 + 3, "model 140, waynoA 3 -> ordinal 8 (ZZ03 of the 6-record intermediate type)");
        s = trainSignSelectFor(*m320, 1, 3);
        Check(s.count == 2 && s.ordinal[0] == 14 + 1 && s.ordinal[1] == 2 + 14 + 3, "model 320 (2 + 8 copies), wayno 1/3 -> ordinals 15 and 19");
        s = trainSignSelectFor(*m360, 2, 1);
        Check(s.count == 2 && s.ordinal[0] == 15 + 2 && s.ordinal[1] == 4 + 15 + 1, "model 360 (4 + 4 copies), wayno 2/1 -> ordinals 17 and 20");
        // The original's Yamanote trace (lane gld5, frame 2098: the oncoming train of the Osaki departure, A1 row 0 = form 130, waynoA 10, 11 cars
        // 180 182 183 184 182 183 185 182 183 185 181): its colour-1.5 sign draws equal the Yam15_1 copy ZZ10 on 9 cars (slots 0, 1, 2, 3, 4) and the
        // two cars of model 185 (bank 0 count 0) draw NO sign.
        const TrainMdlRow* m182 = originalTrainMdlRow(182);
        const TrainMdlRow* m185 = originalTrainMdlRow(185);
        Check(m182 && m182->bank0 == 13 && m182->attr == 18 && m185 && m185->bank0 == 0 && m185->attr == 18, "Yamanote form 130: 13 copies on the 182 type, none on 185");
        s = trainSignSelectFor(*m182, 10, 10);
        Check(s.count == 1 && s.ordinal[0] == 5 + 10, "model 182, waynoA 10 -> ordinal 15 (ZZ10)");
        Check(trainSignSelectFor(*m185, 10, 10).count == 0, "model 185 (bank 0 count 0): no sign link at all (the original's trace draws none on those two cars)");
        bool bank1Only = false;
        for (const TrainMdlRow& row : kTrainMdl) {
            if (row.bank0 != 0 || row.bank1 == 0) continue;
            bank1Only = true;
            const TrainSignSelect b = trainSignSelectFor(row, 2, 1);
            // bank 0 links nothing (count 0), bank 1 = 0 + r7 + waynoB; r7 comes from the bank-0 record of the table
            int zzIdx = -1;
            for (int i = 0; i < kTrainLinkCounts[row.attr]; ++i)
                if (kTrainLinkTables[row.attr][i].tag == 14) zzIdx = i;
            Check(b.count == 1 && b.ordinal[0] == zzIdx + 1, "bank-1-only model " + std::to_string(row.id) + ": ordinal = r7 + waynoB (waynoA is not used)");
        }
        Check(bank1Only, "the tables hold bank-1-only models (Chuo, Tokaido)");
    }

    // taikou: two trains of one formation with different signs get two decoded sets; (0, 0) keys the plain form id
    {
        Check(tkrun::setKey(28, 0, 0) == 28, "setKey(form, 0, 0) == form");
        Check(tkrun::setKey(28, 3, 3) != tkrun::setKey(28, 0, 0) && tkrun::setKey(28, 3, 3) != tkrun::setKey(28, 2, 3) &&
                  tkrun::setKey(28, 3, 3) != tkrun::setKey(29, 3, 3),
              "setKey separates the (form, waynoA, waynoB) combinations");
    }

    // ───────── 3. the archives ─────────
    const std::string dir = dataDir();
    if (dir.empty()) {
        std::printf("[SKIP] no Data directory (DGF_DATA_DIR): the archive half is not run\n");
        ++g_skipped;
    } else {
        // 3a. the sign parts of every car slot sit at ordinals zzIdx.. (the rule's ordinals are the parts' MeshID ordinals)
        std::map<std::string, std::vector<uint8_t>> aars;
        std::map<std::string, std::vector<ArchiveEntry>> entries;
        auto getAar = [&](const std::string& name) -> const std::vector<uint8_t>* {
            auto it = aars.find(name);
            if (it == aars.end()) {
                std::vector<uint8_t> raw = readAarFile(dir, name);
                if (raw.empty()) return nullptr;
                it = aars.emplace(name, std::move(raw)).first;
                entries[name] = loadAlar(it->second.data(), it->second.size());
            }
            return &it->second;
        };
        std::set<int> inconsistent;       // models whose archive slot does not follow the rule's ordinals
        std::vector<std::string> notes;
        int slotsChecked = 0;
        for (const TrainMdlRow& row : kTrainMdl) {
            const OriginalTrainModelReference ref = originalTrainModel(row.id);
            if (!ref.valid() || getAar(ref.archiveName) == nullptr) continue;
            const std::vector<ArchiveEntry>& es = entries[ref.archiveName];
            const int slot = resolveTrainCarAmsSlot(es, ref.auxiliaryIndex);
            bool haveB = false;
            uint32_t bId = 0;
            std::vector<std::pair<int, std::string>> signs;   // (ordinal, name)
            std::set<std::string> allParts;
            for (const ArchiveEntry& e : es) {
                int s = -1;
                std::string part;
                if (!parseTrainCarAmsName(e.name, s, part) || s != slot) continue;
                allParts.insert(part);
                if (trainCarAmsPartLower(part) == "b") { haveB = true; bId = e.id; }
            }
            if (!haveB) { inconsistent.insert(row.id); notes.push_back("model " + std::to_string(row.id) + ": no `b` part in slot"); continue; }
            ++slotsChecked;
            for (const ArchiveEntry& e : es) {
                int s = -1;
                std::string part;
                if (!parseTrainCarAmsName(e.name, s, part) || s != slot) continue;
                if (trainCarAmsPartIsSign(trainCarAmsPartLower(part))) signs.push_back({static_cast<int32_t>(e.id - bId) / 2, part});
            }
            std::sort(signs.begin(), signs.end());
            int zzIdx = -1;
            for (int i = 0; i < kTrainLinkCounts[row.attr]; ++i)
                if (kTrainLinkTables[row.attr][i].tag == 14) zzIdx = i;
            const int want = row.bank0 + row.bank1 + row.bank2;
            bool ok = true;
            if (zzIdx < 0) ok = false;      // banks (if any) without a type-14 record: nothing is ever linked
            else {
                ok = static_cast<int>(signs.size()) == want;
                for (size_t i = 0; ok && i < signs.size(); ++i) ok = signs[i].first == zzIdx + static_cast<int>(i);
            }
            if (!ok && !(zzIdx < 0 && want == 0 && signs.empty())) {
                inconsistent.insert(row.id);
                std::string n = "model " + std::to_string(row.id) + " (" + ref.archiveName + " slot " + std::to_string(slot) + ", attr " + std::to_string(row.attr) +
                                ", banks " + std::to_string(row.bank0) + "/" + std::to_string(row.bank1) + "/" + std::to_string(row.bank2) + ", zz record " +
                                std::to_string(zzIdx) + "): sign parts";
                for (const auto& sg : signs) n += " " + sg.second + "@" + std::to_string(sg.first);
                notes.push_back(n);
            }
        }
        std::printf("archive slots checked: %d; models whose slot does not follow the link table's ordinals / bank counts: %zu\n", slotsChecked, inconsistent.size());
        for (const std::string& n : notes) std::printf("  [note] %s\n", n.c_str());
        // The exceptions are PINNED (the 2026-11-10 audit): archive slots whose sign parts do not follow the row's link table / bank counts. A new
        // entry (or a vanished one) must be looked at. Every one is a car type no formation of a normal diagram draws or an authoring mismatch the
        // rule cannot decide:
        //   127  Yam10_3 aux 5: the archive has no such slot (the car type is in no trainform row)
        //   375  Chu29_1b slot 1: attr 18 puts the sign record at ordinal 5, the slot holds its signs at 15..22 (the attr 7 layout of a head car); the
        //        original would link ordinal 5 + waynoA (a non-sign part): UNCONFIRMED, the decode draws no sign for it
        //   393  Tok31_2 slot 2: two sign copies, bank 0 count 1 (one copy is never selected)
        //   414, 420  Tok32_1_1b (slots S01..S07, resolveTrainCarAmsSlot): slot 1 holds no sign part although the rows count 2
        //   426  Tok32_1_2 slot 0 / 457, 462  Tok33_2_x slot 0: the table (attr 10 / 14) has no type-14 record: nothing is ever linked
        //   463, 465, 466  Tok33_2_2: bank 0 count 2, the slot holds one sign copy (waynoA 1 would link a missing part)
        const std::set<int> pinned = {127, 375, 393, 414, 420, 426, 457, 462, 463, 465, 466};
        std::string diff;
        for (int m : inconsistent) if (!pinned.count(m)) diff += " +" + std::to_string(m);
        for (int m : pinned) if (!inconsistent.count(m)) diff += " -" + std::to_string(m);
        Check(diff.empty(), "the set of models whose archive slot breaks the ordinal rule equals the pinned audit set (differences:" + diff + ")");
        Check(slotsChecked >= 480, "at least 480 of the 514 trainmdl rows have a readable archive slot");

        // 3b. the decoder: Tokaido 48's other train, formation 28 (138 140 139 138 141 140 139, archive Tok11_1): the original's GL trace
        // (orig_t48g frame 4514) draws the sign copy ZZ03 on every car (UV lists equal vertex for vertex), i.e. waynoA = 3.
        const std::vector<uint8_t>* tok = getAar("Tok11_1.aar");
        Check(tok != nullptr, "Tok11_1.aar readable");
        if (tok != nullptr) {
            const std::vector<ArchiveEntry>& es = entries["Tok11_1.aar"];
            auto copyUv = [&](int slot, int copy) {
                char nm[64];
                std::snprintf(nm, sizeof(nm), "S%02d_ZZ%02d_0.ams", slot, copy);
                for (const ArchiveEntry& e : es)
                    if (endsWithNoCase(e.name, nm))
                        return entryUvSet(*tok, e);
                return std::set<std::pair<int, int>>();
            };
            for (int slot = 0; slot < 4; ++slot)
                for (int a = 1; a < 4; ++a) Check(copyUv(slot, a) != copyUv(slot, 0), "Tok11_1 slot " + std::to_string(slot) + ": ZZ0" + std::to_string(a) + " has other UVs than ZZ00");
            const int models[7] = {138, 140, 139, 138, 141, 140, 139};
            for (int wa = 0; wa < 4; ++wa) {
                for (int car = 0; car < 7; ++car) {
                    const TrainMdlRow* row = originalTrainMdlRow(models[car]);
                    const TrainSignSelect sel = trainSignSelectFor(*row, wa, wa);
                    TrainCarAmsMesh m;
                    const bool first = car == 0, last = car == 6;
                    const bool ok = decodeTrainCarAmsMesh(tok->data(), tok->size(), row->aux, m, first, last, /*bodyFirst=*/true, 0, &sel);
                    Check(ok, "decode car " + std::to_string(car));
                    const auto uvs = signSpanUvs(m);
                    Check(uvs.size() == 1 && uvs[0] == copyUv(row->aux, wa),
                          "formation 28 car " + std::to_string(car) + " (model " + std::to_string(models[car]) + ", slot " + std::to_string(row->aux) + ") at waynoA " +
                              std::to_string(wa) + " draws exactly the UVs of ZZ0" + std::to_string(wa));
                    // the sign stays inside the body prefix (the other trains draw that prefix)
                    bool inPrefix = true;
                    for (const auto& sp : m.spans)
                        if (trainCarAmsPartIsSign(sp.part)) inPrefix = inPrefix && sp.first + sp.count <= m.bodyIndexCount;
                    Check(inPrefix, "the sign span lies in the body prefix");
                    if (wa == 0) {
                        // (0, 0) is the earlier rule: the part named zz00 -> bit-identical decode
                        TrainCarAmsMesh legacy;
                        decodeTrainCarAmsMesh(tok->data(), tok->size(), row->aux, legacy, first, last, true);
                        Check(sameMesh(m, legacy), "waynoA 0: the ordinal rule decodes bit-identically to the zz00 name rule (car " + std::to_string(car) + ")");
                    }
                }
            }
            // an empty selection (a car type whose bank count is 0 links nothing) draws no sign part at all
            const TrainSignSelect one = trainSignSelectFor(*originalTrainMdlRow(140), 0, 0);
            TrainCarAmsMesh withSign, noSign;
            TrainSignSelect empty;
            decodeTrainCarAmsMesh(tok->data(), tok->size(), 2, withSign, false, false, true, 0, &one);
            decodeTrainCarAmsMesh(tok->data(), tok->size(), 2, noSign, false, false, true, 0, &empty);
            Check(signSpanUvs(noSign).empty() && withSign.triangles.size() > noSign.triangles.size(), "an empty selection draws no sign part");
        }

        // 3b2. Yamanote A1 row 0 (form 130, waynoA 10): every car draws the UVs of ZZ10 of its own slot, not those of ZZ00
        if (const std::vector<uint8_t>* y151 = getAar("Yam15_1.aar")) {
            const std::vector<ArchiveEntry>& yes = entries["Yam15_1.aar"];
            auto copyUv = [&](int slot, int copy) {
                char nm[64];
                std::snprintf(nm, sizeof(nm), "S%02d_ZZ%02d_0.ams", slot, copy);
                for (const ArchiveEntry& e : yes)
                    if (endsWithNoCase(e.name, nm))
                        return entryUvSet(*y151, e);
                return std::set<std::pair<int, int>>();
            };
            for (int model : {180, 181, 182, 183, 184}) {
                const TrainMdlRow* row = originalTrainMdlRow(model);
                const TrainSignSelect sel = trainSignSelectFor(*row, 10, 10);
                TrainCarAmsMesh m;
                Check(decodeTrainCarAmsMesh(y151->data(), y151->size(), row->aux, m, model == 180, model == 181, true, 0, &sel), "decode Yam15_1 model " + std::to_string(model));
                const auto uvs = signSpanUvs(m);
                Check(uvs.size() == 1 && uvs[0] == copyUv(row->aux, 10) && uvs[0] != copyUv(row->aux, 0),
                      "Yam15_1 model " + std::to_string(model) + " at waynoA 10 draws ZZ10, not ZZ00");
            }
        }

        // 3c. archives that spell the sign `Z00..` (Yam10_4) or hold two banks (Chu26_1): by ordinal, not by name
        const std::vector<uint8_t>* y104 = getAar("Yam10_4.aar");
        if (y104 != nullptr) {
            const TrainMdlRow* row = originalTrainMdlRow(130);    // Yam10_4 slot 2, attr 18, 4 copies
            const TrainSignSelect sel = trainSignSelectFor(*row, 2, 2);
            TrainCarAmsMesh m, legacy;
            decodeTrainCarAmsMesh(y104->data(), y104->size(), row->aux, m, false, false, true, 0, &sel);
            decodeTrainCarAmsMesh(y104->data(), y104->size(), row->aux, legacy, false, false, true);
            Check(signSpanUvs(m).size() == 1 && m.spans.size() == legacy.spans.size() + 1,
                  "Yam10_4 (parts named Z00..Z03): the ordinal rule draws the sign the name rule misses");
        }
        const std::vector<uint8_t>* c26 = getAar("Chu26_1.aar");
        if (c26 != nullptr) {
            const TrainMdlRow* row = originalTrainMdlRow(320);    // Chu26_1 slot 0, 2 + 8 copies
            const TrainSignSelect sel = trainSignSelectFor(*row, 1, 3);
            TrainCarAmsMesh m;
            decodeTrainCarAmsMesh(c26->data(), c26->size(), row->aux, m, true, false, true, 0, &sel);
            Check(signSpanUvs(m).size() == 2, "Chu26_1: bank 0 + bank 1 draw two sign parts");
        }
        // 3d. a whole formation through decodeTrainFormationAms: the sign UVs follow the train's waynos, the geometry stays the same
        {
            const TrainFormRow* fr = originalTrainFormRow(28);
            Check(fr != nullptr, "trainform row 28");
            if (fr != nullptr) {
                const TrainAarReader reader = [&](const std::string& n) -> const std::vector<uint8_t>* { return getAar(n); };
                const OriginalTrainFormation f{fr->key, fr->cars, static_cast<size_t>(fr->carCount)};
                DecodedTrainFormation d0, d3, dLegacy;
                const TrainSignWayno w0{0, 0}, w3{3, 3};
                Check(decodeTrainFormationAms(f, TrainModelVariant::Primary, reader, true, false, d0, &w0), "formation 28 decodes at wayno 0/0");
                Check(decodeTrainFormationAms(f, TrainModelVariant::Primary, reader, true, false, d3, &w3), "formation 28 decodes at wayno 3/3");
                Check(decodeTrainFormationAms(f, TrainModelVariant::Primary, reader, true, false, dLegacy), "formation 28 decodes with the name rule");
                Check(d0.xyz == dLegacy.xyz && d0.uv == dLegacy.uv && d0.triangles == dLegacy.triangles && d0.shade == dLegacy.shade,
                      "formation 28: wayno 0/0 == the earlier zz00 decode, bit for bit (xyz, uv, triangles, shade)");
                Check(d0.xyz == d3.xyz && d0.triangles == d3.triangles && d0.shade == d3.shade && d0.uv != d3.uv, "formation 28: wayno 3/3 changes only the sign UVs");
                size_t differ = 0;
                for (size_t i = 0; i < d0.uv.size(); ++i) differ += d0.uv[i] != d3.uv[i];
                // seven cars, 40 (end) or 32 (middle) sign vertices each (2 floats per vertex): at most 7 * 80 floats can differ
                Check(differ > 0 && differ <= 7 * 80, "formation 28: only the sign vertices' UVs differ (" + std::to_string(differ) + " floats of " + std::to_string(d0.uv.size()) + ")");
            }
        }
    }

    std::printf("train_sign_test: %d checks, %d failures, %d skipped parts\n", g_checks, g_fails, g_skipped);
    return g_fails == 0 ? 0 : 1;
}
