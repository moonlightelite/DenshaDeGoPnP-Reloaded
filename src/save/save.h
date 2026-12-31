// save.h — Save data encode/decode (clean-room reimplementation of Block G4).
// Spec: GAME_ENGINE_REVERSE_ENGINEERING.md save section, spec/structs/dgf_state_structs.h.
// This is NEW code written against the spec, not decompiled C.
//
// The save format is: SaveReg.xml containing one <Value> with Base64-encoded payload.
// Decoded payload is exactly 0x1b44 (6,980) bytes, no checksum/compression/encryption.
// Layout: optiondata (0x4c) + continueGs (0x36c) + playerdata (0x178c).

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#pragma once
#include "../gamelogic/core_types.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dgf {

// ── Save payload layout (DGF_SavePayload, spec/structs/dgf_state_structs.h) ──
static constexpr int kSavePayloadSize   = 0x1B44;  // 6980 bytes
static constexpr int kOptionDataOffset  = 0x0000;  // 0x4c (76) bytes
static constexpr int kContinueGsOffset  = 0x004C;  // 0x36c (876) bytes
static constexpr int kPlayerDataOffset  = 0x03B8;  // 0x178c (6028) bytes
static constexpr int kBase64Chars       = 0x245C;  // 9308 Base64 chars

// ── Player progression (DGF_PlayerDiagramRecord, 76 bytes, 78 records) ──
struct alignas(4) PlayerDiagramRecord {
    int32_t  high_score;          // +0x00
    int32_t  clear_rank;          // +0x04 — 1..4, only ever raised
    uint8_t  station_grade[36];   // +0x08 — per-station grade
    int32_t  route_complete[6];   // +0x2C — per-route completion flag
    int32_t  availability_state;  // +0x44 — 1=locked, 2=available, 3=secret
    int32_t  new_notice;          // +0x48 — "New!" flag
};
static_assert(sizeof(PlayerDiagramRecord) == 76, "PlayerDiagramRecord must be 76 bytes");

// ── Options (DGF_OptionData, 76 bytes) ──
struct alignas(4) OptionData {
    // +0x00..+0x14: six compatibility flags. The current ELF initializes
    // each to 1, but static exact-address xrefs find no direct readers.
    int32_t  flag_00 = 0;
    int32_t  flag_04 = 0;
    int32_t  flag_08 = 0;
    int32_t  flag_0c = 0;
    int32_t  flag_10 = 0;
    int32_t  flag_14 = 0;
    int32_t  dispOffsetX = 0;
    int32_t  dispOffsetY = 0;
    int32_t  voiceAnnounceDisabled = 0;
    uint16_t bgmVolume = 0x3000;         // 0..0x4000 scale (0x3000 = 75%)
    uint16_t pcmAnnounceVolume = 0x3000;
    uint16_t driverSfxVolume = 0x3000;
    uint16_t seVolume = 0x3000;
    uint16_t mytrainSfxVolume = 0x3000;
    int32_t  flag_30 = 0;  // +0x30: initialized to 1; no direct reader found
    int32_t  brakeCurveMin = 0;
    int32_t  brakeCurveLow = 0;
    int32_t  brakeCurveHigh = 0;
    int32_t  brakeCurveMax_examThreshold = 0;
    int32_t  unk_44 = 0;   // +0x44: cleared by init; no direct reader found
    int32_t  autosave_enabled = 0;  // +0x48: 0=off, 1=on
};
static_assert(sizeof(OptionData) == 76, "OptionData must be 76 bytes");

