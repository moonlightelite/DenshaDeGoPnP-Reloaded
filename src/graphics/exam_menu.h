// exam_menu.h - the Start Check ("exam", mn_exammenu.cpp): the per-frame state machine of the original's controller inspection.
//
// Originals (Ghidra + Binary Ninja pseudo-C and the Thumb disassembly, 2026-10-27):
//   exam_play(1)          0x1efe20  inExamMenu + initMenuPadPut + inTitPut(2) + entryExplainMsg(4)
//   inExamMenu            0x1f4120  Maxbrake_Exam = optiondata + 0x40; row = getIsDencon() - 2 of _T_exam_attrain / _T_exam_sptrain;
//                                   ExamState+4 = 0; exproc_alpha = 0x40; Entry_ExamMenuSprite(0); exam_conflg = getIsDencon(); ExamState = 1
//   Entry_ExamMenuSprite  0x1f3fd8  one attach group (start x = row word 2, y = 0, count = row word 4) with a 0.2 slowdown mover and one
//                                   sprite per table record (the host's job: it owns the sprite pool, see Hooks::entrySprites)
//   procExamMenu          0x1f417c  states 1 (one frame), 2 (fade in, 20 frames), 3 (the controller check), 6 (fade out, 20 frames), 8 (done)
//   Exam_Crossline        0x1f4780  the two cross lines; procExamMenu issues the same two boxes inline in states 2, 3 and 6
//   exam_play(0)          0x1efe20  state 8 -> outTitPut, cancelExplainMsg, outExamMenu, GameGo(1)  (the host's job: takeDone())
//
// The controller type is getIsDencon(). The table row is `type - 2` (type 2 = row 0, 3 = row 1, 4 = row 2); type 1 reads the five zero
// words in front of _T_exam_attrain (no sprites) and has no pass condition: the screen never passes until the type changes. When the
// type changes in state 3 the original rebuilds the illustration (Free_Attach, Entry_ExamMenuSprite, state 1: a full fade-in again),
// and a change to type 0 (the keyboard) leaves through state 6 at once.
//
// Everything outside the machine (sprite pool, mover, Paint_Color / Coating_Color writes, the two boxes, menuSe) goes through Hooks, called
// in the original's order, so the unit test can record the sequence and the renderer applies it to the real sprites.
#pragma once

#include <cstdint>

#include "../gamelogic/exam_menu_data.h"

