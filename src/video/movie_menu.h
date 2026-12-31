// src/video/movie_menu.h — VIDEO subsystem (movie menu flow + library unlock).
//
// Byte-exact ports (Ghidra program `dgf` + BinaryNinja `dgf.bndb`, both
// consulted per function — the two decompiles agree on every control-flow
// decision recorded below):
//
//   procMovieMenu    @ 0x1faf70 — the SubProc 8 movie-menu tick.
//   outMovieMenu     @ 0x1faf98 — BgmPlay(0x1c,1) + movie_states = 0.
//   movie_play       @ 0x1f00c4 — the movie SubProc entry (menuinfo/SubProc
//                                 dispatch + introduction_train(1)).
//   movie_endingPlay @ 0x2001c0 — diagram ending: end_movie_tbl ->
//                                 movie_fileno -> moviePlay + setMoviePermit.
//   setMoviePermit   @ 0x205998 — scan library_moviesort[0..22], set
//                                 playerdata.movie_permit[i] = 1.
//   __tm_tomovie     @ 0x1f0e04 — title->movie transition box (entryFastBox1)
//                                 + the 0x78-frame done gate.
//   __tm_movie       @ 0x1f12b8 — title movie advance (moviePlay 0xd67/0xd7e
//                                 round-robin on moviecnt).
//
// Already byte-exact as dgf:: stubs in native_ports.h (verified against the
// decompiles this pass; no rebind needed):
//   inMovieMenu       @ 0x1faf58 — photono = Get_Photono(); movie_states = 1.
//   get_moviestates   @ 0x1fafb0 — &movie_states (bound in place there).
//   movie_libPlay     @ 0x2001a4 — moviePlay(movie_fileno[library_moviesort[i]]).
//   movie_libGetThumbnail @ 0x200190 — movie_txmno[library_moviesort[i]].
//   setMovieCancel    @ 0x1a3518 — moviecancel_ok = i (write-only dead state).
//   movieStart        @ 0x1a3524 — return 0 (zero callers; dead sibling).
//
// Tables (hardcoded from the binary .data, re-dumped via Ghidra this pass):
//   movie_txmno       @ 0x60df08 (26 ints) — thumbnail texture numbers.
//   library_moviesort @ 0x60df70 (24 ints) — kLibraryMoviesort (movie.h).
//   movie_fileno      @ 0x60dfd0 (26 ints) — movie file IDs (0xd67..0xd7e).
//   end_movie_tbl     @ 0x60e038 (78 ints) — diagram id -> movie_fileno index
//                                 (0 = no ending; entry 60 = 12).
//   _T_movieset       @ 0x42f978 (32 ints) — photo slot -> library sort index
//                                 (-1 = none; entry 30 = 0x8000).
#pragma once

#include <cstdint>
#include <cstring>

#include "movie.h"                // video::moviePlay + kLibraryMoviesort
#include "../render/bg_renderer.h"  // onBgWord (0x1aa8cd) / deleteBgWord (0x1aa909) /
                                    // com_freeBgPic (0x1aa6b5); pulls native_ports.h