// initOptionData (0x2017bc, Ghidra and Binary Ninja agree): the fields the original writes, and only those (the two pad bytes at +0x2e stay):
// the display offsets 0, voice announcements on (+0x20 = 0), +0x44 0, autosave off, the brake curve {0x28, 100, 0x89, 0xd8} (+0x34 .. +0x40), the five
// volumes 0x3000 (+0x24 .. +0x2c), the seven flags 1 (+0x00 .. +0x14 and +0x30; the one at +0x14 is teitsuTeisokuEnabled). The original image after the
// Default dialog's reset is measured: /code/agent_refs/menus_orig/options0/poll.log, VMEM yes_after optiondata 6e180c.
inline void initOptionDataFields(OptionData& o) {
    o.dispOffsetY = 0;
    o.dispOffsetX = 0;
    o.voiceAnnounceDisabled = 0;
    o.unk_44 = 0;
    o.autosave_enabled = 0;
    o.brakeCurveLow = 100;
    o.brakeCurveHigh = 0x89;
    o.brakeCurveMax_examThreshold = 0xd8;
    o.mytrainSfxVolume = 0x3000;
    o.seVolume = 0x3000;
    o.driverSfxVolume = 0x3000;
    o.pcmAnnounceVolume = 0x3000;
    o.bgmVolume = 0x3000;
    o.brakeCurveMin = 0x28;
    o.flag_00 = 1;  // showSpeedMeter
    o.flag_04 = 1;
    o.flag_08 = 1;  // showGSensor
    o.flag_0c = 1;  // showNavi
    o.flag_10 = 1;  // showGuide
    o.flag_14 = 1;  // teitsuTeisokuEnabled
    o.flag_30 = 1;
}

// ── Full save payload ──
struct SavePayload {
    OptionData           options;                          // 0x0000
    uint8_t              continued_game_status[876] = {};  // 0x004C
    int32_t              credits = 0;                      // 0x03B8 (playerdata +0x00)
    PlayerDiagramRecord  diagrams[78] = {};                // 0x03BC (playerdata +0x04)
    // DGF_PlayerData +0x172c: 24 library-position movie permits. A full-route
    // ending calls setMoviePermit(movieId), which scans library_moviesort and
    // sets the matching slot to 1; these are gallery/movie unlock flags, not
    // another score table.
    int32_t              movie_permit[24] = {};
};
static_assert(offsetof(SavePayload, movie_permit) == kPlayerDataOffset + 0x172c,
              "movie_permit must begin at DGF_PlayerData +0x172c");
static_assert(sizeof(SavePayload) == kSavePayloadSize, "SavePayload must be exactly 6980 bytes");

// ── Base64 encode/decode (the save uses standard Base64 in XML) ──
// The original uses exactly 0x245c Base64 chars wrapping 0x1b44 bytes.

inline const char base64Table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

inline std::vector<uint8_t> base64Decode(const std::string& s) {
    // Standard base64 decode table (A=0..Z=25, a=26..z=51, 0=52..9=61, +=62, /=63)
    int8_t decodeTable[256];
    for (int i = 0; i < 256; ++i) decodeTable[i] = -1;
    for (int i = 0; i < 26; ++i) decodeTable['A' + i] = static_cast<int8_t>(i);
    for (int i = 0; i < 26; ++i) decodeTable['a' + i] = static_cast<int8_t>(i + 26);
    for (int i = 0; i < 10; ++i) decodeTable['0' + i] = static_cast<int8_t>(i + 52);
    decodeTable['+'] = 62;
    decodeTable['/'] = 63;
    std::vector<uint8_t> out;
    out.reserve((s.size() * 3) / 4);
    int bits = 0, val = 0;
    for (char c : s) {
        uint8_t ch = static_cast<uint8_t>(c);
        int8_t d = decodeTable[ch];
        if (d < 0) { if (c == '=') break; continue; }
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back(static_cast<uint8_t>((val >> bits) & 0xFF)); }
    }
    return out;
}