namespace dgf::exam_menu {

namespace data = dgf::exam_menu_data;

inline constexpr int kMaxSprites = 6;                   // a row holds 0xa8 / 0x1c = 6 records
inline constexpr int kFadeFrames = 0x14;                // states 2 and 6 last 20 frames (cmp #0x13 at 0x1f4424 / 0x1f4690)
inline constexpr int kInitialPulse = 0x40;              // exproc_alpha = 0x40 (inExamMenu 0x1f4140; procExamMenu 0x1f4740)
inline constexpr float kFadeStep = 0.0500000007f;       // literal 0x3d4ccccd at 0x1f449c (state 2 / 6 alpha = colour alpha * 0.05 * frame)
inline constexpr uint32_t kCrosslineRgb = 0x007d8c5au;  // movw #0x8c5a / movt #0x7d (procExamMenu 0x1f4380, Exam_Crossline 0x1f478e)
inline constexpr uint32_t kPulseBase = 0x60808080u;     // Coating_Color corners 0 and 1 of a pulsing sprite (movw #0x8080 / movt #0x6080 at 0x1f45cc)
inline constexpr uint32_t kPulseTop = 0x60000000u;      // alpha byte of the pulse word (orr #0x60000000 at 0x1f45fa)

// The table row of a controller type: getIsDencon() - 2 (type 2 = row 0 ... type 4 = row 2, type 1 = row -1, the five zero words in front
// of the table: no sprites). Types outside 1..4 do not occur in the original's call chain (loot_play starts the check for 1..4 only,
// state 3 rebuilds for a nonzero change only); they are treated like type 1.
inline int tableRow(int type) { return (type >= 1 && type <= 4) ? type - 2 : -1; }
inline int rowOf(int type) { return tableRow(type) + 1; }            // index into data::kAtTrain
inline int spriteCount(int type) {
    const int c = data::kAtTrain[rowOf(type)][4];
    return c < 0 ? 0 : (c > kMaxSprites ? kMaxSprites : c);
}
inline const int32_t* spriteRec(int type, int i) { return &data::kSpRaw[tableRow(type) - data::kRawFirstRow][i * 7]; }
inline const int32_t* attachRow(int type) { return data::kAtTrain[rowOf(type)]; }
// The pulse flag word of sprite i as procExamMenu state 3 reads it: _TP_exam_sp (the row of the type the sprites were built for) +
// 0xa8 * (getIsDencon() - 2) + i * 0x1c + 0x18, i.e. the type offset is added twice (0x1f4636 .. 0x1f4648).
inline int32_t flagWord(int builtType, int controllerType, int i) {
    const int row = tableRow(builtType) + (controllerType - 2);
    if (row < data::kRawFirstRow || row >= data::kRawFirstRow + 8) return 0;
    return data::kSpRaw[row - data::kRawFirstRow][i * 7 + 6];
}

// colour word of table colour `ci` with alpha byte `a`: r | g << 8 | b << 16 | a << 24 (Paint_Color argument)
inline uint32_t colorWord(int ci, uint32_t a) {
    const int32_t* c = data::kColor[ci];
    return uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | (a << 24);
}
// alpha byte of the fade of state 2 (A * frame * 0.05f, 0x1f4330 .. 0x1f4368) and of state 6 ((A * 0.05f) * (20 - frame), 0x1f4680 ..)
inline uint32_t fadeInAlpha(int ci, int frame) {
    return uint32_t(uint64_t(float(data::kColor[ci][3]) * float(frame) * kFadeStep));
}
inline uint32_t fadeOutAlpha(int ci, int frame) {
    return uint32_t(uint64_t((float(data::kColor[ci][3]) * kFadeStep) * float(kFadeFrames - frame)));
}
// the pulsing sprites' corners 2 and 3 (0x1f45fa .. 0x1f4620): alpha 0x60, r = g = b = exproc_alpha
inline uint32_t pulseWord(int pulse) {
    const uint32_t p = uint32_t(pulse);
    return p | kPulseTop | (p << 8) | (p << 16);
}
// procExamMenu state 3, the pass test (0x1f4564 .. 0x1f471e), exactly as compiled: type 3 needs N and brake 8, type 4 N and
// Maxbrake_Exam <= brake (unsigned compare, bls at 0x1f46fa), type 2 N and brake 9; every other type (1, and 0 / 5+) never passes.
inline bool passes(int type, int noch, int brake, uint32_t maxbrakeExam) {
    if (type == 3) return noch == 0 && brake == 8;
    if (type == 4) return noch == 0 && maxbrakeExam <= uint32_t(brake);
    if (type == 2) return noch == 0 && brake == 9;
    return false;
}
// Does sprite i pulse in state 3 (0x1f4636 .. 0x1f4660)? The flag word is read with the type offset added twice (flagWord); while the
// controller is type 4 the sprites 1 and 2 pulse whatever the word says (cmp r8, #2; subs r3, r5, #1; cmp r3, #1; bhi 0x1f45c6).
// Flags 1 and 2 both end in the same coating (0x1f45f4 .. 0x1f4624).
inline bool pulses(int builtType, int controllerType, int i) {
    if (controllerType == 4 && uint32_t(i - 1) <= 1u) return true;
    const int32_t flag = flagWord(builtType, controllerType, i);
    return flag == 1 || flag == 2;
}

struct Inputs {
    int type = 0;     // getIsDencon()
    int noch = 0;     // _Noch  0x6d1a44
    int brake = 0;    // _Brake 0x6d1a3c
};

// Side effects of the original's functions, issued in its order.
struct Hooks {
    virtual ~Hooks() = default;
    virtual void freeAttach(int count) = 0;                          // Free_Attach(&exam_attach, count) 0x21f87c
    virtual void entrySprites(int type) = 0;                         // Entry_ExamMenuSprite(0) for the row of `type`
    virtual void positionSet(int x, int y) = 0;                      // Position_Set(&exam_attach, x, y) 0x21f83c
    virtual void paint(int sprite, uint32_t word) = 0;               // Paint_Color(sprite + 0x18, word) 0x21f7f0: all four corners
    virtual void coat(int sprite, uint32_t word, int corner) = 0;    // Coating_Color(sprite + 0x18, word, corner) 0x21f804
    virtual void crossline(uint32_t colorWord) = 0;                  // the two entryFastBox1 boxes with this colour word
    virtual void menuSe(int id) = 0;                                 // menuSe(2) 0x20a890
};

class Machine {
public:
    int state = 0;                  // ExamState         0x6dce20 (0 = off, 1 init, 2 fade in, 3 check, 6 fade out, 8 done)
    int frame = 0;                  // ExamState + 4     0x6dce24
    int pulse = kInitialPulse;      // exproc_alpha      0x6dce28
    int pulseAdd = 2;               // Exam_Key_Push()::exp_alpha_add 0x6096b4 (a static: inExamMenu does not reset it)
    int conflg = 0;                 // exam_conflg       0x6dce2c
    int type = 0;                   // the controller type whose row _TP_exam_at / _TP_exam_sp point at
    int count = 0;                  // DAT_006dce10: the sprites of that row
    uint32_t maxbrake = 0;          // Maxbrake_Exam     0x6dce1c (optiondata + 0x40, loaded at the open)

