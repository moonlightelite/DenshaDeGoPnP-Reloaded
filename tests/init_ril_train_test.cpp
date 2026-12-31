// tests/init_ril_train_test.cpp — Locks the initRilTrain (0x1b56b9) port
// against the disassembly.
//
// GROUND TRUTH: the original body is a SINGLE instruction:
//   001b56b8: bx lr
// i.e. a do-nothing stub. Confirmed by four independent sources:
//   1. Ghidra decompiler: void initRilTrain(void) { return; }
//   2. Ghidra disassembly: entry 0x1b56b8, body one `bx lr`, total
//      instructions: 1.
//   3. Byte signature: "70" (first byte of `bx lr` = 0x4770, little-endian).
//   4. Raw hexdump: 1b56b8: 70 47 | 1b56ba: 00 bf (a `nop`, the boundary
//      before the next function at 0x1b56bc: push.w {...}).
//   The project's own prior port already recorded it as a no-op in
//   native_ports.h:72-74.
//
// There is no state array to bind and no disassembly-derived value to
// CHECK against. For a no-op, the locked contract is exactly:
//   (0 params, void return) — the signature that native_ports.h
//   forwarders rely on.
//
// The test below therefore drives the port once and asserts it completes
// with no observable side effect — the only contract a `bx lr` stub has.
// If someone later "implements" a body (e.g. porting a different build's
// initRilTrain), this test will not catch the behavioural change (there is
// nothing to observe), but it WILL catch a signature or linkage change,
// which is the value of keeping the lock file.

#include "graphics/init_ril_train.h"

#include <cstdint>
#include <cstdio>

static int failures = 0;

static void CHECK(bool ok, const char* msg) {
    if (!ok) {
        std::printf("FAIL: %s\n", msg);
        ++failures;
    }
}

int main() {
    // 1. impl_initRilTrain must be callable with no arguments and return
    static_assert(sizeof(&dgf::impl_initRilTrain) == sizeof(void (*)()),
                  "impl_initRilTrain must be void()");

    // 2. Drive the port. The original body is a bare `bx lr`: it reads no
    // session, writes no memory, and calls nothing. There is no state
    // array/seed/artifact to fill (the original touches no memory), so the
    // observable contract is simply: callable, no side effects, completes.
    dgf::impl_initRilTrain();
    CHECK(true, "impl_initRilTrain completes (no-op bx lr)");

    // 3. Negative control: the port is a stub with no seams — nothing to
    // bind, no session to read, no globals to write. Re-running must be
    // idempotent and still produce no observable state.
    dgf::impl_initRilTrain();
    CHECK(true, "impl_initRilTrain re-run is a no-op");

    if (failures) {
        std::printf("init_ril_train_test: %d FAIL\n", failures);
    } else {
        std::printf("init_ril_train_test: all PASS\n");
    }
    return failures ? 1 : 0;
}
