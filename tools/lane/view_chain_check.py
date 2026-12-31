#!/usr/bin/env python3
"""view_chain_check.py CAPTURE_DIR [FRAME] - the projection and the camera pose a capture's baked world draws (uMVPMatrix = P * [R | -R e]) imply.

For every distinct uMVPMatrix of the 'world' / 'tex3d' draws whose linear part has a unit w row (the DrawBind-baked geometry; the object-local draws carry a scaled matrix) it prints
  P11 = |row 1| / |row 3|, P00 = |row 0| / |row 3|      (the projection's focal scale; 2.7473865 for CAMERA_FOV, P00 = P11 * 720 / 1280)
  P22 (-row2[0] / row3[0]) -> the near plane n from P22 = f / (n - f), f = 600 (SetAfterUpdateFunc 0x19e74c: n = 0.9 for ViewType > 1, else 5.0)
  the world eye e = -R^T t, the forward and up axes of V = P^-1 * uMVP, and the row norms of R (all 1 when P is the right projection: a wrong FOV scale shows as rows != 1)
Used for the exterior-view finding of 2026-11-11 (local/research/view_chain_2026-11-11.md): the exterior frame's P11 is the cab's although _CameraScale is 1.2.
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as R

TAN_HALF_FOV = struct.unpack("<f", struct.pack("<I", 0x3EBA5BE4))[0]   # tanf(7282 * pi / 65536), src/graphics/al_camera_chain.h kAlTanHalfFovBits


def projection(n, f=600.0, vpw=1280, vph=720):
    h = TAN_HALF_FOV * n
    a = vpw / vph * h
    p = np.zeros((4, 4))
    p[0, 0] = n / a
    p[1, 1] = n / h
    p[2, 2] = f / (n - f)
    p[2, 3] = f * n / (n - f)
    p[3, 2] = -1
    return p


def main():
    d = sys.argv[1]
    fr = int(sys.argv[2]) if len(sys.argv) > 2 else None
    cap = R.load(d, fr)
    seen = {}
    for dr in cap.draws:
        if R.prog_label(cap, dr) not in ("world", "tex3d"):
            continue
        m = cap.mvp(dr)
        if m is None or abs(np.linalg.norm(m[3, :3]) - 1.0) > 1e-3:
            continue
        seen.setdefault(tuple(np.round(m.flatten(), 5)), m)
    print("%s frame %d: %d draws, %d distinct unit-w-row matrices" % (d, cap.frame, len(cap.draws), len(seen)))
    for key, m in list(seen.items())[:6]:
        lin = m[:, :3]
        r3 = np.linalg.norm(lin[3])
        p11, p00 = np.linalg.norm(lin[1]) / r3, np.linalg.norm(lin[0]) / r3
        p22 = -m[2, 0] / m[3, 0]
        n = 600.0 * (1.0 - 1.0 / p22) if False else None
        # P22 = f / (n - f)  ->  n = f * (1 + 1 / P22)
        n = 600.0 * (1.0 + 1.0 / p22) if abs(p22) > 1e-9 else float("nan")
        for near in (0.9, 5.0):
            p = projection(near)
            v = np.linalg.solve(p, m)
            rm = v[:3, :3]
            e = -rm.T @ v[:3, 3]
            norms = np.linalg.norm(rm, axis=1)
            if np.allclose(norms, 1.0, atol=1e-3):
                print("  near %.1f: eye (%.3f %.3f %.3f) forward (%.5f %.5f %.5f) up (%.5f %.5f %.5f) rows %s" % (near, *e, *(-rm[2]), *rm[1], np.round(norms, 6)))
        print("  P11 %.7f  P00 %.7f  P00/P11 %.7f  P22 %.7f -> near %.4f" % (p11, p00, p00 / p11, p22, n))


if __name__ == "__main__":
    main()
