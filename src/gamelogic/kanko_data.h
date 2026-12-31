// kanko_data.h — kandat chime-playlist rows (BLOCK_K, ELF
// 0x5bfe08, 0x28-byte stride), RE-READ VERBATIM FROM THE ELF
// 2026-08-13 (the previous 1100/1600-family table was a regen from an
// UNREFERENCED dead constant at 0x5c7e08 — zero disassembly references;
// the real kandat at 0x5bfe08 is what the PlayKanko_* wrappers index,
// the pointer literals verified: StationStart 0x5bfeb0, SpeedLimit
// 0x5bff18, LateStation 0x5bff50).
// Row format read from the EntryKankoList parse (0x1df054): word-pairs
// of {id, delay} with -1 terminator; the rows carry the shipped
// VoiceNNNN.asn numbers of the chime/announcement family 2080-2183
// (2000/2002/2034/2050/2051 do not ship in the corpus and skip per
// convention). Rows 9+ of the 0x28-stride hold non-playlist data; the
// playable rows are 0-8.
#pragma once
#include <cstdint>
namespace dgf {
inline constexpr int kKankoRowCount = 24;
inline const int kKankoRows[24][10] = {
    // 0  Etc(0) — the departure chime: Voice2000 (the corpus gap)
    {-2, 30, 2000, 0, -1, 0, 0, 0, 0, 0},
    // 1-3 Etc(1..3) — the trio tones 2080/2081/2082
    {2080, 0, -1, 0, 0, 0, 0, 0, 0, 0},
    {2081, 0, -1, 0, 0, 0, 0, 0, 0, 0},
    {2082, 0, -1, 0, 0, 0, 0, 0, 0, 0},
    // 4  StationStart's playlist (2179, 2002, 2183, 2050, 2107)
    {2179, 0, 2002, 0, 2183, 0, 2050, 0, 2107, 0},
    // 5  the single-tone 2172
    {2172, 0, -1, 0, -1, 0, -1, 0, -1, 0},
    // 6  the 2034/2051 pair (both corpus gaps)
    {-1, 0, -1, 0, 2034, 0, -1, 0, 2051, 0},
    // 7-8 the signal-state pair family (2180/2181, 2180/2182 + 2179)
    {-1, 0, 2180, 0, 2181, 0, -1, 0, 2179, 0},
    {-1, 0, 2180, 0, 2182, 0, -1, 0, 0, 0},
    {0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {-1, 0, 0, -1, 0, 0, -1, 0, 0, -1},
    {0, 0, -1, 0, 0, -1, 0, 0, -1, 0},
    {0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {-1, 0, 0, -1, 0, 0, -1, 0, 0, -1},
    {0, 0, -1, 0, 0, -1, 0, 0, -1, 0},
    {0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {-1, 0, 0, -1, 0, 0, -1, 0, 0, -1},
    {0, 0, -1, 0, 0, -1, 0, 0, -1, 0},
    {0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {-1, 0, 0, -1, 0, 0, -1, 0, 0, -1},
    {0, 0, -1, 0, 0, -1, 0, 0, -1, 0},
    {0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {-1, 0, 0, -1, 0, 0, -1, 0, 0, -1},
    {0, 0, -1, 0, 0, -1, 0, 0, -1, 0},
};

// The voice-ids a row references (words > 100: the -1 pads
// and the small delay/volume fields carry no file number).
inline int kankoToneIdsFor(int trigger, int* out, int cap) {
    if (trigger < 0 || trigger >= kKankoRowCount || !out || cap <= 0)
        return 0;
    int n = 0;
    for (int i = 0; i < 10 && n < cap; ++i) {
        const int v = kKankoRows[trigger][i];
        if (v > 100) out[n++] = v;
    }
    return n;
}

// The first tone whose VoiceNNNN.asn actually ships (the
// platform no-ops the rest — same convention as annsttbl).
template <typename ShipFn>
inline int kankoFirstShippedVoice(int trigger,
                                  ShipFn&& ship) {
    int ids[4];
    const int n = kankoToneIdsFor(trigger, ids, 4);
    for (int i = 0; i < n; ++i)
        if (ship(ids[i])) return ids[i];
    return 0;
}
struct KankoToneStep { int id = 0; int delay = 0; };

// The {id, delay} sequence of a row: every word > 100 is a
// Voice id; the delay = the following small positive word
// (0-99: the inter-tone frame gap; the triplet volumes and
// the -1 pads carry nothing here). The trailing closer id
// (delay 0) closes the chime.
inline int kankoToneStepsFor(int trigger, KankoToneStep out[4]) {
    if (trigger < 0 || trigger >= kKankoRowCount || !out)
        return 0;
    int n = 0;
    const int* r = kKankoRows[trigger];
    for (int i = 0; i < 10 && n < 4; ++i) {
        if (r[i] > 100) {
            int delay = 0;
            if (i + 1 < 10 && r[i + 1] > 0 && r[i + 1] < 100)
                delay = r[i + 1];
            out[n].id = r[i];
            out[n].delay = delay;
            ++n;
        }
    }
    return n;
}
// The chime sequencer: a trigger fires the row's tones one
// at a time, the inter-tone frame delays from the row.
// Returns the next tone to play (or 0) and advances the
// index/delay bookkeeping for the caller.
struct KankoChimeState {
    int row = -1;
    int idx = 0;
    int delay = 0;
};
inline int kankoChimeStep(KankoChimeState& st, int trigger) {
    if (trigger >= 0 && (st.row != trigger || st.idx == 0)) {
        st.row = trigger;
        st.idx = 0;
        st.delay = 0;
    }
    if (st.row < 0) return 0;
    KankoToneStep steps[4];
    const int n = kankoToneStepsFor(st.row, steps);
    if (st.idx >= n) return 0;
    const int id = steps[st.idx].id;
    st.delay = steps[st.idx].delay;
    ++st.idx;
    if (st.idx >= n) st.row = -1;
    return id;
}

// The in-station signal announce tones (PlayKanko_JonaiSignal's aspect
// table 0x42a818, read verbatim from the ELF): the aspect index -> the
// VoiceNNNN id. Aspects 0..4 point at the 2029-2033 family (corpus
// gaps); aspect 5 = none; aspects 6..15 = Voice 2088..2097 (shipped).
inline int kankoSignalToneForAspect(int aspect) {
    static const int kSignalToneTable[16] = {
        2033, 2031, 2030, 2032, 2029, 0,
        2088, 2089, 2090, 2091, 2092, 2093, 2094, 2095, 2096, 2097,
    };
    if (aspect < 0 || aspect > 15) return 0;
    return kSignalToneTable[aspect];
}
}  // namespace dgf
