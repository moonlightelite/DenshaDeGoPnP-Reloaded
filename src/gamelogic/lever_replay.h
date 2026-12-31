// lever_replay.h - DGF_LEVER_REPLAY (audit tooling, default off): the INPUT LOG of an original run replayed into the port, tick by tick.
//
// The natural-drive census (tools/lane/orig_nat_census.sh, local/research/natural_drive_census_2026-11-12.md) drives the ORIGINAL with a wall-clock key driver, which no port script can
// reproduce. The frame gate logs the lever words of EVERY logic frame instead (timeline.csv: gc, notch 0x6d1a44, brake 0x6d1a3c, secs 0x6d360c, tcnt 0x6f03e0), and the original's registers
// are the inputs of ttTrainGo, so setting the port's state.notch / state.brake from that log makes the port's trajectory a function of the same inputs (the sequence audit measured the port's
// speed per clock tick equal to the original's to 4 digits over 519 ticks, local/research/sequence_audit_2026-11-11.md section 4b).
//
// The table is a text file made by tools/lane/nat_lever_table.py:
//     seg <k>                one LIVE segment of the original (a maximal run of timeline rows with GameCondition == 1 = running): one per leg
//     <secs> <tcnt> <notch> <brake> [<life> <acomp> [<swayX> <swayY> <roty>]]   one line per logic frame of the segment, in order (the registers AFTER that frame's update step; life 0x6d3300,
//                            comp_addviewcant 0x6d55d8, the cab sway offset the draw gets from the trainsway registers 0x6d55a8..0x6d55c8 and BgRend()::roty 0x6cd6b4 are optional)
//     tail <k>               the rows AFTER segment k up to the next live segment (the dwell after the stop, the station-result walk, the next leg's departure intro): the port's frames there carry the
//                            same row index j = (rows of the segment) + t, and the pins below apply to them too (the lever is not read outside a live segment)
// The port applies seg[j] to its live frames, the first frame that STARTS in MainMapMode::Run taking row 1 (row 0 is the original's frame that left the Start mode: its post-update snapshot already reads mainMapMode 2). Both runs advance the game clock by one tick per frame while the run is
// live, so the row's clock must equal the port's clock after the frame's update: check() compares it at the end of the frame and, on a mismatch, re-finds j by the clock inside +-kResync rows
// (the mismatches are counted and reported: a clock that does not track is a finding of its own, not something to hide).
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace dgf::lever {

struct Row {
    int secs = 0, tcnt = 0, notch = 0, brake = 0;
    int life = -1;
    float acomp = 0.0f;
    bool hasAcomp = false;
    float swx = 0.0f, swy = 0.0f, roty = 0.0f;   // columns 7..9: the cab sway offset the draw gets (x, y) and BgRend()::roty (0x6cd6b4) of the row
    bool hasSway = false;
};

class Replay {
public:
    static constexpr int kResync = 12;

    bool load(const char* path) {
        segs_.clear();
        tails_.clear();
        intail_ = false;
        FILE* f = std::fopen(path, "r");
        if (!f) return false;
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            if (line[0] == '#' || line[0] == '\n') continue;
            if (line[0] == 's' && line[1] == 'e' && line[2] == 'g') { segs_.emplace_back(); tails_.emplace_back(); intail_ = false; continue; }
            if (line[0] == 't' && line[1] == 'a' && line[2] == 'i' && line[3] == 'l') { intail_ = true; continue; }   // `tail <k>`: the rows after the live segment up to the next one
            Row r;
            float ac = 0.0f, sx = 0.0f, sy = 0.0f, ro = 0.0f;
            const int nf = std::sscanf(line, "%d %d %d %d %d %f %f %f %f", &r.secs, &r.tcnt, &r.notch, &r.brake, &r.life, &ac, &sx, &sy, &ro);
            if (nf >= 4 && !segs_.empty()) {
                if (nf < 5) r.life = -1;
                if (nf >= 6) { r.acomp = ac; r.hasAcomp = true; }
                if (nf == 9) { r.swx = sx; r.swy = sy; r.roty = ro; r.hasSway = true; }
                (intail_ ? tails_.back() : segs_.back()).push_back(r);
            }
        }
        std::fclose(f);
        return !segs_.empty();
    }
    bool loaded() const { return !segs_.empty(); }
    // The pins of a frame OUTSIDE a live segment (the dwell after a stop, the result walk, the departure intro of the next leg): `seg` = the live segment before it, `j` = the live-edge row index the port
    // counts through those frames (original L - L_edge), so tail row t = j - (rows of the segment). false: no row (nothing to pin).
    bool tailRow(int seg, int j, Row& out) const {
        if (seg < 0 || seg >= static_cast<int>(tails_.size())) return false;
        const int t = j - static_cast<int>(segs_[static_cast<size_t>(seg)].size());
        if (t < 0 || t >= static_cast<int>(tails_[static_cast<size_t>(seg)].size())) return false;
        out = tails_[static_cast<size_t>(seg)][static_cast<size_t>(t)];
        return true;
    }
    // The row the live frame just took (after next() returned true)
    const Row& currentRow() const { return segs_[static_cast<size_t>(seg_)][static_cast<size_t>(j_)]; }
    int segments() const { return static_cast<int>(segs_.size()); }
    int currentSegment() const { return seg_; }

    // The lever of the next live frame. `liveEdge` = this frame is the first of a live stretch (the previous frame was not live): the next segment starts.
    // Returns false when the log has no row for this frame (past the end of the segment / no segment left): the caller leaves the lever alone.
    bool next(bool liveEdge, int& notch, int& brake) {
        if (liveEdge) { ++seg_; j_ = 1; } else { ++j_; }   // row 0 = the transition frame (the snapshot after the update step that left the start state already reads Run): the first frame that STARTS live is row 1
        if (seg_ < 0 || seg_ >= segments()) return false;
        const auto& s = segs_[static_cast<size_t>(seg_)];
        if (j_ < 0 || j_ >= static_cast<int>(s.size())) { ++pastEnd_; return false; }
        notch = s[static_cast<size_t>(j_)].notch;
        brake = s[static_cast<size_t>(j_)].brake;
        const Row& cur = s[static_cast<size_t>(j_)];
        const Row& prv = s[static_cast<size_t>(j_ > 0 ? j_ - 1 : 0)];
        // DGF_LIFE_PIN=1 (harness pin, default off; coverage census 2026-11-12): the life the frame STARTS with is the previous row's (the original's register after that frame's update step). The
        // census driver's life keeper (tools/lane/orig_nat_census.sh KEEPLIFE, a 20 ms thread) restores a penalty inside the same logic frame, so the timeline never shows the drop and no row
        // is a "rise": the port charged the same penalties on its own, never got them back and was Game Over (life 0) 2 700 ticks into the Chuo 23 replay while the original stood at 50.
        static const bool lifePin = [] { const char* e = std::getenv("DGF_LIFE_PIN"); return e != nullptr && e[0] == '1' && e[1] == '\0'; }();
        lifeUp_ = (cur.life >= 0 && (liveEdge || (prv.life >= 0 && cur.life > prv.life)));   // the first row of a leg also sets the life: the census driver's restores often fall into the result walk / intro between two legs   // the original's life rose between two rows (its census driver restored it, KEEPLIFE): the port is set to that value
        life_ = cur.life;
        if (lifePin && !liveEdge && j_ > 0 && prv.life >= 0) { lifeUp_ = true; life_ = prv.life; }
        acompOn_ = cur.hasAcomp;
        acomp_ = cur.acomp;
        return true;
    }
    // after next() returned true: the original's life rose at this row (the value to restore), and the original's comp_addviewcant of this row (0x6d55d8)
    bool lifeRestore(int& life) const { if (lifeUp_) life = life_; return lifeUp_; }
    bool acomp(float& v) const { if (acompOn_) v = acomp_; return acompOn_; }
    // The end of the frame (after the update): the port's clock against the row the lever came from. Returns the clock error in rows (0 = tracks), re-synchronises j on a mismatch.
    int check(int secs, int tcnt) {
        if (seg_ < 0 || seg_ >= segments()) return 0;
        const auto& s = segs_[static_cast<size_t>(seg_)];
        if (j_ < 0 || j_ >= static_cast<int>(s.size())) return 0;
        if (s[static_cast<size_t>(j_)].secs == secs && s[static_cast<size_t>(j_)].tcnt == tcnt) return 0;
        ++mismatches_;
        for (int d = 1; d <= kResync; ++d) {
            for (int sgn : {-1, 1}) {
                const int k = j_ + sgn * d;
                if (k >= 0 && k < static_cast<int>(s.size()) && s[static_cast<size_t>(k)].secs == secs && s[static_cast<size_t>(k)].tcnt == tcnt) {
                    j_ = k;
                    return sgn * d;
                }
            }
        }
        return 9999;
    }
    int mismatches() const { return mismatches_; }
    int pastEnd() const { return pastEnd_; }
    int row() const { return j_; }

private:
    std::vector<std::vector<Row>> segs_;
    std::vector<std::vector<Row>> tails_;
    bool intail_ = false;
    int seg_ = -1;
    int j_ = -1;
    int mismatches_ = 0;
    int pastEnd_ = 0;
    bool lifeUp_ = false, acompOn_ = false;
    int life_ = -1;
    float acomp_ = 0.0f;
};

}  // namespace dgf::lever
