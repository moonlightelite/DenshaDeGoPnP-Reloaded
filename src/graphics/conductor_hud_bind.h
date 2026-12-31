// conductor_hud_bind.h — the conductor_ui HUD owner wiring: the binding of
// the conductor_ui seams to the ported sprite layer, the pad processor, and
// the renderer pipeline (the drain -> the batch -> the exec command).
//
// The renderer-consumer direction: procDispConductor produces the sprites/
// rects through these seams; the records land in the spBuff pool (the raw
// 0x78 records) and the rect pool; sortSprite() drains them into
// SpriteCommandList; DALSpriteExecCommand consumes the batch and drives
// the retained draw family. The renderer reads the retained nodes.
//
// Bound here (the concrete mappings):
//   s_condRect       -> rectDescValidate (the rect validator; the tag = the
//                       setBit flavor, the desc = the RectDesc image)
//   s_condMenuSe     -> menuSe (the verified id map)
//   s_condPadPut     -> procPadPut (the pad processor)
//   s_condTeardown   -> the pad state reset (the composite teardown)
// Deliberately UNBOUND (nullptr => the conductor_ui skips the call, per its
// seam contract):
//   s_condObjectDispatch — the 0x43740 entry layout needs the dynamic trace.
// BOUND as of the 2026-10-14 chibi round (the per-callsite decode resolved
// the production = the _lect_dispNN lecture bodies; see ConductorHudBind):
//   s_condFetch (the getTxmDatHead identity) / s_condDraw (the LEDGER
//   entrySprite1).
#pragma once

#include "conductor_ui.h"
#include "pad_proc.h"
#include "pad_prompt.h"
#include "sprite_layer.h"
#include "sprite_drain.h"
#include "../gamelogic/native_ports.h"  // entrySprite/entryFastSprite/getTxmDatHead/...

