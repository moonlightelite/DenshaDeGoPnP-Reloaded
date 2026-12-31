// src/graphics/menu_attach_shadow.h — the host-width shadow of the command_attach
// rows' attach / move pointers, shared by the menu-sprite builders
// (entry_menu_sprites.h) and by every port that resolves a row's attach or move
// record (allmenu_*, cursor2_move, menu_texmap). Self-contained (no
// native_ports.h) so those isolated headers and their tests can include it.
//
// The raw command_attach row (0x94 bytes, stride 0x94 at 0x6f32f0) uses 32-bit
// offsets +8 (attach) and +0xc (move) in the original ARM layout. On a 64-bit
// host a pointer is 8 bytes, so reading the row as a host `void*` at +0xc takes
// the 32-bit move word plus the next field (+0x10, the first sprite word), and a
// `void**` mirror with the ARM stride of 0x25 words is 0x128 bytes per row, not
// 0x94. The shadow array holds the full pointers, keyed by row index; the raw
// +8/+0xc 32-bit fields are kept intact for original-layout consumers (the
// builder writes both). On a 32-bit build the shadow holds the same value as the
// raw word, so resolving through it is the original's `ldr [row, #8/#0xc]`.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

// ── Host-side shadow for the 64-bit attach/move pointers ──────────────────
struct MenuAttachShadow {
    void* attach = nullptr;
    void* move   = nullptr;
};
// The attach blocks that share the 0x94-byte row layout: the command_attach
// rows (0x6f32f0, the command-menu builders) and the four leaf-menu attach
// blocks (exam 0x6dcd80, model 0x6df268, photo 0x6df32c, intro 0x6dce7c; the
// leaf builders in entry_leaf_sprites.h). Each block keeps its own shadow rows.
enum : int { kShadowCommand = 0, kShadowExam, kShadowModel, kShadowPhoto, kShadowIntro, kShadowBlocks };
inline MenuAttachShadow& attachBlockShadow(int block, int rowOffset) {
    static MenuAttachShadow shadow[kShadowBlocks][0x40];
    static MenuAttachShadow fallback{};
    if (block < 0 || block >= kShadowBlocks) return fallback;
    if (rowOffset < 0 || rowOffset % 0x94 != 0) return fallback;
    const int row = rowOffset / 0x94;
    if (row >= 0x40) return fallback;
    return shadow[block][row];
}
// The command_attach rows' shadow (the command-menu builders and the allmenu_* /
// cursor2 / menu_texmap readers).
inline MenuAttachShadow& menuAttachShadow(int rowOffset) {
    return attachBlockShadow(kShadowCommand, rowOffset);
}

// The row's attach (+8) / move (+0xc) object, by ROW INDEX (the original's
// `*(command_attach + 0x94 * row + 8)` / `+ 0xc`); null when the row is
// unbuilt. `row` outside the shadow's 0x40 rows reads null (the shared
// `fallback` slot is write-only scratch for the builder's out-of-range rows).
inline void* menuRowAttach(int row) {
    return row >= 0 && row < 0x40 ? menuAttachShadow(row * 0x94).attach : nullptr;
}
inline void* menuRowMove(int row) {
    return row >= 0 && row < 0x40 ? menuAttachShadow(row * 0x94).move : nullptr;
}

}  // namespace dgf