    // inExamMenu 0x1f4120
    void enter(int controllerType, uint32_t maxbrakeExam, Hooks& h) {
        maxbrake = maxbrakeExam;
        type = controllerType;
        frame = 0;
        pulse = kInitialPulse;
        count = spriteCount(type);
        h.entrySprites(type);
        conflg = controllerType;
        state = 1;
    }
    bool done() const { return state == 8; }

    // procExamMenu 0x1f417c, one MenuTask frame
    void step(const Inputs& in, Hooks& h) {
        switch (state) {
            case 1:
                state = 2;
                return;
            case 2: {
                const int n = count;
                for (int i = 0; i < n; ++i) {
                    const int ci = spriteRec(type, i)[5];
                    h.paint(i, colorWord(ci, fadeInAlpha(ci, frame)));
                }
                h.crossline((uint32_t(frame) * 6u << 24) | kCrosslineRgb);   // frame * 0x6000000 | 0x7d8c5a
                if (frame == 0) h.positionSet(attachRow(type)[0], attachRow(type)[1]);
                ++frame;
                if (frame > kFadeFrames - 1) {
                    for (int i = 0; i < n; ++i) {
                        const int ci = spriteRec(type, i)[5];
                        h.paint(i, colorWord(ci, uint32_t(data::kColor[ci][3])));
                    }
                    state = 3;
                    frame = 0;
                }
                return;
            }
            case 3:
                stepCheck(in, h);
                return;
            case 6: {
                const int n = count;
                for (int i = 0; i < n; ++i) {
                    const int ci = spriteRec(type, i)[5];
                    h.paint(i, colorWord(ci, fadeOutAlpha(ci, frame)));
                }
                h.crossline((uint32_t(kFadeFrames - frame) * 6u << 24) | kCrosslineRgb);
                ++frame;
                if (frame > kFadeFrames - 1) {
                    frame = 0;
                    state = 8;
                }
                return;
            }
            default:
                return;   // 0, 8 (and the unused 4, 5, 7): procExamMenu does nothing
        }
    }

private:
    void stepCheck(const Inputs& in, Hooks& h) {
        if (in.type != conflg) {
            const int old = type;
            conflg = in.type;
            if (in.type != 0) {
                h.freeAttach(count);
                frame = 0;
                pulse = kInitialPulse;
                type = in.type;
                count = spriteCount(type);
                h.entrySprites(type);
                state = 1;
            } else {
                h.positionSet(attachRow(old)[2], attachRow(old)[3]);
                frame = 0;
                state = 6;
            }
        }
        h.crossline(0x80000000u | kCrosslineRgb);                    // 0x807d8c5a
        if (passes(in.type, in.noch, in.brake, maxbrake)) {
            h.positionSet(attachRow(type)[2], attachRow(type)[3]);   // slide out: (600, 210)
            frame = 0;
            state = 6;
            h.menuSe(2);
        }
        pulse += pulseAdd;
        if (pulse > 0x7f) pulseAdd = -2;
        else if (pulse <= 0) pulseAdd = 2;
        for (int i = 0; i < count; ++i) {
            if (!pulses(type, in.type, i)) continue;
            h.coat(i, kPulseBase, 0);
            h.coat(i, kPulseBase, 1);
            h.coat(i, pulseWord(pulse), 2);
            h.coat(i, pulseWord(pulse), 3);
        }
    }
};

}  // namespace dgf::exam_menu
