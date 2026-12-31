// tlist_loader.h — the taikou timetable archives (V12/D14 lead).
// Each taikou/tlistNN_[01].dat is an ALLZ-wrapped DAT container:
//   +0x00  u32 "DAT\0" magic
//   +0x04  u32 object count
//   +0x08  {u32 offset, u32 size} x count — gap-free, last ends at EOF
//   each object body starts with a 9-word segment head:
//     {u32 0, u32 0, u32 tag, i32 -1, i32 -1, i32 -1, f32 routePosition,
//      u32 0, u32 segmentCursor}   with tag in {0xb6 (pass-run segment),
//      0xb7 (continuation), 0x15 (stop-run)}.
//   The body beyond the head is PURE 9-word pass-point records (same head
//   shape, the meters in body order); the segment size arithmetic is exact
//   (e.g. tlist08's 0x950 = 36-byte head + 65 x 36-byte records + 8 pad),
//   so no separate 16-byte cell stream exists.
//   The per-record cursor words are runtime-arena slot keys: they are
//   CONSTANT across every segment of one archive and ordered per pair
//   (each pass point is a {0xb6 pass, 0xb7 resume} pair ended by a lone
//   terminal 0xb6). The teitsu speed/time values live behind those slots
//   in the loaded arena — the shipped files carry meters + slot keys only.
#pragma once
#include <cstdint>
#include <vector>
#include <cstring>

namespace dgf {

struct TlistSegment {
    uint32_t tag = 0;          // 0xb6 / 0xb7 / 0x15 segment-kind marker
    float    pos = 0.0f;       // segment-head route position (meters)
    uint32_t cursor = 0;       // arena base key (per-file constant)
    uint32_t offset = 0;       // body offset within the DAT stream
    uint32_t size = 0;         // body size in bytes
};

struct TlistArchive {
    std::vector<TlistSegment> segments;
    uint32_t objectCount = 0;

    bool empty() const { return segments.empty(); }
};

// Decode an uncompressed tlist body (the ALLZ wrapper handled by the
// caller). Returns false when the DAT magic/count/offsets are inconsistent.
inline bool decodeTlistContainer(const uint8_t* data, size_t size,
                                 TlistArchive& out) {
    if (!data || size < 8) return false;
    uint32_t magic = 0;
    std::memcpy(&magic, data, 4);
    if (magic != 0x00544144u) return false;          // "DAT\0"
    uint32_t count = 0;
    std::memcpy(&count, data + 4, 4);
    if (count == 0 || count > 4096) return false;
    if (size < 8 + static_cast<size_t>(count) * 8) return false;

    out = TlistArchive{};
    out.objectCount = count;
    uint32_t prevEnd = 8 + count * 8;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t off = 0, sz = 0;
        std::memcpy(&off, data + 8 + i * 8, 4);
        std::memcpy(&sz, data + 12 + i * 8, 4);
        if (off < prevEnd || off + sz > size) return false;  // gap-free
        prevEnd = off + sz;
        if (sz < 36) continue;                         // head is 9 words
        TlistSegment seg;
        seg.tag = 0;
        std::memcpy(&seg.tag, data + off + 8, 4);      // {0,0,tag}
        if (seg.tag != 0xb6u && seg.tag != 0xb7u && seg.tag != 0x15u) {
            continue;   // junk objects (0xffff filler) are not segments
        }
        int32_t m = 0;
        std::memcpy(&m, data + off + 24, 4);           // the 7th word: pos
        seg.pos = *reinterpret_cast<const float*>(&m);
        uint32_t cursor = 0;
        std::memcpy(&cursor, data + off + 32, 4);      // the 9th word
        seg.cursor = cursor;
        seg.offset = off;
        seg.size = sz;
        out.segments.push_back(seg);
    }
    return !out.segments.empty() || count > 0;
}

