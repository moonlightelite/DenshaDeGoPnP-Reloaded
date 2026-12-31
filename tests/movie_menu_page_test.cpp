// movie_menu_page_test.cpp - the museum's movie ring (graphics/movie_menu.h: inMovieMenu 0x1faf58, procMovieMenu 0x1faf70, outMovieMenu 0x1faf98,
// movie_play 0x1f00c4's hand-off) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree): the card's film
// index _T_movieset[photono] reaches movie_libPlay once, the ring reads 1 (asked) until the host's player returns and 2 (played) after, the next
// tick's hand-off closes it (BgmPlay(0x1c, 1), movie_states 0) and the lane's one-frame player keeps the ring at 1 for one more tick (the rows of
// the original's timeline: movie_states 1, 2, then the gallery).
#include <cstdint>
#include <cstdio>
#include <vector>

#include "gamelogic/museum_viewer_data.h"
#include "graphics/movie_menu.h"
using namespace dgf;
namespace mm = dgf::moviemenu;
namespace mvd = dgf::museum_viewer_data;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static std::vector<int> played;
static std::vector<std::vector<int>> bgm;

static void reset(int frames) {
    mm::state() = mm::State{};
    mm::env().playerFrames = frames;
    played.clear();
    bgm.clear();
    mm::hooks().libPlay = [](int lib) { played.push_back(lib); };
    mm::hooks().bgmPlay = [](int id, int arg) { bgm.push_back({id, arg}); };
}

int main() {
    // the table the ring reads: _T_movieset (0x42b..): the unlocked film indices, -1 for a card without one
    CHECK(mvd::kMovieset[0] == 0 && mvd::kMovieset[1] == 1 && mvd::kMovieset[2] == -1 && mvd::kMovieset[4] == 2 && mvd::kMovieset[31] == 0,
          "_T_movieset entries 0, 1, 2, 4, 31");

    // the lane's player (one frame): in -> 1; the first proc tick is inside the player, the second finishes the call
    reset(1);
    CHECK(mm::state().st == 0 && !mm::procMovieMenu() && played.empty(), "off: procMovieMenu does nothing and reports not live");
    CHECK(mm::pollHandoff() == -1 && bgm.empty(), "off: the hand-off waits");
    mm::inMovieMenu(4);
    CHECK(mm::state().st == 1 && mm::state().photono == 4, "inMovieMenu: movie_states 1, the card kept (Get_Photono)");
    CHECK(mm::pollHandoff() == -1, "asked: the hand-off waits");
    CHECK(mm::procMovieMenu() && mm::state().st == 1 && played.empty(), "tick 1: inside the player, still 1, no film yet");
    CHECK(mm::pollHandoff() == -1, "tick 2 start: the hand-off still waits (state 1)");
    CHECK(mm::procMovieMenu() && mm::state().st == 2, "tick 2: movie_libPlay returned, movie_states 2");
    CHECK(played.size() == 1 && played[0] == mvd::kMovieset[4], "movie_libPlay(_T_movieset[photono]) once, with the card's film index (2)");
    CHECK(mm::pollHandoff() == 1, "tick 3 start: movie_play(0) sees 2 and continues to the gallery");
    CHECK(mm::state().st == 0 && bgm.size() == 1 && bgm[0][0] == 0x1c && bgm[0][1] == 1, "outMovieMenu: BgmPlay(0x1c, 1), movie_states 0");
    CHECK(mm::pollHandoff() == -1 && bgm.size() == 1, "closed: nothing more to hand off");
    CHECK(!mm::procMovieMenu() && played.size() == 1, "closed: the proc is idle again");

    // a player that returns at once (no wait): the call finishes in the opening tick
    reset(0);
    mm::inMovieMenu(1);
    CHECK(mm::procMovieMenu() && mm::state().st == 2 && played.size() == 1 && played[0] == 1, "no wait: played in the first tick (film 1)");
    CHECK(mm::pollHandoff() == 1, "no wait: handed off the next tick");

    // a longer player keeps the ring asked for as many ticks
    reset(3);
    mm::inMovieMenu(8);
    for (int t = 0; t < 3; ++t) CHECK(mm::procMovieMenu() && mm::state().st == 1 && played.empty(), "three ticks inside the player");
    CHECK(mm::procMovieMenu() && mm::state().st == 2 && played.size() == 1 && played[0] == mvd::kMovieset[8], "the fourth tick finishes the call (film 5)");

    // a card outside the table (the original reads the table unguarded; the host maps -1 to no film)
    reset(0);
    mm::inMovieMenu(40);
    CHECK(mm::procMovieMenu() && played.size() == 1 && played[0] == -1 && mm::state().st == 2, "photono outside the table: film index -1, the ring still closes");

    if (failures) { std::printf("movie_menu_page_test: %d FAILED\n", failures); return 1; }
    std::printf("movie_menu_page_test: all checks passed\n");
    return 0;
}
