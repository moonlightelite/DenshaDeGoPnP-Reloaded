// telemetry_arena.h — fixed-address telemetry mirror for external autodrive
// scripts (tools/autodrive, tar scripts prototype_autodrive.py / drive.py).
//
// The original 32-bit ARM binary exposes live game state at fixed absolute
// virtual addresses (0x400000-0x710000 .data range). The unmodified autodrive
// scripts read /proc/<pid>/mem at exactly those addresses; this module maps a
// private arena at the same fixed addresses and mirrors the reimplementation's
// GameState into it every simulation frame, including a script-compatible
// game_condition / station_start / scene_id synthesis and the original's
// menu-work struct (type at +0, selection at +0x0A, state at +0x18).
//
// Spec: BLOCK_A_PLATFORM.md (procman/menu telemetry), BLOCK_B_GAMELOOP.md
// (GameCondition semantics), prototype_autodrive.py ADDR constant set.
// Pure platform shim — never referenced by the headless game core.

#pragma once
#include "../gamelogic/game_loop.h"
#include <cstddef>
#include <cstdint>

namespace dgf {

// Arena span: the original binary's data/bss window the autodrive scripts
// read — the menu-work pointer slot (0x219148), the static train tables
// (0x58A030/0x58A0A8), and the live telemetry globals (0x6Dxxxx/0x6Exxxx).
// The canonical base 0x200000 keeps the whole span above typical library
// load zones on x86-64 (PIE loads at 0x55xx..., brk heap far above).
constexpr uintptr_t kTelemetryBase = 0x200000u;
constexpr uintptr_t kTelemetryEnd  = 0x710000u;

// Alternate base for when the canonical range is already occupied — which
// on 32-bit ARM it always is: the reimplementation is itself a 32-bit
// binary loaded at 0x10000, so by boot (after the asset loads) its brk
// heap — and in debug builds its own .bss/.got — already spans
// 0x200000..0x710000. 1 GB sits in the wide gap between the heap and the
// top-down library/mmap zone on armhf. The mirror's INTERNAL offsets are
// base-relative (at(addr) = base + (addr - kTelemetryBase)), so the game
// core and the DGF_PIN_MEM hook work unchanged at either base; only
// external absolute-address tools (tools/autodrive, write_state.py) must
// offset by (actual base - kTelemetryBase) on armhf.
constexpr uintptr_t kTelemetryAltBase = 0x40000000u;

// Menu-work struct: the original stores a pointer at 0x219148 into a
// MenuInfo record; the scripts read type/selection/state halfwords from it.
constexpr uintptr_t kMenuWorkPointerAddr = 0x219148u;
constexpr uintptr_t kMenuWorkStructAddr  = 0x6E0000u;

// Static tables the scripts derive train axles/motor family from.
constexpr uintptr_t kTrainFormationTableAddr = 0x58A030u;
constexpr uintptr_t kExtCapaTableAddr        = 0x58A0A8u;
constexpr std::size_t kExtCapaStride         = 0x1C;

// Maps the arena at kTelemetryBase (falling back to kTelemetryAltBase when
// the canonical range is occupied — always on 32-bit ARM). Uses
// MAP_FIXED_NOREPLACE only: the arena must never clobber live mappings.
// Safe to call once at startup; returns false when neither range is
// available (game keeps running headless — only external autodrive
// attachment is lost). Never unmaps.
bool telemetryArenaInit();

// True when the arena is mapped and sync writes are active.
bool telemetryArenaActive();

// The arena base (the actual mmap address: kTelemetryBase or
// kTelemetryAltBase — see the boot log line). The DGF_PIN_MEM state-
// match hook reads the externally-poked native cells back from it.
void* dgfTelemetryArenaBase();

// Mirrors GameState + menu flow into the arena. Call once per simulation
// frame (or per menu frame — the call is cheap; menu fields are updated
// per frame regardless of playback state).
void telemetrySync(const GameState& state);

}  // namespace dgf
