// tests/gfx_entry_sprites_test.cpp — Entry_Shadow (0x21f848) port check.
//
// Verifies the byte-exact port in graphics/entry_menu_sprites.h:
//   spmanage = *(p1 + (p3+4)*4);
//   sh = entrySprShade(spmanage, p6);
//   p4[p2] = sh;
//   shadeAlpha(sh, p5, p5/p6);
// by binding the entrySprShade / shadeAlpha seams to fakes that record the
// call shape, and checking every argument + the store.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "graphics/entry_menu_sprites.h"

using namespace dgf;

static int checks = 0;
#define CHECK(cond) do { \
    if (cond) { ++checks; } \
    else { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } \
} while (0)

// ── Fakes that record the seam calls ───────────────────────────────────────
static struct {
    void* manage = nullptr;
    int   tag = 0;
    bool  called = false;
    uintptr_t ret = 0;
} shadowRec;
static uintptr_t fakeEntrySprShade(void* manage, int tag) {
    shadowRec.manage = manage;
    shadowRec.tag = tag;
    shadowRec.called = true;
    return shadowRec.ret;
}

static struct {
    void* sh = nullptr;
    int   a = 0;
    int   d = 0;
    bool  called = false;
} alphaRec;
static void fakeShadeAlpha(void* sh, int a, int d) {
    alphaRec.sh = sh;
    alphaRec.a = a;
    alphaRec.d = d;
    alphaRec.called = true;
}
// ── Conductor (type 0xf) fakes: exercise entry_cmd[15] (slot 15) ─────────
// The conductor path (case 0xf in Entry_MenuCommandSprite_0) reads
// entry_cmd[15] at the always-executed tex-ID load and passes it to
// s_getTxm. Binding slot 15 to a known value and recording the tex ID
// verifies the conductor table is reached without an out-of-bounds access
// (the array must hold 16 slots; extent fix is the one-line entry_cmd[16]).
static struct {
    std::uint32_t texId = 0;
    bool getTxmCalled = false;
} txmRec;
static int texCalls = 0;
static int texIds[32]{};
static void* fakeGetTxm(void*, int texId) {
    if (texCalls < 32) texIds[texCalls] = texId;
    ++texCalls;
    txmRec.texId = static_cast<std::uint32_t>(texId);
    txmRec.getTxmCalled = true;
    return nullptr;
}
static int  fakeMenuGettop(void*) { return 0; }
alignas(8) static uint8_t playerData[80 * 0x4c + 8]{};
static uintptr_t fakeGetPlayerData() { return reinterpret_cast<uintptr_t>(playerData); }
static void* fakeAttachId(int, int, int, int) { return nullptr; }
static void* fakeMoveSlowdown(void*, void*, int, int, float) { return nullptr; }
static int spriteCalls = 0;
static menu_cmd_detail::RegSprite firstSprite;
static void* recordSprite(void*, void*, const void* reg) {
    if (spriteCalls++ == 0)
        firstSprite = *static_cast<const menu_cmd_detail::RegSprite*>(reg);
    return nullptr;
}
static int badgeX, badgeY;
static void* badgeAttached;
alignas(8) static uint8_t badgeSprite[0x78];
static void* recordBadgeSprite(void*, void*, const void*) { return badgeSprite; }
static void recordBadgeAttach(void*, int slot, void* sprite, int x, int y) {
    if (slot == 12) { badgeAttached = sprite; badgeX = x; badgeY = y; }
}
static int diagramCost = 25000, requestedDiagram = -1;
static void* fakeGameData(int index) { requestedDiagram = index; return &diagramCost; }
static int fakeCost(void* data) { return *static_cast<int*>(data); }

