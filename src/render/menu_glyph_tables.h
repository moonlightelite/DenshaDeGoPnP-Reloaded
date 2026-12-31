// menu_glyph_tables.h
//
// Byte-exact menu glyph tables for the original Densha de Go (PSP) MMenu,
// dumped from the original binary (Ghidra program "dgf", ARM/Thumb-2) and
// REVA-verified. These tables index menu_mem_us.dat (CD file 0x15, 706
// entries) — NOT the 294-entry FJ pack. The indices are post-alias (the
// original's ReplaceUsMenuTexture chain @0x43269c rebinds high-index slots
// onto low-index source textures; the reimpl replays that chain in
// setMenuUsMem).
//
// Menu type IDs (menu_entrytable @0x616918):
//   0=TOP  1=Museum  2=Options  3=Intro  4=Inspection  5=Display
//   6=Volume  7=Controller  8=LoadSave  9=Default  10=Continue
//   11=Yamanote  12=Chuo  13=Osaka  14=Tokaido  15=Conductor
//
// Types 3/4/9 (Intro/Inspection/Default) use FJ-queue sprite functions —
// no US glyph tables.
//
// Row-word roles:
//   5-word types (0x14 stride): {w0, w1, glyphA, glyphB, glyphC}
//   0x50 non-line types (0x50 stride): w0..w6 functional, rest 0
//   Line types retain all 20 words (0x50 stride); Chuo row 4 also uses w13.
//     w0=428 row-bg, w1=427 bg2, w2=426 icon-bg (Yamanote cycles 634-637),
//     w3=station-name chip, w4/w5=station-name JP/EN pair, w6/w7=small
//     variants, w8=thumbnail, w9/w11=cost/time ints (digits 332-341),
//     w10=580 cell-bg, w12=badge (runtime → rank+0x15a, or 645 Conductor).

#ifndef DENSHA_DE_GO_MENU_GLYPH_TABLES_H
#define DENSHA_DE_GO_MENU_GLYPH_TABLES_H

#include <cstdint>