namespace dgf {
namespace gfx {

// The host-side cast target: the port's RegSprite (gamelogic, reached via
// native_ports -> game_loop) shares the CondRegSprite layout (44 bytes, the
// static_asserts both sides).
using CondRegSpriteCast = RegSprite;

// cancelConductorProd() — defined in conductor_ui.h (the teardown reclaim
// loops; the attach group layout is the local CondAttachGroup there,
// matching SprAttachGroup's count + sub_ptr fields).


inline void ConductorHudBind() {
    // The rect: the validator. The tag = the setBit flavor; the desc = the
    // RectDesc image (the caller's bytes, the defined-behavior copy).
    s_condRect = [](uint32_t zero, uint32_t tag, const void* desc) {
        if (desc == nullptr) return;
        RectDesc d{};
        std::memcpy(&d, desc, sizeof(d));
        rectDescValidate(tag != 0, d, zero);
    };
    // The sound: the verified menuSe map (the ids 0-7; the 8/9 no-play).
    s_condMenuSe = [](uint32_t id) { menuSe(id); };
    // The pad processor: the two-machine pad pass.
    s_condPadPut = [](uint32_t, uint32_t) { procPadPut(); };
    // The pad prompt init (0x2021a8): the padexman token.
    s_condPadInit = [](uint32_t handle) {
        dgf::gfx::g_padexman = reinterpret_cast<void*>(static_cast<uintptr_t>(handle));
    };
    // The teardown: the pad state reset (the pad blocks clear through the
    // procPadPut flows; the sprite cancels resolve through the pools).
    s_condTeardown = []() {
        PadPutState& st = padPutState();
        st.state1 = 0;
        st.state2 = 0;
        st.word868 = 0;
    };
    // The sprite production (the 0x1c2fcc construction seams -> the ported
    // raw-pool creators; the production wiring calls this at the init).
    s_condCreateSprite = [](void* win, void* tex, const void* reg) {
        return entrySprite(win, tex, static_cast<const CondRegSpriteCast*>(reg));
    };
    s_condCreateFast = [](void* win, void* tex, const void* reg) {
        return entryFastSprite(win, tex, static_cast<const CondRegSpriteCast*>(reg));
    };
    // (2026-10-14, the chibi round) The per-callsite decode RESOLVED: the
    // sprite-production callsites live in the _lect_dispNN lecture bodies
    // (procDispConductor itself = the record mutation + the digit readout
    // only — zero production callsites). The bodies' law: getTxmDatHead
    // (the fetch) then entrySprite1 (0x1ac104, the LEDGER draw) with
    // (nullptr, tex, RegSprite). Bind the seams to those primitives: the
    // fetch = the identity (the bodies fetch inline through getTxmDatHead
    // before the draw; the seam carries the fetched tex handle), the draw =
    // the LEDGER entrySprite1.
    s_condFetch = [](uint32_t handle) -> uint32_t { return handle; };
    s_condDraw = [](uint32_t zero, void* sprite, const void* desc) {
        (void)zero;
        entrySprite1Ledger(nullptr, sprite,
                           static_cast<const CondRegSpriteCast*>(desc));
    };
    s_condFetchTxm = [](void* pkg, int id) -> void* {
        return getTxmDatHead(pkg, id);
    };
    s_condAttachID = [](int a, int b, int c, int d) -> void* {
        return entrySprAttachID(a, b, c, d);
    };
    // The tint: the AND-mask over the raw record's quad-color words
    // (rec+0x30..0x48, stride 8: word = (word & 0xff000000) | rgb; the
    // pair word untouched).
    s_condTint = [](void* rec, uint32_t rgb) {
        namespace sd = dgf::gfx::spritedrain;
        if (rec == nullptr) return;
        for (uint32_t off = 0x30; off <= 0x48; off += 8) {
            sd::recStore(rec, off,
                         (sd::recLoad(rec, off) & 0xff000000u) | rgb);
        }
    };
    s_condStationTxmNo = [](int ctx, int idx, int a) {
        return getStationTxmNo(ctx, idx, a);
    };
    // The attach slot claims: the group/slot contract (the widened
    // SprAttachGroup/Sub — the full host pointers, no truncation; the
    // 21-check contract test locks it).
    s_condSetAttach = [](void* attach, int slot, void* rec, int x, int y) {
        setSprAttach(attach, slot, rec, x, y);
    };
    // The pad-prompt state machine (the 0x430740 procF: the states 1/2/3
    // -> __fadein/__draw/__fadeout; the resolved table — the Unicorn
    // sweep). The pad prompt IS the conductor's menu pad.
    // The pad-prompt production seams: the LEDGER creator (the original's
    // 0x1ac104 = entrySprite + the entry1 record) + the pad skin selector.
    s_padCreateSprite = [](void* win, void* tex, const void* reg) {
        return entrySprite1Ledger(win, tex,
                                  static_cast<const CondRegSpriteCast*>(reg));
    };
    // The pad skin selector: the DECODED mapping (the writer 0x1dbcb8 —
    // IsDencon(0): the digital 0 -> 0, the detent 2/3 -> 1, the analog
    // 4 -> 2; the [neighbor]==3 gate approximated as unconditional).
    s_padGetType = []() { return getPadTypePort(); };
    s_padResolveTex = [](uint32_t handle) {
        return spResolveHandle(handle);
    };
    s_padStateProc = [](uint8_t* padBlock, uint32_t state) {
        auto& p = *reinterpret_cast<PadexBlock*>(padBlock);
        switch (state) {
        case 1: padFadein(p, 0); break;
        case 2: padDraw(p, 0); break;
        case 3: padFadeout(p, 0); break;
        default: break;
        }
    };
    // Deliberately unbound (the guarded degradation in the body):
    //   s_condCreateBox / s_condFreePadPut / s_condCancelPoly — the poly /
    //     pad-pool releases, unported.
//   s_condObjectDispatch — the legacy per-frame dispatch (the dynamic
//     trace). s_condFetch/s_condDraw = BOUND (the 2026-10-14 decode: the
//     fetch = the getTxmDatHead identity; the draw = the LEDGER
//     entrySprite1 — the _lect_dispNN production primitives).
}

}  // namespace gfx
}  // namespace dgf
