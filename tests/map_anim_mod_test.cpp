// Locks the MapAnimMod (0x1ef050) port against the disassembly.
// Covers the per-record stage map-animation state machine:
//   - null sequence_table or negative frame_index: no change (cbz / blt).
//   - per frame: frame_index is incremented (written back BEFORE the limit
//     read) and compared SIGNED and STRICT (bgt) against the current
//     sequence record's +0x04 frame_limit_or_duration.
//   - on advance: the FOLLOWING record's +0x04 is read, frame_index is reset
//     to 0, sequence_index advances by 1, and a negative following limit
//     (the wrap sentinel) returns sequence_index to 0.
//   - the increment wraps in 32 bits (INT32_MAX -> INT32_MIN).
// The sequence record's +0x00 authored-payload word and the tag's model_id
// are never read or written.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_anim_mod.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

int main() {
  // 8-byte sequence records {authoredPayload00 (unread), frameLimitOrDuration}:
  // seq 0 limit 2, seq 1 limit 1, seq 2 limit 3, seq 3 = negative wrap sentinel.
  static MapOkiAnimSequence seq[4] = {
      {0x11111111, 2},
      {0x22222222, 1},
      {0x33333333, 3},
      {0x44444444, -1},
  };
  MapOkiAnimSequence seqBefore[4];
  std::memcpy(seqBefore, seq, sizeof(seqBefore));
  static MAP_OKI_ANIM_TAG tag;

  auto makeTag = [&](int seqIdx, int frame) {
    std::memset(&tag, 0, sizeof(tag));
    tag.modelId = 7;
    tag.sequenceTable = seq;
    tag.sequenceIndex = seqIdx;
    tag.frameIndex = frame;
  };

  // ── 1. null sequence_table: no change (0x1ef052 cbz) ────────────────────
  {
    makeTag(1, 5);
    tag.sequenceTable = nullptr;
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 5, "null table frame held");
    CHECK(tag.sequenceIndex == 1, "null table sequence held");
  }

  // ── 2. negative frame_index: no change (-1 is the blt boundary) ─────────
  {
    makeTag(0, -1);
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == -1, "frame -1 held");
    CHECK(tag.sequenceIndex == 0, "frame -1 sequence held");
    makeTag(2, -7);
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == -7, "frame -7 held");
    CHECK(tag.sequenceIndex == 2, "frame -7 sequence held");
  }

  // ── 3. plain per-frame advance: 0 -> 1 (1 > 2 false) ────────────────────
  {
    makeTag(0, 0);
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 1, "plain advance frame 1");
    CHECK(tag.sequenceIndex == 0, "plain advance sequence 0");
  }

  // ── 4. boundary: new frame == limit does NOT advance (strict bgt) ───────
  {
    makeTag(0, 1);  // seq 0 limit 2; new frame 2
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 2, "boundary frame == limit held at 2");
    CHECK(tag.sequenceIndex == 0, "boundary sequence unchanged");
  }

  // ── 5. advance at new frame > limit: seq 0 (limit 2) -> seq 1 ───────────
  {
    makeTag(0, 2);  // new frame 3 > 2
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 0, "advance frame reset to 0");
    CHECK(tag.sequenceIndex == 1, "advance sequence 0 -> 1");
  }

  // ── 6. seq 1 (limit 1): frame 0 -> 1, then 1 -> advance to seq 2 ────────
  {
    makeTag(1, 0);
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 1, "seq1 frame 0 -> 1 (1 > 1 false)");
    impl_MapAnimMod(&tag);  // new frame 2 > 1
    CHECK(tag.frameIndex == 0, "seq1 advance frame reset");
    CHECK(tag.sequenceIndex == 2, "seq1 advance -> sequence 2");
  }

  // ── 7. wrap: advance reads the negative following limit -> sequence 0 ───
  {
    makeTag(2, 3);  // new frame 4 > 3; next record (seq 3) limit -1 < 0
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 0, "wrap frame reset to 0");
    CHECK(tag.sequenceIndex == 0, "wrap sequence back to 0");
  }

  // ── 8. limit 0: first increment advances, negative next wraps to 0 ──────
  {
    static MapOkiAnimSequence seqZero[2] = {{0x55555555, 0}, {0x66666666, -1}};
    makeTag(0, 0);
    tag.sequenceTable = seqZero;
    impl_MapAnimMod(&tag);  // new frame 1 > 0; next limit -1 < 0
    CHECK(tag.frameIndex == 0, "limit0 frame reset");
    CHECK(tag.sequenceIndex == 0, "limit0 wrap to 0");
  }

  // ── 9. 32-bit wrap increment: INT32_MAX -> INT32_MIN (signed compare) ───
  {
    makeTag(0, INT32_MAX);  // adds r2,#1 wraps to INT32_MIN
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == INT32_MIN, "wraparound frame INT32_MIN");
    CHECK(tag.sequenceIndex == 0, "wraparound no advance (INT32_MIN < limit)");
  }

  // ── 10. full cycle: 9 calls from (seq 0, frame 0) returns to (0, 0) ─────
  //  (0,0) 1 (0,1) 2 (0,2) 3 (1,0) 4 (1,1) 5 (2,0) 6 (2,1) 7 (2,2)
  //   8 (2,3) 9 wrap -> (0,0)
  {
    makeTag(0, 0);
    for (int i = 0; i < 9; i++) impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 0, "cycle frame 0");
    CHECK(tag.sequenceIndex == 0, "cycle sequence 0");
    impl_MapAnimMod(&tag);
    CHECK(tag.frameIndex == 1, "cycle resume frame 1");
    CHECK(tag.sequenceIndex == 0, "cycle resume sequence 0");
  }

  // ── 11. read-only contract: sequence table and model_id untouched ───────
  {
    for (int i = 0; i < 4; i++) {
      CHECK(seq[i].authoredPayload00 == seqBefore[i].authoredPayload00,
            "sequence table payload untouched");
      CHECK(seq[i].frameLimitOrDuration == seqBefore[i].frameLimitOrDuration,
            "sequence table limit untouched");
    }
    CHECK(tag.modelId == 7, "model_id untouched");
  }

  std::printf(failures ? "map_anim_mod_test: %d FAIL\n" : "map_anim_mod_test: all PASS\n", failures);
  return failures ? 1 : 0;
}
