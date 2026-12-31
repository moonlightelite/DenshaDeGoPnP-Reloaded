// movie_menu.h - the museum's movie ring of the original ("Movie show" -> decide on an unlocked card: SubProc 14 movie_play, mn_moviemenu.cpp),
// ported from the original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f00c4 movie_play (the host's hand-off)   0x1faf58 inMovieMenu   0x1faf70 procMovieMenu   0x1faf98 outMovieMenu
//   0x2001a4 movie_libPlay(i) = moviePlay(movie_fileno[library_moviesort[i]])   (the host's player)
//
// The ring has no picture of its own: it plays the card's film and returns to the gallery.
//   inMovieMenu   (from introduction_train(0) at the gallery's state 8, tab 1)  photono = Get_Photono(); movie_states = 1
//   procMovieMenu (the menu chain, every tick)  movie_states != 0: movie_libPlay(_T_movieset[photono]); movie_states = 2
//   movie_play(0) (the sub-process handler, the next tick's first call)  movie_states == 2: outMovieMenu (BgmPlay(0x1c, 1); movie_states = 0),
//                 onBgWord, _com_autobgpic_menu, introduction_train(1) (the gallery again, the cursor kept), movie_states = 0
//
// The player is the host's: moviePlay blocks until the film ends or a skip key. The Pi lane's player has no decoder and returns after one frame
// (the original's timeline: the rows after the gallery's state 8 are movie_states 1, 2, then the gallery's state 2: the frame logged inside the
// player still reads 1), which is `Env::playerFrames` below: that many ticks of the ring pass before procMovieMenu's call finishes.
#pragma once

#include "../gamelogic/museum_viewer_data.h"

#include <cstdint>
#include <cstdlib>
#include <functional>

namespace dgf {
namespace moviemenu {

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void(int)> libPlay;        // movie_libPlay(i): i = _T_movieset[photono] (the host maps it to the film and plays it)
    std::function<void(int, int)> bgmPlay;   // BgmPlay(0x1c, 1) (outMovieMenu)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

struct Env {
    int playerFrames = 1;    // the ticks the host's player keeps procMovieMenu inside movie_libPlay (the lane's: 1)
};
// The film's duration is the host's, not the game's: the lane's CedarX stub (libxplayer_stub.c) completes the film from a thread ~70 ms of WALL time after PrepareAsync (prepared_thread:
// 20 ms + 50 ms), so the number of game ticks that fit in it depends on the pacing of the run: 1 .. 2 ticks in the free-running viewers1 capture, 10 ticks (SubProc 14 from ev 4065 to 4074, rows of
// 7 .. 12 ms) in the gated msb3 hold (tick-exact series b3). DGF_MOVIE_PLAYER_FRAMES=N sets the port's tick count (the b3 / b3o port runs use 10); default 1 = unchanged.
inline Env& env() {
    static Env e = [] {
        Env x;
        if (const char* v = std::getenv("DGF_MOVIE_PLAYER_FRAMES")) {
            const int n = std::atoi(v);
            if (n >= 0 && n < 1000) x.playerFrames = n;
        }
        return x;
    }();
    return e;
}

// -- the state ------------------------------------------------------------------------------------------------------------------
struct State {
    int st = 0;          // movie_states 0x6df320: 0 off, 1 asked, 2 played
    int photono = 0;     // 0x6df328: the card the film belongs to (Get_Photono() at the open)
    int wait = 0;        // the player's remaining ticks (host)
};
inline State& state() {
    static State s;
    return s;
}

// inMovieMenu (0x1faf58)
inline void inMovieMenu(int photono) {
    State& s = state();
    s.photono = photono;
    s.st = 1;
    s.wait = env().playerFrames > 0 ? env().playerFrames : 0;
}

// procMovieMenu (0x1faf70): returns whether the ring was live (the original returns movie_states != 0)
inline bool procMovieMenu() {
    State& s = state();
    if (s.st == 0) return false;
    if (s.wait > 0) {                      // still inside the host's player
        --s.wait;
        return true;
    }
    const int lib = (s.photono >= 0 && s.photono < 32) ? museum_viewer_data::kMovieset[s.photono] : -1;
    if (hooks().libPlay) hooks().libPlay(lib);
    s.st = 2;
    return true;
}

// outMovieMenu (0x1faf98)
inline void outMovieMenu() {
    if (hooks().bgmPlay) hooks().bgmPlay(0x1c, 1);
    state().st = 0;
}

// movie_play (0x1f00c4) with param_1 == 0, once per menu tick before the chain: at movie_states 2 the ring is closed.
// Returns -1 while the ring runs, 1 when the host continues with onBgWord, _com_autobgpic_menu and introduction_train(1).
inline int pollHandoff() {
    State& s = state();
    if (s.st != 2) return -1;
    outMovieMenu();
    return 1;
}

}  // namespace moviemenu
}  // namespace dgf