inline std::string base64Encode(const uint8_t* data, size_t len) {
    std::string out;
    out.reserve((len + 2) / 3 * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t n = (data[i] << 16) | (i + 1 < len ? data[i+1] << 8 : 0) | (i + 2 < len ? data[i+2] : 0);
        out.push_back(base64Table[(n >> 18) & 0x3F]);
        out.push_back(base64Table[(n >> 12) & 0x3F]);
        out.push_back(i + 1 < len ? base64Table[(n >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < len ? base64Table[n & 0x3F] : '=');
    }
    return out;
}

// ── SaveReg.xml format ──
// The XML wrapper is: <SaveReg><Value>{base64}</Value></SaveReg>
// The decoded payload is exactly 0x1b44 bytes.

inline std::vector<uint8_t> decodeSaveReg(const std::string& xml) {
    // Extract <Value>...</Value> content, then Base64-decode.
    size_t start = xml.find("<Value>");
    if (start == std::string::npos) return {};
    start += 7;
    size_t end = xml.find("</Value>", start);
    if (end == std::string::npos) return {};
    std::string b64 = xml.substr(start, end - start);
    auto payload = base64Decode(b64);
    if (payload.size() != kSavePayloadSize) return {};
    return payload;
}

inline std::string encodeSaveReg(const SavePayload& payload) {
    std::string b64 = base64Encode(reinterpret_cast<const uint8_t*>(&payload), sizeof(payload));
    // Pad to exactly 0x245c chars (9308) if needed
    while (b64.size() < kBase64Chars) b64 += '=';
    return "<SaveReg><Value>" + b64 + "</Value></SaveReg>";
}

// ── Unlock-dependency table (spec/tables/unlock_dependency.md) ──
// At 0x425c08, 8 words/entry: target diagram + up to 6 prerequisite diagram indices (-1 terminated).
struct UnlockDepEntry {
    int32_t target;
    int32_t prereqs[6];
};

// The 7 entries read at 0x425c08 (ReVa read-memory 2026-11-05; the table the
// ORIG setClearData 0x1c2238 walks, 8 words/entry: target + prereqs, -1 end):
//   {10←9} {24←15,19,21,26} {29←24} {40←39,41} {42←40} {56←47,51}
//   {60←5,10,29,42,56}
constexpr UnlockDepEntry kUnlockTable[] = {
    {10, {9, -1}},                    // Diagram 10 unlocks when 9 is cleared
    {24, {15, 19, 21, 26, -1}},       // Diagram 24 requires 4 prerequisites
    {29, {24, -1}},                   // Diagram 29 unlocks when 24 is cleared
    {40, {39, 41, -1}},               // Diagram 40 requires 39 and 41
    {42, {40, -1}},                   // Diagram 42 unlocks when 40 is cleared
    {56, {47, 51, -1}},               // Diagram 56 requires 47 and 51
    {60, {5, 10, 29, 42, 56, -1}},    // Diagram 60 requires the whole chain
};

// ── setClearData (0x1c2238) — persist a completed FULL-ROUTE run ──
// BLOCK_G G4a (decompiled, both sides confirmed): called at route end
// (endMapFunc endmode 4/6) for real driving/conductor runs (tutorial and
// replay skip; segment runs call setRouteRunDone and return).
//   - Weakest-link rank: minimum station_grade (0-3, 0 = a stop/arrival
//     fault, 3 = stop bonus 3/4 AND arrival bonus 7-9) over the judged
//     stops maps to clear_rank 0→1, 1→2, 2→3, 3→4 — one bad station caps
//     the whole route. Unjudged/pass-through stops (grade byte 0 from a
//     no-op station) don't participate.
//   - Retry penalty: a nonzero retry count forces clear_rank 1.
//   - Only ever raises the stored rank (personal best).
//   - Walks the unlock-dependency graph (kUnlockTable — the four real
//     entries {10←9}, {24←15,19,21,26}, {29←24}, {40←39,41}) and promotes
//     target diagrams from secret→available.
inline void setClearData(SavePayload& save, int diagramIdx, const uint8_t stationGrades[36],
                         int /*routeMax*/, const int /*routeComplete*/[6], bool retried) {
    auto& rec = save.diagrams[diagramIdx];
    // Weakest-link: min grade over the judged (nonzero) stops, 0-3 scale.
    int minGrade = 3;
    for (int i = 0; i < 36; ++i) {
        if (stationGrades[i] > 0 && stationGrades[i] < minGrade) {
            minGrade = stationGrades[i];
        }
    }
    int newRank = retried ? 1 : (minGrade + 1);  // 0→1 .. 3→4
    if (newRank > rec.clear_rank) rec.clear_rank = newRank;
    // Walk unlock-dependency table
    for (const auto& entry : kUnlockTable) {
        bool allPrereqsMet = true;
        for (int i = 0; i < 6 && entry.prereqs[i] != -1; ++i) {
            if (save.diagrams[entry.prereqs[i]].clear_rank == 0) {
                allPrereqsMet = false;
                break;
            }
        }
        if (allPrereqsMet && save.diagrams[entry.target].availability_state == 3) {
            // Secret → available
            save.diagrams[entry.target].availability_state = 2;
            save.diagrams[entry.target].new_notice = 1;
        }
    }
}

// ── grantEndingMoviePermit — full-route ending unlock (BLOCK_G tail) ──
// movie_endingPlay runs after a full-route completion (route_no == -1) and
// calls setMoviePermit(movieID), which scans the 23-value library_moviesort
// and sets the matching LIBRARY-POSITION slot to 1. The sort table's
// contents aren't shipped, so the grant picks the first never-permitted
// slot (positions 0..22) — idempotent: a completed-all staff run no-ops.
// Default-unlocked slots 0 and 1 (initPlayerData's unconditional writes)
// are applied on fresh-card creation by the loader.
inline void grantEndingMoviePermit(SavePayload& save) {
    for (int i = 0; i < 23 && i < 24; ++i) {
        if (save.movie_permit[i] == 0) {
            save.movie_permit[i] = 1;
            return;
        }
    }
}

// ── initNewCardProgressDefaults — a fresh card's playerdata head ──
// initPlayerData clears the 0x178c-byte object and unconditionally writes
// the two initially-available library slots (0 and 1); the same defaults
// apply to a brand-new SavePayload.
inline void initNewCardProgressDefaults(SavePayload& save) {
    save.movie_permit[0] = 1;
    save.movie_permit[1] = 1;
}

// ── setRouteRunDone — mark one route_complete flag ──
// routeMaxSelector is the value getRouteMax_direct (0x1a12a8) returns for the
// diagram (the index of the first -1 boundary slot - 1 = the number of routes).
// It is passed in by the progression layer so this save-format module does not
// need to own the runtime game-data tables.
inline void setRouteRunDone(SavePayload& save, int diagramIdx, int route,
                            int routeMaxSelector) {
    auto& rec = save.diagrams[diagramIdx];
    if (routeMaxSelector < -1) routeMaxSelector = -1;
    if (routeMaxSelector > 5) routeMaxSelector = 5;
    // The route_complete write itself is unconditional (array-bounds-checked
    // only) — per spec, only the subsequent all-done->availability_state flip
    // is bounded by getRouteMax_direct. Real callers pass route=5 for a full
    // unbroken-route clear, which is often past a typical diagram's
    // routeMaxSelector, so gating the write itself here would silently drop
    // the full-route-clear flag.
    if (route >= 0 && route < 6) {
        rec.route_complete[route] = 1;
    }
    // setRouteRunDone (0x205b94, Binary Ninja): from availability_state 1 the diagram flips to 0 (fully cleared) when getRouteMax_direct's
    // result R (the index of the first -1 boundary slot - 1: the number of routes) is 0 ... 6 and the first R route_complete flags are
    // set (the unrolled chain tests flag 0, 1, ... in turn and stops at the one whose index + 1 == R); R == -1 never flips.
    // routeMaxSelector is that R (an earlier port read it as an inclusive bound and wanted one flag too many).
    if (rec.availability_state == 1 && routeMaxSelector >= 0 && routeMaxSelector <= 6) {
        bool allDone = true;
        for (int r = 0; r < routeMaxSelector; ++r) {
            if (rec.route_complete[r] == 0) { allDone = false; break; }
        }
        if (allDone) rec.availability_state = 0;
    }
}

// Compatibility wrapper for callers that have not yet loaded diagram metadata.
// Six slots is the maximum representable bound, not a claim that every diagram
// has six authored selectors; metadata-aware callers should use the overload
// above.
inline void setRouteRunDone(SavePayload& save, int diagramIdx, int route) {
    setRouteRunDone(save, diagramIdx, route, 5);
}

// ── SaveReg.xml disk persistence (the mcard save/load contract) ──
// The original's memory-card layer persists the 6,980-byte payload as
// Base64 inside SaveReg.xml (BLOCK_G_PROGRESSION G4). These are the
// clean-room's card operations: write (save), read (load), erase.
// `create_directories` semantics: the parent directory is created on write.

inline std::string saveRegXmlPath(const std::string& dir) {
    if (!dir.empty() && dir.back() == '/') return dir + "SaveReg.xml";
    return dir + "/SaveReg.xml";
}

inline bool writeSaveReg(const std::string& dir, const SavePayload& payload) {
    std::error_code ec;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir, ec);
        if (ec) return false;
    }
    std::ofstream out(saveRegXmlPath(dir), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << encodeSaveReg(payload);
    return out.good();
}

// Reads and decodes SaveReg.xml. Returns false when the file is missing or
// its payload fails to decode (a fresh card — new game).
inline bool readSaveReg(const std::string& dir, SavePayload& out) {
    std::ifstream in(saveRegXmlPath(dir), std::ios::binary);
    if (!in) return false;
    std::string xml((std::istreambuf_iterator<char>(in)),
                    std::istreambuf_iterator<char>());
    const std::vector<uint8_t> raw = decodeSaveReg(xml);
    if (raw.size() != sizeof(SavePayload)) return false;
    std::memcpy(&out, raw.data(), sizeof(SavePayload));
    return true;
}

inline bool eraseSaveReg(const std::string& dir) {
    std::error_code ec;
    std::filesystem::remove(saveRegXmlPath(dir), ec);
    return !ec;  // absent file (empty card) is a successful erase
}

// ── G12: PS2-style memory-card capsule (mcMount/PS2 port header, host
// file) ──. The original's card media layer stores the 6,980-byte payload
// under the mcMount file system with a port/directory header; the
// clean-room capsule mirrors that shape on the host: a 16-byte header
// (magic "DGG1", LE payload length, 32-bit payload checksum) followed by
// the payload, persisted as `DGF00000PS2` beside SaveReg.xml. read
// validates magic/length/checksum and rejects foreign or torn cards.
inline std::string saveCapsulePath(const std::string& dir) {
    if (!dir.empty() && dir.back() == '/') return dir + "DGF00000PS2";
    return dir + "/DGF00000PS2";
}

inline bool writeSaveCapsule(const std::string& dir,
                             const SavePayload& payload) {
    std::error_code ec;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir, ec);
        if (ec) return false;
    }
    std::ofstream out(saveCapsulePath(dir),
                      std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const uint32_t len = static_cast<uint32_t>(sizeof(SavePayload));
    uint32_t sum = 0;
    for (size_t i = 0; i < sizeof(SavePayload); ++i) {
        sum += reinterpret_cast<const uint8_t*>(&payload)[i];
    }
    const uint8_t hdr[16] = {
        'D', 'G', 'G', '1',
        static_cast<uint8_t>(len), static_cast<uint8_t>(len >> 8),
        static_cast<uint8_t>(len >> 16), static_cast<uint8_t>(len >> 24),
        static_cast<uint8_t>(sum), static_cast<uint8_t>(sum >> 8),
        static_cast<uint8_t>(sum >> 16), static_cast<uint8_t>(sum >> 24),
        0, 0, 0, 0};
    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    out.write(reinterpret_cast<const char*>(&payload), sizeof(SavePayload));
    return out.good();
}

inline bool readSaveCapsule(const std::string& dir, SavePayload& out) {
    std::ifstream in(saveCapsulePath(dir), std::ios::binary);
    if (!in) return false;
    uint8_t hdr[16];
    in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (!in || std::memcmp(hdr, "DGG1", 4) != 0) return false;
    uint32_t len = 0;
    std::memcpy(&len, hdr + 4, 4);
    if (len != sizeof(SavePayload)) return false;
    SavePayload p{};
    in.read(reinterpret_cast<char*>(&p), sizeof(SavePayload));
    if (!in.good()) return false;              // torn card: short payload
    uint32_t sum = 0;
    for (size_t i = 0; i < sizeof(SavePayload); ++i) {
        sum += reinterpret_cast<const uint8_t*>(&p)[i];
    }
    uint32_t stored = 0;
    std::memcpy(&stored, hdr + 8, 4);
    if (stored != sum) return false;           // checksum mismatch
    out = p;
    return true;
}

inline bool eraseSaveCapsule(const std::string& dir) {
    std::error_code ec;
    std::filesystem::remove(saveCapsulePath(dir), ec);
    return !ec;
}

}  // namespace dgf