// The pass-point record layer: STRICT 36-byte stride decoding, the
// evidence-locked layout of every tlist body — the segment is a single
// run of 36-byte slots from offset 0:
//   slot 0..N    alive records, all word-strict {0, 0, tag, -1, -1, -1,
//                f32 routeMeter, 0, u32 cursor}, tag in {0xb6 (pass),
//                0xb7 (resume/cancel), 0x15 (stop marker)}; the tags
//                interleave in position order as the pass sections
//                {0xb6 start, (0x15)*, 0xb7 end} — the b6/b7 bound the
//                corridor meters and the counts balance at the archive
//                level (92/92 on tlist08 -> walkTlistSections
//                reconstructs 92 spans). The segment
//                head IS the first alive record (its meter is
//                the archive's segment position, its cursor the arena
//                base key).
//   then         ONE 36-byte stream-terminator slot: {0xffff0000, -1,
//                0x0000ffff, -1, 0, 0, -1.0f (bf800000), 0, 0} — the
//                -1.0f sentinel closes the record stream.
//   + pad        8 bytes for run segments / 4 for stop segments.
// Segment size arithmetic closes exactly: a run 0x950 = 65 x 36 + 36 +
// 8; a stop 0x220 = 14 x 36 + 36 + 4 (so no separate 16-byte cell
// stream exists). The old hunting scan's totals coincidentally matched
// (92/92/132) but its matches were misaligned-window artifacts; the
// stride decoder counts the true slots.
struct TlistPoint {
    uint32_t tag = 0;
    float    pos = 0.0f;
    uint32_t cursor = 0;
};

// Stride-decodes the records of ONE segment body. Empties and fills
// `out`; returns the number of alive records walked (the head record
// included, the terminator slot excluded). A malformed head yields zero.
inline size_t walkTlistPoints(const uint8_t* data, size_t size,
                              std::vector<TlistPoint>& out) {
    out.clear();
    if (!data || size < 72) return 0;
    size_t off = 0;
    while (off + 36 <= size) {
        uint32_t w0 = 0, w2 = 0;
        std::memcpy(&w0, data + off, 4);
        std::memcpy(&w2, data + off + 8, 4);
        if (w0 == 0xffff0000u) break;         // terminator slot
        if (w0 != 0 || (w2 != 0xb6u && w2 != 0xb7u && w2 != 0x15u)) break;
        TlistPoint p;
        p.tag = w2;
        int32_t m = 0;
        std::memcpy(&m, data + off + 24, 4);
        p.pos = *reinterpret_cast<const float*>(&m);
        std::memcpy(&p.cursor, data + off + 32, 4);
        out.push_back(p);
        off += 36;
    }
    return out.size();
}


// The pass-section layer: the b6/b7 records are the PASS SECTIONS the
// teitsu corridor is built from. In route order the stream reads
//   {0xb6 start, (0x15 stop markers)*, 0xb7 end}
// per section — the b6 and its section's b7 bound the corridor meters
// (the section span), the 0x15s between them are that section's stop
// markers, and the b6/b7 counts balance at the archive level (92/92 on
// tlist08). Each section's speed/time targets live in the runtime arena
// at the slot addresses behind the cursor words (the b6 cursor = the
// target address); the shipped file carries the meters + slot keys only.
// The section walker reconstructs the spans — the D14 corridor candidates.
struct TlistSection {
    float    start = 0.0f;            // the 0xb6 meter
    float    end = 0.0f;              // the closing 0xb7 meter
    int      stopMarkers = 0;         // 0x15 records inside the span
    uint32_t startSlot = 0;           // the b6 cursor (arena target addr)
    uint32_t endSlot = 0;             // the b7 cursor
    bool     closed = false;
};

// Walks ONE segment body's records and reconstructs the pass sections:
// a section opens on 0xb6 and closes on the next 0xb7 (0x15s inside
// count as its stop markers). Empties and fills `out`.
inline void walkTlistSections(const uint8_t* data, size_t size,
                              std::vector<TlistSection>& out) {
    out.clear();
    std::vector<TlistPoint> pts;
    walkTlistPoints(data, size, pts);
    TlistSection cur;
    bool open = false;
    for (const TlistPoint& p : pts) {
        if (p.tag == 0xb6u) {
            if (open) { cur.end = cur.start; cur.closed = false; out.push_back(cur); }
            open = true;
            cur = TlistSection{};
            cur.start = p.pos;
            cur.startSlot = p.cursor;
        } else if (p.tag == 0xb7u && open) {
            cur.end = p.pos;
            cur.endSlot = p.cursor;
            cur.closed = true;
            out.push_back(cur);
            open = false;
        } else if (p.tag == 0x15u && open) {
            cur.stopMarkers++;
        }
    }
}

}  // namespace dgf
