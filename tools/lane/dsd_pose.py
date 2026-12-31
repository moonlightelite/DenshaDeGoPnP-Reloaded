#!/usr/bin/env python3
"""dsd_pose.py - the camera pose difference between two GLDT captures of the same frame (library of draw_stream_diff.py).

The matched vertices of the two captures are the same world points. The original's vertices give camera-space points (X, Y, Z) from the
window position and the clip w (Z = w, X = (2 sx / W - 1) Z / fx, Y = (1 - 2 sy / H) Z / fy, fx / fy = the projection's focal terms read from
the MVPs). A small rigid motion (translation t in metres, rotation r in degrees, camera axes: x right, y up, z forward) of those points is fitted
so that their projection lands on the implementation's window positions. When the two captures differ only by the camera pose, the residual after
the fit is the float noise of the transform (~0.002 px); a larger residual means the geometry itself differs.
"""
import numpy as np
from scipy.optimize import least_squares

W, H = 1280.0, 720.0
PERMS = [(0, 1, 2), (1, 2, 0), (2, 0, 1), (0, 2, 1), (2, 1, 0), (1, 0, 2)]


def focal_terms(cap):
    """(fx, fy) of the perspective projection: row norms of the MVP 3x3 over the w row norm (independent of the model matrix)."""
    seen = {}
    for d in cap.draws:
        m = cap.mvp(d)
        if m is None or (abs(m[3, 3] - 1.0) < 1e-6 and abs(m[3, 0]) < 1e-9 and abs(m[3, 1]) < 1e-9 and abs(m[3, 2]) < 1e-9):
            continue
        n3 = np.linalg.norm(m[3, :3])
        if n3 < 1e-12:
            continue
        key = (round(np.linalg.norm(m[0, :3]) / n3, 4), round(np.linalg.norm(m[1, :3]) / n3, 4))
        seen[key] = seen.get(key, 0) + 1
    if not seen:
        return 1.5454, 2.74739
    return max(seen.items(), key=lambda kv: kv[1])[0]


def camera_points(sx, sy, w, fx, fy):
    X = (2.0 * sx / W - 1.0) * w / fx
    Y = (1.0 - 2.0 * sy / H) * w / fy
    return np.stack([X, Y, w], axis=-1)


def project(P, fx, fy):
    x = (P[..., 0] * fx / P[..., 2] * 0.5 + 0.5) * W
    y = (0.5 - P[..., 1] * fy / P[..., 2] * 0.5) * H
    return x, y


def rotation(r):
    rx, ry, rz = np.radians(r)
    cx, sx = np.cos(rx), np.sin(rx)
    cy, sy = np.cos(ry), np.sin(ry)
    cz, sz = np.cos(rz), np.sin(rz)
    Rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return Rz @ Ry @ Rx


def fit(Pa, bx, by, fx, fy, loss="soft_l1"):
    """Fit (t, r) so that project(R Pa + t) = (bx, by). Returns (params(6), residual before (n,), residual after (n,))."""
    def res(p):
        Q = Pa @ rotation(p[3:]).T + p[:3]
        x, y = project(Q, fx, fy)
        return np.concatenate([x - bx, y - by])
    p0 = np.zeros(6)
    r0 = res(p0)
    sol = least_squares(res, p0, loss=loss, f_scale=0.1, x_scale=[0.01, 0.01, 0.01, 0.01, 0.01, 0.01])
    r1 = res(sol.x)
    n = len(bx)
    return sol.x, np.hypot(r0[:n], r0[n:]), np.hypot(r1[:n], r1[n:])


def pose_between(A, ia, B, ib, perm, fx, fy, min_w=1.0, max_pairs=60000):
    """Gather the vertex pairs of the matched source triangles ia / ib (single-piece, in front of the camera) and fit the pose."""
    ok = (A.npieces[ia] == 1) & (B.npieces[ib] == 1) & (A.w[ia].min(axis=1) > min_w)
    ia, ib, perm = ia[ok], ib[ok], perm[ok]
    if len(ia) < 20:
        return None
    if len(ia) > max_pairs // 3:
        sel = np.random.RandomState(1).choice(len(ia), max_pairs // 3, replace=False)
        ia, ib, perm = ia[sel], ib[sel], perm[sel]
    Pa, bx, by = [], [], []
    for pi, p in enumerate(PERMS):
        s = perm == pi
        if not s.any():
            continue
        for j in range(3):
            Pa.append(camera_points(A.sx[ia[s]][:, j], A.sy[ia[s]][:, j], A.w[ia[s]][:, j], fx, fy))
            bx.append(B.sx[ib[s]][:, p[j]])
            by.append(B.sy[ib[s]][:, p[j]])
    Pa = np.concatenate(Pa)
    bx = np.concatenate(bx)
    by = np.concatenate(by)
    params, before, after = fit(Pa, bx, by, fx, fy)
    return {"t": params[:3], "r": params[3:], "n": len(bx), "before": before, "after": after}


def residual_after(A, ia, B, ib, perm, fx, fy, t, r):
    """Per matched source triangle: the largest vertex distance (px) after the fitted camera motion is applied to the original's vertices
    (NaN for near-clipped sources, which have no vertex correspondence)."""
    out = np.full(len(ia), np.nan)
    R = rotation(r)
    for pi, p in enumerate(PERMS):
        s = (perm == pi) & (A.npieces[ia] == 1) & (B.npieces[ib] == 1) & (A.w[ia].min(axis=1) > 0.5)
        if not s.any():
            continue
        err = np.zeros((s.sum(), 3))
        for j in range(3):
            Pc = camera_points(A.sx[ia[s]][:, j], A.sy[ia[s]][:, j], A.w[ia[s]][:, j], fx, fy)
            x, y = project(Pc @ R.T + np.asarray(t), fx, fy)
            err[:, j] = np.hypot(x - B.sx[ib[s]][:, p[j]], y - B.sy[ib[s]][:, p[j]])
        out[s] = err.max(axis=1)
    return out
