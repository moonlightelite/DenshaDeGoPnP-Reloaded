#!/usr/bin/env python3
"""Direct-state writer for the Densha de Go implementation (RPi / any Linux).

Writes the gameplay state straight into the running process's memory via
process_vm_writev (the /proc/PID/mem file-path is Yama-gated on the RPi;
the syscall path is not).

The arena maps the ORIGINAL game's native addresses, so these cells are
exactly the fields the telemetry mirror serves:

  arm      0x6D2E70  float  nonzero -> the impl (DGF_PIN_MEM) applies the
                              written state every frame
  speed    0x6D2E74  float  m/s
  progress 0x6D2E78  float  run progress (m), chain measured from the
                              departure (Oosaki = 8519 m past Nishi-Nippori)

Verified live: the progress write lands AND holds (11800.2 stable across
seconds). For rendering a footage frame's scene use DGF_TELEPORT at run
start (see docs/REMAINING_DIFFERENCES_SURVEY_2026-08-13.md cycles 673x).

Usage:
  python3 write_state.py <pid> <speed_mps> <progress_m>
"""
import ctypes
import struct
import sys

PID = int(sys.argv[1])
SPEED = float(sys.argv[2])
PROGRESS = float(sys.argv[3])

ARM_ADDR = 0x6D2E70
SPEED_ADDR = 0x6D2E74
PROGRESS_ADDR = 0x6D2E78

_libc = ctypes.CDLL(None, use_errno=True)


class _IOVec(ctypes.Structure):
    _fields_ = [("base", ctypes.c_void_p), ("len", ctypes.c_size_t)]


def _write(addr: int, value: float) -> int:
    buf = ctypes.create_string_buffer(struct.pack("<f", value))
    local = _IOVec(ctypes.cast(buf, ctypes.c_void_p), 4)
    remote = _IOVec(ctypes.c_void_p(addr), 4)
    n = _libc.process_vm_writev(PID, ctypes.byref(local), 1,
                                ctypes.byref(remote), 1, 0)
    return n if n >= 0 else -ctypes.get_errno()


def main() -> int:
    ok = True
    for name, addr, val in (("arm", ARM_ADDR, 1.0),
                            ("speed", SPEED_ADDR, SPEED),
                            ("progress", PROGRESS_ADDR, PROGRESS)):
        n = _write(addr, val)
        print(f"write {name:8s} @0x{addr:08X} = {val:7.2f} -> {n} bytes")
        ok = ok and n == 4
    print("OK — state written directly into memory" if ok
          else "PARTIAL — check the pid is the live dgf_cr.new process")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