namespace dgf {
namespace menu {

// ── 5-word tables (0x14 stride, {w0,w1,glyphA,glyphB,glyphC}) ──────────
// TOP (4 rows) @0x61e2e8
static const uint32_t kTopGlyphs[4][5] = {
    {1, 0, 602, 468, 675},
    {1, 0, 607, 469, 681},
    {1, 0, 608, 470, 682},
    {1, 0, 609, 471, 683},
};
// Museum (2 rows) @0x61e158
static const uint32_t kMuseumGlyphs[2][5] = {
    {1, 0, 610, 472, 679},
    {1, 0, 611, 473, 680},
};
// Options (5 rows) @0x61dfc8
static const uint32_t kOptionsGlyphs[5][5] = {
    {1, 0, 612, 474, 684},
    {1, 0, 613, 475, 685},
    {1, 0, 614, 476, 686},
    {1, 0, 603, 477, 687},
    {1, 0, 604, 478, 688},
};
// Continue (2 rows) @0x61c538
static const uint32_t kContinueGlyphs[2][5] = {
    {1, 0, 605, 499, 642},
    {1, 0, 606, 498, 379},
};

// ── 0x50 non-line tables (functional w0..w6, rest 0) ──────────────────
// Display (6 rows) @0x61d988
static const uint32_t kDisplayGlyphs[6][7] = {
    {3, 2, 429, 479, 380, 324, 390},
    {3, 2, 430, 480, 380, 324, 323},
    {3, 2, 431, 481, 380, 324, 323},
    {3, 2, 432, 482, 380, 324, 323},
    {3, 2, 433, 483, 380, 324, 323},
    {3, 2, 434, 492, 380, 324, 323},
};
// Volume (7 rows) @0x61d348
static const uint32_t kVolumeGlyphs[7][7] = {
    {3, 2, 689, 486, 0, 0, 0},
    {3, 2, 690, 487, 380, 327, 328},
    {3, 2, 691, 488, 381, 4, 0},
    {3, 2, 694, 490, 381, 4, 0},
    {3, 2, 692, 489, 381, 4, 0},
    {3, 2, 693, 491, 381, 4, 0},
    {3, 2, 695, 492, 0, 0, 0},
};
// Controller (2 rows) @0x61cd08
static const uint32_t kControllerGlyphs[2][7] = {
    {369, 373, 493, 377, 375, 371, 0},
    {370, 374, 494, 378, 376, 372, 0},
};
// LoadSave (3 rows) @0x61c6c8
static const uint32_t kLoadSaveGlyphs[3][7] = {
    {3, 2, 547, 496, 678, 0, 0},
    {3, 2, 548, 495, 677, 0, 0},
    {3, 2, 551, 497, 380, 324, 323},
};

// ── Line tables (20×u32 rows; w13-19=0) ───────────────────────────────
// Yamanote (11 rows) @0x61bef8; full original 0x50-byte stride.
static constexpr uint32_t kYamanoteGlyphs[11][20] = {
    {428, 427, 634, 436, 595, 578, 460, 463, 673, 25, 580, 26, 351, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 635, 437, 595, 578, 460, 463, 673, 25, 580, 26, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 636, 438, 585, 578, 457, 462, 673, 43, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 637, 439, 595, 578, 458, 461, 673, 25, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 634, 440, 595, 578, 457, 461, 673, 27, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 635, 441, 581, 578, 459, 461, 673, 25, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 636, 442, 585, 578, 460, 461, 674, 25, 580, 43, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 637, 443, 595, 578, 459, 461, 674, 43, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 634, 444, 585, 578, 457, 461, 674, 43, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 635, 445, 585, 578, 458, 465, 674, 25, 580, 25, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 636, 446, 581, 578, 460, 464, 674, 25, 580, 26, 343, 0, 0, 0, 0, 0, 0, 0},
};
// Tokaido (18 rows) @0x61ac38; full original 0x50-byte stride.
static constexpr uint32_t kTokaidoGlyphs[18][20] = {
    {428, 427, 426, 436, 586, 554, 459, 461, 672, 122, 580, 123, 351, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 437, 586, 554, 459, 461, 672, 122, 580, 132, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 438, 589, 556, 457, 461, 672, 117, 580, 144, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 439, 584, 554, 458, 461, 672, 117, 580, 144, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 440, 588, 555, 459, 461, 672, 117, 580, 144, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 441, 586, 554, 458, 461, 671, 144, 580, 132, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 442, 589, 556, 459, 461, 671, 144, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 443, 585, 554, 460, 465, 671, 144, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 444, 588, 555, 457, 461, 671, 144, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 445, 594, 569, 457, 464, 672, 117, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 446, 600, 570, 459, 463, 672, 84, 580, 144, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 447, 592, 571, 457, 462, 672, 117, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 448, 591, 572, 459, 465, 672, 117, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 449, 598, 573, 460, 465, 672, 117, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 450, 593, 569, 460, 463, 671, 84, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 451, 592, 571, 460, 461, 671, 84, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 452, 593, 574, 457, 465, 671, 84, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 453, 599, 575, 460, 463, 671, 84, 580, 117, 343, 0, 0, 0, 0, 0, 0, 0},
};
// Chuo (15 rows) @0x61b8b8; full original 0x50-byte stride.
static constexpr uint32_t kChuoGlyphs[15][20] = {
    {428, 427, 426, 436, 595, 553, 458, 463, 672, 33, 580, 53, 351, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 438, 584, 555, 458, 461, 672, 51, 580, 82, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 440, 584, 557, 459, 465, 672, 51, 580, 82, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 442, 584, 555, 458, 465, 671, 82, 580, 51, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 444, 584, 577, 457, 462, 671, 82, 580, 51, 51, 343, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 445, 596, 561, 457, 461, 672, 18, 580, 80, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 446, 590, 562, 460, 462, 672, 18, 580, 70, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 447, 597, 563, 458, 461, 672, 18, 580, 80, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 448, 583, 564, 460, 463, 672, 51, 580, 18, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 449, 582, 554, 457, 461, 672, 77, 580, 82, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 450, 596, 565, 458, 464, 671, 80, 580, 18, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 451, 590, 566, 457, 461, 671, 82, 580, 18, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 452, 596, 567, 457, 465, 671, 77, 580, 18, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 453, 583, 568, 457, 461, 671, 80, 580, 18, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 454, 582, 554, 459, 464, 671, 82, 580, 77, 343, 0, 0, 0, 0, 0, 0, 0},
};
// Osaka (13 rows) @0x61b278; full original 0x50-byte stride.
static constexpr uint32_t kOsakaGlyphs[13][20] = {
    {428, 427, 426, 436, 581, 553, 457, 461, 673, 87, 580, 86, 351, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 437, 581, 578, 457, 461, 673, 87, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 438, 581, 578, 459, 463, 673, 94, 580, 89, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 439, 581, 578, 458, 465, 673, 94, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 440, 581, 578, 457, 463, 673, 87, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 441, 581, 578, 458, 461, 673, 94, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 442, 581, 578, 460, 462, 674, 84, 580, 87, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 443, 581, 578, 459, 461, 674, 88, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 444, 581, 578, 457, 461, 674, 84, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 445, 581, 578, 460, 463, 674, 94, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 446, 581, 578, 457, 461, 674, 94, 580, 87, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 447, 588, 559, 458, 465, 672, 94, 580, 84, 343, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 448, 589, 560, 460, 461, 672, 87, 580, 94, 343, 0, 0, 0, 0, 0, 0, 0},
};
// Conductor (4 rows) @0x61a5f8; full original 0x50-byte stride.
static constexpr uint32_t kConductorGlyphs[4][20] = {
    {428, 427, 426, 436, 585, 578, 458, 465, 674, 25, 580, 25, 645, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 437, 595, 554, 458, 463, 672, 33, 580, 70, 645, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 438, 581, 578, 457, 463, 673, 94, 580, 94, 645, 0, 0, 0, 0, 0, 0, 0},
    {428, 427, 426, 439, 586, 554, 458, 461, 671, 144, 580, 132, 645, 0, 0, 0, 0, 0, 0, 0},
};

// StartCheck (4 rows) @0x61d348; full original 0x50-byte stride. The
// controller-setting screen's sprite records (2026-10-04, dumped from the
// ELF data segment: 4 rows, w0=3 w1=2, the title/illustration/arrow
// elements per row). NOTE (addendum 260): this table = the OPTIONS'
// records — menu type 6 = the Options/BGM screen, NOT StartCheck. Kept as
// the reference dump.
static constexpr uint32_t kStartCheckGlyphs[4][20] = {
    {3, 2, 689, 486, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {3, 2, 690, 487, 380, 327, 328, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {3, 2, 691, 488, 381, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {3, 2, 694, 490, 381, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};

// ── _T_exam_attrain @0x609434 / _T_exam_sptrain @0x609470 (2026-10-04,
// the ELF dump — the controller-check screen's own sprite system) ────────
// The attr = 3 controller types × 5 words {?, ?, canvasW, y, spriteCount}.
// The sp = 3 types × 6 records × 7 words {glyph, layer, xOff, yOff, ?,
// attachSlot, ?}; the positions = canvas-center-relative: the drawn x =
// canvasW/2 − txmW/2 + xOff, the y = 210 − txmH/2 + yOff (the 600x420
// canvas). The type2 = the standard controller (the EB pass: the Notch 0
// + the Brake 9), the type3 = the type 3 (the Brake 8), the type4 = the
// type 4 (the >= Maxbrake_Exam).
struct ExamSpriteRec { uint32_t glyph, layer; int32_t xOff, yOff; uint32_t w4, slot, w6; };
static constexpr uint32_t kExamAttrain[3][5] = {
    {0, 0, 600, 210, 5},
    {0, 0, 600, 210, 5},
    {0, 0, 600, 210, 6},
};
static constexpr ExamSpriteRec kExamSptrain[3][6] = {
    {   // type 2 (the standard controller)
        {257, 3, 55, 0, 0, 5, 0},
        {266, 2, 90, 20, 0, 3, 2},
        {267, 2, -70, 30, 0, 3, 1},
        {265, 3, 0, 100, 0, 0, 0},
        {255, 4, 0, 0, 0, 4, 0},
        {0, 0, 0, 0, 0, 0, 0},
    },
    {   // type 3
        {258, 3, 0, 0, 0, 5, 0},
        {267, 2, 78, 20, 0, 3, 1},
        {267, 2, -74, 20, 0, 3, 1},
        {265, 3, 0, 100, 0, 0, 0},
        {255, 4, 0, 0, 0, 4, 0},
        {0, 0, 0, 0, 0, 0, 0},
    },
    {   // type 4
        {259, 3, 0, 0, 0, 5, 0},
        {266, 1, 80, 0, 0, 3, 2},
        {266, 1, -60, 0, 0, 3, 2},   // ELF word at 0x6095f8 + 8 = -60 (this dump said -76); the live tables: gamelogic/exam_menu_data.h
        {265, 3, 0, 100, 0, 0, 0},
        {255, 4, 0, 0, 0, 4, 0},
        {260, 2, 86, 34, 3072, 3, 0},
    },
};

// ── pmenufunc0 grids (BSS @0x6f5874, {w0,w1,w2,w3}) ──────────────────
// Row k: X = w0 − w2·k; Y = w1 + (w3+56)·k.
struct PmenuGrid {
    float w0, w1, w2, w3;
};
// TOP @0x21f4e0
static const PmenuGrid kTopGrid = {250.0f, 120.0f, 60.0f, 10.0f};
// rimit3 @0x21f4f0
static const PmenuGrid kRimit3Grid = {238.0f, 100.0f, 54.0f, 52.0f};
// rimit2 @0x21f4c0
static const PmenuGrid kRimit2Grid = {188.0f, 135.0f, 54.0f, 73.0f};
// line grid @0x21f224 (w0=150 loaded as a code immediate)
static const PmenuGrid kLineGrid = {150.0f, 120.0f, 34.0f, 10.0f};

// ── _T_xyz_selection @0x61a5b8 (5×0xc {depth,x_px,y_px}) ───────────────
// One entry per word in the 5-word table. Byte-exact field semantics
// (verified by the MenuSpriteLayout scout): depth = engine GE depth value
// (depth/256, NOT an offset); x = X offset in pixels; y = Y offset in pixels.
// Flow: x -> setSprAttach arg4 -> child[+4] -> procSprAttach rec+0x18 =
// group_x + x (posX); y -> arg5 -> child[+8] -> rec+0x1c = group_y + y (posY);
// depth -> rec+0x08 -> drain @0x1b1350 cmd.depth = depth/256.
struct XyzSelection {
    int depth, x, y;
};
// _T_change_chuotbl @0x432970, followed by route metadata base indices.
static constexpr int32_t kChuoAndRouteIndices[21] = {
    0, 2, 4, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 0,
    0, 11, 30, 43, 61,
};
static const XyzSelection kXyzSelection[5] = {
    {3, 0, 0},
    {5, 58, 3},
    {4, 79, 6},
    {2, 8, 4},
    {4, 70, 36},
};

// _T_xyz_trainselection @0x6195e8: thirteen base row sprites.
static constexpr XyzSelection kXyzTrainSelection[13] = {
    {4, 0, 0},
    {6, 60, 4},
    {5, 3, 4},
    {3, 62, 6},
    {3, 92, 6},
    {3, 92, 6},
    {3, 332, 4},
    {3, 364, 4},
    {3, 145, 26},
    {3, 205, 26},
    {3, 260, 32},
    {3, 280, 26},
    {2, 0, 50},
};

// ── _T_xyz_trainselection_plus @0x6194c8 (18×0x10 {depth,x,y,glyph}) ─
// Line-type sprite layout. Dispatch: normal item→e0-5; item==-1→e6-11;
// item==-2→e12-17 (glyph runtime-patched digit+0x14c). X=w1, Y=w2, depth=w0.
struct XyzTrainPlus {
    int depth, x, y, glyph;
};
static const XyzTrainPlus kXyzTrainPlus[18] = {
    {4, 62, 26, 646}, {4, 77, 26, 646}, {4, 92, 26, 646},
    {4, 107, 26, 646}, {4, 122, 26, 646}, {0, 0, 0, 0},
    {4, 90, 25, 645}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0},
    {4, 124, 26, 332}, {4, 112, 26, 332}, {4, 100, 26, 332},
    {4, 88, 26, 332}, {4, 76, 26, 332}, {4, 64, 26, 332},
};

// _T_color_selection @0x61a1f8: first five slots used by TOP.
// Each slot contains four RGBA corners, each channel an original u32.
// Read from Ghidra memory; Command_Color_Open (Ghidra + BN 0x21ae44)
// scales slot-0 RGB and all other slots' alpha by the selection percentage.
static constexpr uint32_t kTopColors[5][4][4] = {
    {{92,113,112,128}, {92,113,112,128}, {92,113,112,128}, {25,56,49,128}},
    {{30,46,42,128}, {30,46,42,64}, {30,46,42,128}, {30,46,42,64}},
    {{86,106,100,128}, {86,106,100,128}, {86,106,100,128}, {86,106,100,128}},
    {{128,128,128,128}, {128,128,128,128}, {128,128,128,128}, {128,128,128,128}},
    {{86,106,100,128}, {86,106,100,128}, {86,106,100,128}, {86,106,100,128}},
};

// ── MMenu_Gettop @0x219c44 scroll window ─────────────────────────────
// visible = min(print_rimit, count);
// top = sel − visible/2 + (visible%2==0 ? 1 : 0);
// clamp(top, 0, count−visible).
inline int menuGettop(int sel, int count, int print_rimit) {
    int visible = print_rimit < count ? print_rimit : count;
    if (visible < 1) visible = 1;
    int top = sel - visible / 2 + (visible % 2 == 0 ? 1 : 0);
    int maxTop = count - visible;
    if (top < 0) top = 0;
    if (top > maxTop) top = maxTop;
    return top;
}

// ── Per-type row counts (menu_entrytable @0x616918) ──────────────────
static const int kMenuRowCount[16] = {
    4,  2, 5, 4, 2, 6, 7, 2,  // 0=TOP..7=Controller
    3,  2, 2, 11, 15, 13, 18, 4  // 8=LoadSave..15=Conductor
};

// ── Per-type flanking-arrow rows (menu_entrytable @0x616918 first word) ──
// Each menu's two Entry_MenuArrowSprite arrows live in the command_attach
// rows right after its data rows (row count + 0/+1).
static const int kMenuArrowRow[16] = {
    4,  2, 2, 5, 4, 2, 6, 7,  // 0=TOP..7=Controller
    2,  3, 2, 11, 15, 13, 18, 4  // 8=LoadSave..15=Conductor
};

// ── titputdata @0x60dd00: the title glyph entries ─────────────────────
// Six glyph IDs per entry (main title + five auxiliary labels), indexed by
// the inTitPut(param) value, textured from the FJ pack (CD file 0x16 =
// menu_mem_fj.dat). 0 = the auxiliary label stays hidden. The line menus
// use entries 5-8 (Yamanote/Chuo/Osaka/Tokaido), the conductor entry 1,
// the TOP menu entry 0.
static const int kTitputEntries[14][6] = {
    {0x3a, 0x25, 0x26, 0x27, 0x28, 0},    // 0: TOP
    {0x3b, 0x29, 0x2a, 0, 0, 0},          // 1: conductor
    {0x3c, 0x2d, 0, 0, 0, 0},             // 2
    {0x3d, 0x2e, 0x2f, 0, 0, 0},          // 3
    {0x3e, 0x30, 0x31, 0x32, 0x33, 0x34}, // 4
    {0x48, 0x29, 0x2a, 0, 0, 0},          // 5: Yamanote
    {0x49, 0x29, 0x2a, 0, 0, 0},          // 6: Chuo
    {0x4a, 0x29, 0x2a, 0, 0, 0},          // 7: Osaka
    {0x4b, 0x29, 0x2a, 0, 0, 0},          // 8: Tokaido
    {0x3f, 0x2b, 0x2c, 0, 0, 0},          // 9
    {0x40, 0x2b, 0x2c, 0, 0, 0},          // 10
    {0x41, 0x35, 0x36, 0x37, 0, 0},       // 11
    {0x42, 0x2b, 0, 0, 0, 0},             // 12
    {0x43, 0x38, 0x39, 0, 0, 0},          // 13
};

}  // namespace menu
}  // namespace dgf

#endif  // DENSHA_DE_GO_MENU_GLYPH_TABLES_H