namespace dgf {
namespace video {

// ── movie_txmno @ 0x60df08: 26 thumbnail texture numbers ──────────────────
// Indexed by library_moviesort[i] (values 2..24); entries 0/25 are unused
// sentinels (0).
constexpr int32_t kMovieTxmno[26] = {
    0x000, 0x113, 0x110, 0x115, 0x114, 0x116, 0x10d, 0x10e,
    0x117, 0x11b, 0x11a, 0x121, 0x122, 0x118, 0x119, 0x112,
    0x11c, 0x111, 0x10f, 0x11d, 0x11e, 0x120, 0x11f, 0x125,
    0x10c, 0x000,
};

// ── movie_fileno @ 0x60dfd0: 26 movie file IDs ─────────────────────────────
// Index e -> file ID; entry 0/25 are 0 (no movie).
constexpr int32_t kMovieFileno[26] = {
    0x000, 0xd6e, 0xd6b, 0xd6f, 0xd70, 0xd71, 0xd68, 0xd69,
    0xd72, 0xd76, 0xd75, 0xd7c, 0xd7d, 0xd73, 0xd74, 0xd6d,
    0xd77, 0xd6c, 0xd6a, 0xd78, 0xd79, 0xd7b, 0xd7a, 0xd7e,
    0xd67, 0x000,
};

// ── end_movie_tbl @ 0x60e038: 78 diagram ids -> movie_fileno index ────────
// movie_endingPlay(d) plays kMovieFileno[kEndMovieTbl[d]] when non-zero.
// Diagram 60 -> 12 (the unique ending movie). Entries 68..77 are zero pad.
constexpr int32_t kEndMovieTbl[78] = {
    0x0, 0x10, 0xf, 0xf, 0x10, 0x12, 0x10, 0x10,
    0xf, 0xf, 0x12, 0x0, 0x0, 0x11, 0x0, 0x11,
    0x0, 0x11, 0x0, 0x11, 0x13, 0x16, 0x14, 0x16,
    0x15, 0x13, 0x16, 0x13, 0x16, 0x15, 0x0, 0x6,
    0x6, 0x7, 0x7, 0x6, 0x6, 0x7, 0x7, 0x4,
    0x5, 0x4, 0x5, 0x0, 0x2, 0x8, 0x1, 0x3,
    0x2, 0x8, 0x1, 0x3, 0xa, 0x9, 0xe, 0xd,
    0xb, 0xa, 0xe, 0xa, 0xc, 0xf, 0x11, 0x7,
    0x1, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0,
    0x0, 0x0,
};

// ── _T_movieset @ 0x42f978: 32 photo slots -> library sort index ──────────
// procMovieMenu plays kTMovieset[photono] via movie_libPlay. -1 entries are
// invalid (the original still calls movie_libPlay with them — the lookup
// returns whatever library_moviesort[-1] would be; the port keeps the
// identical computation). Entry 30 is 0x8000 (out of range by design; only
// reachable when photono == 30).
constexpr int32_t kTMovieset[32] = {
    0, 1, -1, -1, 2, 3, 4, -1,
    5, 6, 7, 8, 9, -1, -1, -1,
    10, 11, 12, 13, 14, 15, 16, 17,
    18, 19, 20, 21, 22, 23, 0x8000, 0,
};

// ── setMoviePermit @ 0x205998 ──────────────────────────────────────────────
// The original: piVar1 = (int*)0x60df6c (the word before library_moviesort);
// do { piVar1++; if (*piVar1 == movie_id) { playerdata.movie_permit[i] = 1;
// return; } i++; } while (i != 0x17);  — i.e. scan library_moviesort[0..22].
// BN confirms the write address: ((i + 0x5ca) << 2) + 0x6e3d8c =
// playerdata + 0x172c + 4i (save.movie_permit, the 24-int permit tail).
inline void setMoviePermit(int movie_id) {
    auto* s = nativeGameSession();
    if (!s || !s->libraryMoviesort) return;  // original: the global always exists
    const int32_t* sort = reinterpret_cast<const int32_t*>(s->libraryMoviesort);
    for (int i = 0; i != 0x17; ++i) {
        if (sort[i] == movie_id) {
            s->save.movie_permit[i] = 1;
            return;
        }
    }
}

// ── movie_endingPlay @ 0x2001c0 ────────────────────────────────────────────
// Both decompiles: getPlayerData() (result discarded), early return when
// end_movie_tbl[d] == 0, then moviePlay(movie_fileno[end_movie_tbl[d]]) and
// tail-call setMoviePermit(end_movie_tbl[d]).
inline void movie_endingPlay(int diagram_id) {
    (void)getPlayerData();
    auto* s = nativeGameSession();
    if (!s || !s->movieFileno) return;
    const int e = kEndMovieTbl[diagram_id];
    if (e == 0) return;
    const int32_t* fileno = reinterpret_cast<const int32_t*>(s->movieFileno);
    moviePlay(fileno[e]);
    setMoviePermit(e);
}

// ── procMovieMenu @ 0x1faf70 ───────────────────────────────────────────────
// bVar1 = movie_states != 0; if (bVar1) { movie_libPlay(_T_movieset[photono]);
// movie_states = 2; } return bVar1;
inline bool procMovieMenu() {
    auto* s = nativeGameSession();
    if (!s) return false;
    const bool active = s->moviestateWord != 0;
    if (active) {
        int fidx = 0;
        if (s->tMovieset) {
            fidx = *reinterpret_cast<const int32_t*>(
                static_cast<const char*>(s->tMovieset) + s->movieMenuPhoto * 4);
        }
        movie_libPlay(fidx);
        s->moviestateWord = 2;
    }
    return active;
}

// ── outMovieMenu @ 0x1faf98 ────────────────────────────────────────────────
// BgmPlay(0x1c, 1); movie_states = 0;
inline void outMovieMenu() {
    BgmPlay(0x1c, 1);
    if (auto* s = nativeGameSession()) s->moviestateWord = 0;
}

// ── movie_play @ 0x1f00c4 ──────────────────────────────────────────────────
// if (param_1 != 0) { inMovieMenu(); return 0; }
// if (movie_states != 2) return 0;
// outMovieMenu(); onBgWord(); _com_autobgpic_menu();
// menuinfo = 4; DAT_006dca70 = 8; SubProc = 8; DAT_006dca64 = param_1;
// DAT_006dca6c = param_1; introduction_train(1); movie_states = 0; return 0;
// (BN renders the last store as `movie_states = arg1` — arg1 is 0 on this
// path, so both decompiles store 0.)
inline int movie_play(int param_1) {
    int* st = get_moviestates();
    if (st == nullptr) return 0;  // original: &movie_states always exists
    if (param_1 != 0) {
        inMovieMenu();
        return 0;
    }
    if (*st != 2) return 0;
    outMovieMenu();
    onBgWord();
    _com_autobgpic_menu();
    auto* s = nativeGameSession();
    if (s) {
        s->menuinfo = 4;
        s->movieDca70 = 8;
        s->subProc = 8;
        s->movieDca64 = param_1;
        s->movieDca6c = param_1;
    }
    introduction_train(1);
    *st = 0;
    return 0;
}

// ── __tm_tomovie @ 0x1f0e04 ────────────────────────────────────────────────
// box (19 words) = zeroed; box[0] = 0x1000;
//   if (cnt == 0): for k in 0..7: (*w + 0x30 + 4k) &= 0x0000ffff,
//       w = *(_titleman + 0x30);
//   box[2] = box[8] = 0xffffffb5; box[5] = box[11] = 0x2a2;
//   box[9] = box[12] = 0x1a5; box[4] = box[7] = box[10] = box[13] = calc,
//       calc = ((cnt * 0x80) / 0x78) * 0x1000000   (BN: ((cnt << 7) s/ 0x78) << 0x18);
// entryFastBox1(nullptr, box);
// cnt = *(titleman + 0xc) + 1; *(titleman + 0xc) = cnt;
// if (0x78 < cnt) { deleteBgWord(); com_freeBgPic(1);
//   DAT_006dcbb0 = 0; titleman = 6; DAT_006dcbb4 = 0; DAT_006dcbb8 = 0; }
// return 0x78 < cnt;
// Session mapping: DAT_006dcbb0/4/8 -> titlemanS/titlemanS2/titlemanS3
// (the titleman-flow field set the original's 0x6dcbb0/4/8 word maps to),
// titleman -> titleman.
inline bool __tm_tomovie(void* tm) {
    if (tm == nullptr) return false;  // original: the caller passes a live struct
    uint32_t box[0x13];
    std::memset(box, 0, 0x4c);
    int32_t* t = static_cast<int32_t*>(tm);  // the original writes *(titleman + 0xc)
    int cnt = t[0xc / 4];
    box[0] = 0x1000u;
    if (cnt == 0) {
        uint32_t* w = reinterpret_cast<uint32_t*>(
            *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(tm) + 0x30));
        for (int k = 0; k < 8; ++k) {
            w[0x30 / 4 + k] &= 0x0000ffffu;
        }
    }
    box[2] = 0xffffffb5u;
    box[8] = 0xffffffb5u;
    box[5] = 0x2a2u;
    box[11] = 0x2a2u;
    box[9] = 0x1a5u;
    box[12] = 0x1a5u;
    const uint32_t calc =
        static_cast<uint32_t>(static_cast<int32_t>(cnt * 0x80) / 0x78) * 0x1000000u;
    box[4] = calc;
    box[7] = calc;
    box[10] = calc;
    box[13] = calc;
    entryFastBox1(nullptr, box);
    cnt = t[0xc / 4] + 1;  // original reloads *(titleman + 0xc)
    t[0xc / 4] = cnt;
    const bool done = 0x78 < cnt;
    if (done) {
        deleteBgWord();
        com_freeBgPic(1);
        if (auto* s = nativeGameSession()) {
            s->titlemanS = 0;
            s->titleman = 6;
            s->titlemanS2 = 0;
            s->titlemanS3 = 0;
        }
    }
    return done;
}

// ── __tm_movie @ 0x1f12b8 ──────────────────────────────────────────────────
// if (moviecnt == 0) moviePlay(0xd67); else if (moviecnt == 1) moviePlay(0xd7e);
// moviecnt++; titleman = 7; if (1 < moviecnt) moviecnt = 0;
// DAT_006dcbb0 = 0; DAT_006dcbb4 = 0; DAT_006dcbb8 = 0; return 1;
// The _titleman* parameter is never dereferenced.
inline int __tm_movie(void* tm) {
    (void)tm;
    if (auto* s = nativeGameSession()) {
        if (s->moviecnt == 0) {
            moviePlay(0xd67);
        } else if (s->moviecnt == 1) {
            moviePlay(0xd7e);
        }
        s->moviecnt = s->moviecnt + 1;
        s->titleman = 7;
        if (1 < s->moviecnt) s->moviecnt = 0;
        s->titlemanS = 0;
        s->titlemanS2 = 0;
        s->titlemanS3 = 0;
    }
    return 1;
}

}  // namespace video
}  // namespace dgf