int main() {
    // Bind the seams to the fakes (the entry_detail seam pairs).
    entry_detail::bindSprShade(fakeEntrySprShade);
    entry_detail::bindAlpha(fakeShadeAlpha);

    // A fake _commandattach block: the (p3+4)-th slot holds the _spmanage*.
    // The port reads a 64-bit pointer at byte offset (p3+4)*4.
    alignas(8) std::uint8_t block[64] = {0};
    int fakeManageObj = 0x1234;
    void* fakeSpmanage = &fakeManageObj;
    const int p3 = 0;
    *reinterpret_cast<void**>(block + (p3 + 4) * 4) = fakeSpmanage;

    // The destination _sprshade** array.
    void* p4[4] = {nullptr, nullptr, nullptr, nullptr};
    const int p2 = 1;   // destination index
    const int p5 = 100; // alpha
    const int p6 = 4;   // shade tag (divisor)

    Entry_Shadow(block, p2, p3, p4, p5, p6);

    // entrySprShade was called with (fakeSpmanage, p6).
    CHECK(shadowRec.called);
    CHECK(shadowRec.manage == fakeSpmanage);
    CHECK(shadowRec.tag == p6);

    // p4[p2] received the claimed shadow.
    CHECK(p4[p2] == reinterpret_cast<void*>(shadowRec.ret));

    // shadeAlpha was called with (shadow, p5, p5/p6).
    CHECK(alphaRec.called);
    CHECK(alphaRec.sh == p4[p2]);
    CHECK(alphaRec.a == p5);
    CHECK(alphaRec.d == p5 / p6);
    // ── Conductor (type 0xf) fixture: exercises entry_cmd[15] (slot 15) ──
    {
        namespace mcd = menu_cmd_detail;
        // Raw context and independent resolved halfword arrays.
        alignas(8) std::uint8_t wk[0x60] = {0};
        int16_t counts[18]{}, extras[18]{}, items[18]{};
        const mcd::MenuCommandRows rows{counts, extras, items, 18};
        *reinterpret_cast<std::uint16_t*>(wk + 0x0)  = 0xf;  // type = conductor
        counts[0] = 0; // +1 for -1 item = sprite_max 1
        items[0] = -1;
        // Fake global data tables (host binds to real mirrors; tests fakes).
        alignas(4) std::uint8_t spriteMaxTbl[18 * 4] = {0};
        alignas(8) std::uint8_t cmdAttach[0x94 * 18] = {0};
        alignas(4) std::uint8_t printRimit[4]     = {0};
        alignas(8) std::uint8_t addr0[8]          = {0};
        alignas(4) std::uint8_t pmenufunc0[16]    = {0};
        // Leave room for the erroneous extra sprites too, so the red
        // regression reports the count mismatch without an out-of-bounds read.
        alignas(4) std::uint8_t xyzSel[256]       = {0};
        alignas(4) std::uint8_t xyzTrain[256]     = {0};
        alignas(4) std::uint8_t xyzTrainPlus[32 * 16] = {0};
        alignas(4) std::uint8_t txmDat[16]        = {0};
        mcd::sprite_max       = spriteMaxTbl;
        mcd::command_attach   = cmdAttach;
        mcd::print_rimit      = printRimit;
        mcd::addr_0           = addr0;
        mcd::pmenufunc0       = pmenufunc0;
        mcd::xyz_selection    = xyzSel;
        mcd::xyz_trainsel     = xyzTrain;
        mcd::xyz_trainsel_plus = xyzTrainPlus;
        mcd::dat_006dca74     = txmDat;
        // The conductor table (slot 15) — the OOB slot until the extent fix.
        alignas(4) std::uint8_t conductorTbl[0x50 * 2] = {0};
        conductorTbl[0] = 0x42;   // tex ID read at the always-executed load
        mcd::entry_cmd[15] = conductorTbl;   // OOB until entry_cmd[16]
        entry_detail::bindGetTxm(fakeGetTxm);
        mcd::bindMenuGettop(fakeMenuGettop);
        mcd::bindGetPlayerData(fakeGetPlayerData);
        entry_detail::bindAttachId(fakeAttachId);
        entry_detail::bindMoveSlowdown(fakeMoveSlowdown);
        Entry_MenuCommandSprite_0(0, wk, rows);
        // The conductor path read entry_cmd[15][0] and passed it to s_getTxm.
        CHECK(txmRec.getTxmCalled);
        CHECK(txmRec.texId == 0x42);

        // Both decompilers load int16 arrays with row*2 for counts,
        // item sentinels and extras. Row 1 must not read a halfword
        // spanning the last byte of item 0 and first byte of item 1.
        items[0] = 0;
        items[1] = -1;
        conductorTbl[0x50] = 0x43;
        txmRec.getTxmCalled = false;
        Entry_MenuCommandSprite_0(1, wk, rows);
        CHECK(*reinterpret_cast<std::uint32_t*>(spriteMaxTbl + 4) == 1);
        CHECK(txmRec.getTxmCalled && txmRec.texId == 0x43);

        items[1] = 0;
        extras[0] = 0;
        extras[1] = 2;
        Entry_MenuCommandSprite_0(1, wk, rows);
        CHECK(*reinterpret_cast<std::uint32_t*>(spriteMaxTbl + 4) == 2);

        // The TOP type must not enter the unsigned [11,15] line-menu branch.
        // A nonzero line-only extra count makes that error observable.
        *reinterpret_cast<std::uint16_t*>(wk) = 0;
        counts[0] = 5;
        extras[0] = 2;
        items[0] = 0;
        alignas(4) std::uint32_t topGlyphs[8] = {1, 0, 602, 468, 675};
        mcd::entry_cmd[0] = reinterpret_cast<std::uint8_t*>(topGlyphs);
        entry_detail::s_entrySprite = recordSprite;
        Entry_MenuCommandSprite_0(0, wk, rows);
        CHECK(*reinterpret_cast<std::uint32_t*>(spriteMaxTbl) == 5);
        CHECK(spriteCalls == 5);
        // Both decompilers: template at 0x432940, overridden scale at +20/+24.
        CHECK(firstSprite.flags == 0x8000);
        CHECK(firstSprite.f0c == 0xffffff9c);
        CHECK(firstSprite.f10 == 0);
        CHECK(firstSprite.f20 == 0x1001);
        CHECK(firstSprite.f24 == 0x1001);
        CHECK(firstSprite.f28 == 0);
        // Arrow template is 0x8000 (not 0x800000), with neutral tint.
        spriteCalls = 0;
        entry_detail::s_attachId = [](int, int x, int y, int) -> void* {
            static int coordinates[2];
            coordinates[0] = x; coordinates[1] = y;
            return coordinates;
        };
        entry_detail::s_moveSlowdown = [](void*, void*, int, int, float) -> void* {
            alignas(8) static uint8_t move[0x40]{};
            return move;
        };
        Entry_MenuArrowSprite(0, 250, 120, -20, 22, 0);
        CHECK(txmRec.texId == 0x149);
        CHECK(firstSprite.flags == 0x8000);
        CHECK(firstSprite.f10 == 0x80808080);
        CHECK(menuAttachShadow(0).move != nullptr);
        auto* move = static_cast<uint8_t*>(menuAttachShadow(0).move);
        constexpr int target = 0x14 + 2 * sizeof(void*) + 8;
        CHECK(mcd::w(move, target) == 250 && mcd::w(move, target + 4) == 120);

        // Badge slot must read the player-data image, never xyz_selection,
        // and preserve host pointers through the row-zero sprite path.
        alignas(4) uint32_t lineGlyphs[5][18][20]{};
        alignas(4) int chuo[32]{};
        chuo[1] = 3;
        mcd::chuo_tbl = reinterpret_cast<uint8_t*>(chuo);
        entry_detail::s_entrySprite = recordBadgeSprite;
        entry_detail::s_setAttach = recordBadgeAttach;
        for (int type = 11; type <= 15; ++type) {
            mcd::entry_cmd[type] = reinterpret_cast<uint8_t*>(lineGlyphs[type - 11]);
        }
        for (int type = 11; type <= 15; ++type) {
            const int bases[] = {0, 11, 30, 43, 61};
            for (int row = 0; row < 2; ++row) {
              for (int rank = 0; rank <= 4; ++rank) {
                for (int notice = 0; notice <= 1; ++notice) {
                    std::memset(playerData, 0, sizeof(playerData));
                    std::memset(wk, 0, sizeof(wk));
                    std::memset(counts, 0, sizeof(counts));
                    std::memset(extras, 0, sizeof(extras));
                    std::memset(items, 0, sizeof(items));
                    const int index = bases[type - 11] + (type == 12 ? chuo[row] : row);
                    *reinterpret_cast<int*>(playerData + index * 0x4c + 8) = rank;
                    // Original Tokaido/conductor notice reads are row-relative.
                    const int noticeIndex = type >= 14 ? row : index;
                    *reinterpret_cast<int*>(playerData + noticeIndex * 0x4c + 0x4c) = notice;
                    *reinterpret_cast<uint16_t*>(wk) = type;
                    counts[row] = 13;
                    lineGlyphs[type - 11][row][12] = 351;
                    badgeAttached = nullptr;
                    Entry_MenuCommandSprite_0(row, wk, rows);
                    CHECK(badgeAttached == badgeSprite);
                    const bool ranked = notice == 0 && rank != 0 && (row != 0 || type == 15);
                    CHECK(txmRec.texId == (ranked ? 346u + rank : 351u));
                    const int expectedX = ranked ? 340 : (row == 0 && type != 15 ? 346 : 0);
                    CHECK(badgeX == expectedX);
                    CHECK(badgeY == (expectedX ? -30 : 0));
                }
              }
            }
        }
        // Locked route rows append six price digits, least significant
        // first, using diagram metadata rather than the previous X offset.
        std::memset(wk, 0, sizeof(wk));
        *reinterpret_cast<uint16_t*>(wk) = 15;
        counts[1] = 13;
        items[1] = -2;
        chuo[20] = 61; // type 15's base at chuo_tbl + 0x14 + type*4
        mcd::bindGetGameDataDirect(fakeGameData);
        mcd::bindGameDataCost(fakeCost);
        alignas(4) uint8_t colors[0x1500]{};
        mcd::color_train = colors;
        for (int value : {0, 25, 25000, 123456}) {
            diagramCost = value;
            requestedDiagram = -1;
            texCalls = 0;
            Entry_MenuCommandSprite_0(1, wk, rows);
            CHECK(requestedDiagram == 62);
            CHECK(texCalls == 19);
            int divisor = 1;
            for (int digit = 0; digit < 6; ++digit) {
                CHECK(texIds[13 + digit] == 332 + value / divisor % 10);
                const uint32_t alpha = digit == 0 || value >= divisor ? 128 : 0;
                for (int corner = 0; corner < 4; ++corner)
                    CHECK(mcd::w(colors, 0x124c + digit * 0x40 + corner * 0x10) == alpha);
                divisor *= 10;
            }
        }
        // All 18 rows must remain independent. Poison the original pointer
        // field area: interpreting it as inline halfwords must not work.
        std::memset(wk + 0x24, 0xa5, sizeof(wk) - 0x24);
        for (int row = 0; row < 18; ++row) {
            counts[row] = 1 + row % 2;
            extras[row] = row % 3;
            items[row] = row % 3 - 2;
            for (int slot = 0; slot < 20; ++slot)
                lineGlyphs[4][row][slot] = 1000 + row * 20 + slot;
        }
        for (int row = 0; row < 18; ++row) {
            const int expected = counts[row] + (items[row] == -2 ? 6 :
                                               items[row] == -1 ? 1 : extras[row]);
            texCalls = 0;
            Entry_MenuCommandSprite_0(row, wk, rows);
            CHECK(mcd::w(spriteMaxTbl, row * 4) == static_cast<uint32_t>(expected));
            CHECK(texCalls == expected);
            CHECK(texIds[expected - 1] == 1000 + row * 20 + expected - 1);
            CHECK(counts[row] == 1 + row % 2 && extras[row] == row % 3 && items[row] == row % 3 - 2);
        }
        texCalls = 0;
        Entry_MenuCommandSprite_0(-1, wk, rows);
        Entry_MenuCommandSprite_0(18, wk, rows);
        Entry_MenuCommandSprite_0(0, wk, {});
        CHECK(texCalls == 0);
    }

    std::printf("gfx_entry_sprites_test: %d checks passed\n", checks);
    return 0;
}
