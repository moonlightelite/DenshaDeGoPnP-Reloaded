#!/usr/bin/env python3
"""cam_gl_ring.py FZ_DIR [--tl RUN_DIR] [--limit K] : the camera motion between the consecutive frames of a GL ring copied by tools/lane/orig_cam_sync.sh ($RUN/gl/fzN/).

Every recorded frame has fr_<swap>.jsonl(.gz) with one record per draw (uMVPMatrix = projection * view * model). A draw that is present with the same geometry in two
consecutive frames and is static in the world has M_k = P V_k V_{k-1}^-1 P^-1 M_{k-1}, i.e. R = M_k M_{k-1}^-1 = P C P^-1 with C = V_k V_{k-1}^-1 = the view-space motion of the
world between the frames (forward travel d: C = translation (0, 0, +d); a roll of the camera: a rotation about z). With the original's projection (vertical FOV 40.0012 deg,
aspect 16:9, near 2.5105, far 600: src/render/scene_camera.h) C is recovered from R of every matched draw; the median over the draws is reported per frame pair: the travel
along the view axes (x right, y up, z back) and the rotation (roll about the view axis, pitch, yaw) in degrees, and the spread (the draws that do not move with the world, e.g.
the other trains, fall out as outliers). With --tl the per-frame registers of the gate's timeline.csv (cam_words.h) for the same pair of logic frames are printed next to it:
|d eye| of CameraVec0 (must equal the travel), and the change of _ViewCant + comp_addviewcant (the roll).
"""
import glob
import gzip
import json
import math
import os
import sys

import numpy as np

FOV_DEG = 40.0012
NEAR = 2.5105
FAR = 600.0
ASPECT = 1280.0 / 720.0


def projection():
    f = 1.0 / math.tan(math.radians(FOV_DEG) / 2.0)
    P = np.zeros((4, 4))
    P[0, 0] = f / ASPECT
    P[1, 1] = f
    P[2, 2] = (FAR + NEAR) / (NEAR - FAR)
    P[2, 3] = 2 * FAR * NEAR / (NEAR - FAR)
    P[3, 2] = -1.0
    return P


def opener(path):
    return gzip.open(path, "rt") if path.endswith(".gz") else open(path)


def load_frame(path):
    draws = []
    with opener(path) as f:
        for line in f:
            if not line.startswith('{"k":"draw"'):
                continue
            d = json.loads(line)
            u = d.get("uni", {}).get("uMVPMatrix")
            if not u or len(u["v"]) != 16:
                continue
            t0 = next((t for t in d.get("tex", []) if t["u"] == 0), None)
            key = (d["call"], d["count"], d.get("ihash"), d.get("vmin"), d.get("vmax"), t0["id"] if t0 else -1, d["prog"])
            draws.append((key, np.array(u["v"], float).reshape(4, 4).T, d))
    return draws


def decompose(C):
    """Rotation (roll about z, pitch about x, yaw about y; degrees) and translation of a rigid view-space motion C."""
    R = C[:3, :3]
    t = C[:3, 3]
    # R = Rz(roll) Rx(pitch) Ry(yaw)-like; report the small angles from the skew part and the axes
    ang = np.array([R[2, 1] - R[1, 2], R[0, 2] - R[2, 0], R[1, 0] - R[0, 1]]) * 0.5   # (about x, about y, about z) for small angles
    return np.degrees(ang), t


def main():
    a = sys.argv[1:]
    d = a[0]
    tl = a[a.index("--tl") + 1] if "--tl" in a else None
    files = sorted(glob.glob(os.path.join(d, "fr_*.jsonl*")), key=lambda p: int(os.path.basename(p).split("_")[1].split(".")[0]))
    P = projection()
    Pi = np.linalg.inv(P)
    frames = [(int(os.path.basename(p).split("_")[1].split(".")[0]), load_frame(p)) for p in files]
    print("frames:", [(n, len(x)) for n, x in frames])
    for (n0, d0), (n1, d1) in zip(frames, frames[1:]):
        m0 = {}
        for key, M, dr in d0:
            m0.setdefault(key, []).append(M)
        Ts, Rs = [], []
        for key, M, dr in d1:
            lst = m0.get(key)
            if not lst or len(lst) != 1:
                continue
            M0 = lst[0]
            try:
                R = M @ np.linalg.inv(M0)
            except np.linalg.LinAlgError:
                continue
            C = Pi @ R @ P
            C = C / C[3, 3]
            if not np.allclose(C[3, :], [0, 0, 0, 1], atol=1e-3):
                continue
            ang, t = decompose(C)
            Ts.append(t)
            Rs.append(ang)
        if not Ts:
            print("swap %d -> %d: no matched static draw" % (n0, n1))
            continue
        Ts = np.array(Ts)
        Rs = np.array(Rs)
        # draws that move with the world (the camera-relative ones - sky dome, HUD - have C = identity and are left out of the median)
        mv = (np.linalg.norm(Ts, axis=1) > 1e-3) | (np.abs(Rs).max(axis=1) > 1e-3)
        if mv.sum() < 3:
            print("swap %d -> %d: %d matched draws, none moves with the world" % (n0, n1, len(Ts)))
            continue
        Tm, Rm = Ts[mv], Rs[mv]
        mt = np.median(Tm, axis=0)
        mr = np.median(Rm, axis=0)
        agree = np.mean(np.all(np.abs(Tm - mt) < 0.02, axis=1))
        print("swap %d -> %d: %d matched draws, %d move with the world, %.0f%% of those within 2 cm of the median | world motion in view space x %+.4f y %+.4f z %+.4f m | rotation about x %+.4f y %+.4f z(roll) %+.4f deg" % (
            n0, n1, len(Ts), int(mv.sum()), 100 * agree, mt[0], mt[1], mt[2], mr[0], mr[1], mr[2]))


if __name__ == "__main__":
    main()
