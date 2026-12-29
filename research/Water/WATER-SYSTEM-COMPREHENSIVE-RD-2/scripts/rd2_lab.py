"""RD-2 CPU laboratory (SI units: m, kg, s, Pa).

Contents:
  * kernels: Poly6 (support H) and Monaghan cubic B-spline (smoothing h, support 2h)
  * AMSphHydroCandidate mirror (baseline branch AM-NUMERICAL-CORE-NATIVE-1 @ 72763a86)
  * DFSPH port following SPlisHSPlasH TimeStepDFSPH.cpp (MIT, SHA 043c3730...)
    with static boundary particles (Akinci2012-like) and divergence/constant-density
    Jacobi solves, plus energy/impulse ledgers
  * mixed-resolution candidates: production max-h naive, pair-consistent variable-support
    volume SPH, and separate non-interacting policy
  * surface fields: Poly6, cubic, number-density (Shepard-like), anisotropic covariance kernel
  * marching tetrahedra isosurface volume
All CPU_EXPERIMENT_VERIFIED only; no UE/GPU.
"""
from __future__ import annotations
import math
import time
import numpy as np
from scipy.spatial import cKDTree

PI = math.pi
RHO0 = 1000.0
GRAV = 9.81
DFSPH_BC_P_FACTOR = 1.0   # literal SPlisHSPlasH port; experiments may override explicitly


# ---------------------------------------------------------------- kernels (SI)
def poly6_w(r, H):
    r = np.asarray(r, dtype=np.float64)
    H = np.asarray(H, dtype=np.float64)
    q = H * H - r * r
    val = 315.0 / (64.0 * PI * H ** 9) * q ** 3
    return np.where((r < 0.0) | (r >= H), 0.0, val)


def poly6_grad(diff, H):
    diff = np.asarray(diff, dtype=np.float64)
    if diff.ndim == 1:
        diff = diff[None, :]
    H = np.asarray(H, dtype=np.float64)
    r = np.linalg.norm(diff, axis=1)
    Hb = np.broadcast_to(H, r.shape)
    q = Hb * Hb - r * r
    coef = np.where((r > 1e-14) & (r < Hb),
                    -945.0 / (32.0 * PI * Hb ** 9) * q * q, 0.0)
    return diff * coef[:, None]


def cubic_w(r, h):
    r = np.asarray(r, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    q = r / h
    sig = 1.0 / (PI * h ** 3)
    poly = np.where(q < 1.0, 1.0 - 1.5 * q * q + 0.75 * q * q * q,
                    np.where(q < 2.0, 0.25 * (2.0 - q) ** 3, 0.0))
    return sig * poly


def cubic_grad(diff, h):
    diff = np.asarray(diff, dtype=np.float64)
    if diff.ndim == 1:
        diff = diff[None, :]
    h = np.asarray(h, dtype=np.float64)
    r = np.linalg.norm(diff, axis=1)
    hb = np.broadcast_to(h, r.shape)
    q = r / hb
    radial = np.where(q < 1.0, (-3.0 * q + 2.25 * q * q) / (PI * hb ** 4 * np.maximum(r, 1e-14)),
                      np.where(q < 2.0, (-0.75 * (2.0 - q) ** 2) / (PI * hb ** 4 * np.maximum(r, 1e-14)), 0.0))
    radial = np.where(r > 1e-14, radial, 0.0)
    return diff * radial[:, None]


def kernel_w(kind, r, H):
    # H = support radius (2*radius); cubic smoothing h = H/2
    if kind == "cubic":
        return cubic_w(r, 0.5 * np.asarray(H))
    return poly6_w(r, H)


def kernel_grad(kind, diff, H):
    if kind == "cubic":
        return cubic_grad(diff, 0.5 * np.asarray(H))
    return poly6_grad(diff, H)


# ---------------------------------------------------------------- AM candidate mirror
class AMState:
    def __init__(self, x, v, m, r):
        n = len(x)
        self.x = np.array(x, dtype=np.float64)
        self.v = np.array(v, dtype=np.float64)
        self.m = np.asarray(m, dtype=np.float64) * np.ones(n)
        self.r = np.asarray(r, dtype=np.float64) * np.ones(n)  # RadiusM: support H = 2r, cubic smoothing h=r
        self.rho = np.zeros(n)
        self.P = np.zeros(n)

    def copy(self):
        s = AMState(self.x.copy(), self.v.copy(), self.m.copy(), self.r.copy())
        s.rho = self.rho.copy(); s.P = self.P.copy()
        return s


AM_DEFAULTS = dict(B=2000.0, gamma=7.0, rho0=1000.0, gvec=(0, 0, 0), bNoTension=False,
                   kind="poly6", visc="none", alpha=0.05, eps=0.01, legacy_mu=0.018,
                   cfl_safety=0.8, cfl_ac=0.4, cfl_adv=0.4, cfl_visc=0.125, cfl_acc=0.25,
                   max_substeps=4096, bounds=None, wake_impact=1.0, restitution=0.2)


def am_pairs(s, maxH=None):
    n = len(s.x)
    H = 2.0 * s.r
    maxh = float(2.0 * np.max(s.r)) if maxH is None else maxH
    if n < 2:
        return np.zeros(0, int), np.zeros(0, int)
    tree = cKDTree(s.x)
    pr = tree.query_pairs(maxh * 1.000001, output_type='ndarray')
    if len(pr) == 0:
        return np.zeros(0, int), np.zeros(0, int)
    i = pr[:, 0].astype(int); j = pr[:, 1].astype(int)
    d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
    ok = d < np.maximum(H[i], H[j])
    return i[ok], j[ok]


def am_density_pressure(s, prm, pairs=None):
    let = prm.get("let", None)
    H = 2.0 * s.r
    kind = prm["kind"]
    rho = s.m * kernel_w(kind, 0.0, H)
    if pairs is None:
        pairs = am_pairs(s)
    i, j = pairs
    if len(i):
        d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
        maxH = np.maximum(H[i], H[j])
        W = kernel_w(kind, d, maxH)
        np.add.at(rho, i, s.m[j] * W)
        np.add.at(rho, j, s.m[i] * W)
    s.rho = rho
    ratio = np.maximum(rho, 1e-12) / prm["rho0"]
    P = prm["B"] * (ratio ** prm["gamma"] - 1.0)
    if prm["bNoTension"]:
        P = np.maximum(P, 0.0)
    s.P = P
    return i, j


def am_force(s, prm, pairs):
    n = len(s.x)
    H = 2.0 * s.r
    kind = prm["kind"]
    i, j = pairs
    F = np.zeros((n, 3))
    visc_diss = 0.0
    if len(i):
        diff = s.x[i] - s.x[j]
        d2 = np.sum(diff * diff, axis=1)
        d = np.sqrt(d2)
        maxH = np.maximum(H[i], H[j])
        grad = kernel_grad(kind, diff, maxH)
        cinv_i = s.P[i] / (s.rho[i] ** 2)
        cinv_j = s.P[j] / (s.rho[j] ** 2)
        por = cinv_i + cinv_j
        if prm["visc"] == "monaghan" and prm["alpha"] > 0.0:
            c = np.sqrt(prm["B"] * prm["gamma"] / prm["rho0"] *
                        np.maximum(s.rho / prm["rho0"], 1e-12) ** (prm["gamma"] - 1.0))
            vdotr = np.sum((s.v[i] - s.v[j]) * diff, axis=1)
            cbar = 0.5 * (c[i] + c[j])
            rhobar = 0.5 * (s.rho[i] + s.rho[j])
            eps2 = (prm["eps"] ** 2) * maxH * maxH
            appr = vdotr < 0.0
            pi = np.where(appr, -prm["alpha"] * cbar * maxH * vdotr /
                          np.maximum(rhobar * (d2 + eps2), 1e-30), 0.0)
            por = por + pi
            mm = s.m[i] * s.m[j]
            Fvisc_i = grad * (-mm * pi)[:, None]
            # power on relative motion of this pair (dissipative when negative)
            pwr = np.sum(Fvisc_i * (s.v[i] - s.v[j]), axis=1)
            visc_diss = float(np.sum(np.maximum(-pwr, 0.0)))
        scalar = -s.m[i] * s.m[j] * por
        Fp = grad * scalar[:, None]
        np.add.at(F, i, Fp)
        np.add.at(F, j, -Fp)
    return F, visc_diss


def am_sound_speed(rho, prm):
    return np.sqrt(prm["B"] * prm["gamma"] / prm["rho0"] *
                   np.maximum(rho / prm["rho0"], 1e-12) ** (prm["gamma"] - 1.0))


def am_internal_energy_specific(rho, prm):
    rho0 = prm["rho0"]
    s = np.maximum(rho, 1e-12) / rho0
    u = (prm["B"] / rho0) * (((s ** (prm["gamma"] - 1.0) - 1.0) / (prm["gamma"] - 1.0)) + 1.0 / s - 1.0)
    if prm["bNoTension"]:
        u = np.where(s < 1.0, 0.0, u)
    return u


def am_ke(s):
    return float(np.sum(0.5 * s.m * np.sum(s.v * s.v, axis=1)))


def am_ug(s, gvec):
    g = np.asarray(gvec, dtype=np.float64)
    return float(-np.sum(s.m * (s.x @ g)))


def am_ueos(s, prm):
    return float(np.sum(s.m * am_internal_energy_specific(s.rho, prm)))


def am_resolve_boundary(s, prm):
    """Hard box, returns (boundary impulse vector N*s, wall dKE J, corrections)."""
    bounds = prm.get("bounds")
    if bounds is None:
        return np.zeros(3), 0.0, 0
    lo = np.asarray(bounds[0], float); hi = np.asarray(bounds[1], float)
    R = s.r
    imp = np.zeros(3)
    dke = 0.0
    corr = 0
    for ax in range(3):
        low = s.x[:, ax] < lo[ax] + R
        if np.any(low):
            idx = np.nonzero(low)[0]
            s.x[idx, ax] = lo[ax] + R[idx]
            neg = s.v[idx, ax] < 0
            for q in idx[neg]:
                old = s.v[q, ax]
                inn = -old
                s.v[q, ax] = inn * prm["restitution"] if inn >= prm["wake_impact"] else 0.0
                imp[ax] += s.m[q] * (s.v[q, ax] - old)
                dke += 0.5 * s.m[q] * (s.v[q, ax] ** 2 - old ** 2)
                corr += 1
        high = s.x[:, ax] > hi[ax] - R
        if np.any(high):
            idx = np.nonzero(high)[0]
            s.x[idx, ax] = hi[ax] - R[idx]
            pos = s.v[idx, ax] > 0
            for q in idx[pos]:
                old = s.v[q, ax]
                s.v[q, ax] = -old * prm["restitution"] if old >= prm["wake_impact"] else 0.0
                imp[ax] += s.m[q] * (s.v[q, ax] - old)
                dke += 0.5 * s.m[q] * (s.v[q, ax] ** 2 - old ** 2)
                corr += 1
    return imp, dke, corr


def am_step(s, dt, prm_in=None, ledger=None):
    prm = dict(AM_DEFAULTS)
    if prm_in:
        prm.update(prm_in)
    res = {"status": "OK", "substeps": 0, "pair_visits": 0, "visc_diss_J": 0.0,
           "wall_impulse_Ns": np.zeros(3), "wall_dke_J": 0.0, "wall_corr": 0,
           "min_dt": None, "max_ratio_acoustic": 0.0, "max_post_ratio": 0.0}
    if not (np.isfinite(dt) and dt > 0):
        res["status"] = "INVALID_INPUT"; return res
    if len(s.x) == 0:
        return res
    # uniform class policy (mixed-resolution refused, as AM candidate)
    H = 2.0 * s.r
    if np.max(np.abs(H - H[0])) > 1e-9 * np.max(H):
        res["status"] = "MIXED_RESOLUTION_UNSUPPORTED"; return res
    remaining = dt
    loop_eps = dt * 1e-12
    while remaining > loop_eps:
        if res["substeps"] >= prm["max_substeps"]:
            res["status"] = "CFL_WORK_EXHAUSTED"; break
        pairs = am_pairs(s)
        am_density_pressure(s, prm, pairs)
        F, visc_w = am_force(s, prm, pairs)
        # status domain checks
        if np.any(~np.isfinite(s.rho)) or np.any(s.rho < 1e-3):
            res["status"] = "DENSITY_OUT_OF_DOMAIN"; break
        acc = F / s.m[:, None] + np.asarray(prm["gvec"], float)[None, :]
        Hmin = float(np.min(2.0 * s.r))
        Cmax = float(np.max(am_sound_speed(s.rho, prm)))
        Vmax = float(np.max(np.linalg.norm(s.v, axis=1)))
        Amax = float(np.max(np.linalg.norm(acc, axis=1)))
        dt_ac = prm["cfl_ac"] * Hmin / Cmax if Cmax > 1e-300 else 1e300
        dt_adv = prm["cfl_adv"] * Hmin / Vmax if Vmax > 1e-300 else 1e300
        nu = prm["legacy_mu"] / prm["rho0"]
        dt_visc = prm["cfl_visc"] * Hmin * Hmin / nu if nu > 1e-300 else 1e300
        dt_acc = math.sqrt(prm["cfl_acc"] * Hmin / Amax) if Amax > 1e-300 else 1e300
        dt_lim = min(dt_ac, dt_adv, dt_visc, dt_acc)
        if not (np.isfinite(dt_lim) and dt_lim > 0):
            res["status"] = "REFUSED_CFL_INVALID_STATE"; break
        dts = min(remaining, prm["cfl_safety"] * dt_lim)
        res["max_ratio_acoustic"] = max(res["max_ratio_acoustic"], dts / dt_ac)
        res["min_dt"] = dts if res["min_dt"] is None else min(res["min_dt"], dts)
        s.v = s.v + acc * dts
        s.x = s.x + s.v * dts
        imp, dke, corr = am_resolve_boundary(s, prm)
        res["wall_impulse_Ns"] += imp
        res["wall_dke_J"] += dke
        res["wall_corr"] += corr
        # post policy/density/CFL check
        if prm.get("bounds") is not None:
            lo = np.asarray(prm["bounds"][0], float); hi = np.asarray(prm["bounds"][1], float)
            if np.any(s.x < lo - 1e-9) or np.any(s.x > hi + 1e-9):
                res["status"] = "POST_BOUNDS_FAIL"; break
        am_density_pressure(s, prm, am_pairs(s))
        Cpost = float(np.max(am_sound_speed(s.rho, prm)))
        post_ratio = dts * Cpost / (0.4 * Hmin) if Cpost > 0 else 0.0
        res["max_post_ratio"] = max(res["max_post_ratio"], post_ratio)
        if post_ratio > 1.0 + 1e-12:
            res["status"] = "CFL_POST_CHECK_FAILED"; break
        res["visc_diss_J"] += visc_w * dts
        res["substeps"] += 1
        res["pair_visits"] += len(pairs[0])
        remaining -= dts
        if remaining < loop_eps:
            remaining = 0.0
    return res


# ---------------------------------------------------------------- DFSPH port (SPlisHSPlasH)
class DfsphParams:
    def __init__(self, rho0=RHO0, h=0.02, dt=1.0 / 60.0, max_error_pct=0.01,
                 max_error_v_pct=0.1, min_iter=2, max_iter=100, max_iter_v=100,
                 use_divergence=True, gvec=(0, 0, -GRAV), visc_alpha=0.0,
                 bounds=None, bounds_radius=None):
        self.rho0 = rho0
        self.h = h
        self.dt = dt
        self.max_error_pct = max_error_pct
        self.max_error_v_pct = max_error_v_pct
        self.min_iter = min_iter
        self.max_iter = max_iter
        self.max_iter_v = max_iter_v
        self.use_divergence = use_divergence
        self.gvec = np.asarray(gvec, dtype=np.float64)
        self.visc_alpha = visc_alpha
        self.bounds = bounds
        self.bounds_radius = bounds_radius


class DfsphState:
    def __init__(self, x, v, m, h, rho0=RHO0, boundary_pos=None, boundary_vol=None):
        self.x = np.array(x, dtype=np.float64)
        self.v = np.array(v, dtype=np.float64)
        self.m = np.asarray(m, dtype=np.float64) * np.ones(len(x))
        self.h = np.asarray(h, dtype=np.float64) * np.ones(len(x))
        self.rho0 = rho0
        self.V = self.m / rho0
        self.rho = np.zeros(len(x))
        self.bx = np.zeros((0, 3)) if boundary_pos is None else np.array(boundary_pos, dtype=np.float64)
        self.bv = np.full(len(self.bx), 0.0) if boundary_vol is None else np.array(boundary_vol, dtype=np.float64)

    def copy(self):
        return DfsphState(self.x.copy(), self.v.copy(), self.m.copy(), self.h.copy(),
                          self.rho0, self.bx.copy(), self.bv.copy())


def boundary_box(minv, maxv, dx, z_extent=None, include_top=False, layers=2):
    """Static boundary particle lattice on the walls of an AABB (SI)."""
    lo = np.asarray(minv, float); hi = np.asarray(maxv, float)
    pts = set()
    def add(p):
        pts.add((round(float(p[0]), 9), round(float(p[1]), 9), round(float(p[2]), 9)))
    zmax_eff = hi[2] if z_extent is None else min(hi[2], z_extent)
    # x walls
    for xx, sgn in ((lo[0], -1.0), (hi[0], 1.0)):
        for lay in range(layers):
            x = xx + sgn * lay * dx
            n1 = int(round((hi[1] - lo[1]) / dx)) + 2
            n2 = int(round((zmax_eff - lo[2]) / dx)) + 2
            for iy in range(-1, n1):
                for iz in range(-1, n2):
                    y = lo[1] + iy * dx; z = lo[2] + iz * dx
                    if y < lo[1] - dx - 1e-9 or y > hi[1] + dx + 1e-9: continue
                    if z > zmax_eff + dx + 1e-9: continue
                    add((x, y, z))
    for yy, sgn in ((lo[1], -1.0), (hi[1], 1.0)):
        for lay in range(layers):
            y = yy + sgn * lay * dx
            n1 = int(round((hi[0] - lo[0]) / dx)) + 2
            n2 = int(round((zmax_eff - lo[2]) / dx)) + 2
            for ix in range(-1, n1):
                for iz in range(-1, n2):
                    x = lo[0] + ix * dx; z = lo[2] + iz * dx
                    if x < lo[0] - dx - 1e-9 or x > hi[0] + dx + 1e-9: continue
                    if z > zmax_eff + dx + 1e-9: continue
                    add((x, y, z))
    # bottom and optional top
    planes = [(lo[2], -1.0)]
    if include_top:
        planes.append((hi[2], 1.0))
    for zz, sgn in planes:
        for lay in range(layers):
            z = zz + sgn * lay * dx
            n1 = int(round((hi[0] - lo[0]) / dx)) + 2
            n2 = int(round((hi[1] - lo[1]) / dx)) + 2
            for ix in range(-1, n1):
                for iy in range(-1, n2):
                    x = lo[0] + ix * dx; y = lo[1] + iy * dx
                    if x < lo[0] - dx - 1e-9 or x > hi[0] + dx + 1e-9: continue
                    if y < lo[1] - dx - 1e-9 or y > hi[1] + dx + 1e-9: continue
                    add((x, y, z))
    arr = np.array(sorted(pts), dtype=np.float64)
    # Regular-lattice specialization of Akinci2012 volume: the two boundary
    # layers at 0 and -dx continue the fluid lattice exactly within support 2*dx,
    # so V_b = dx^3 gives rho = rho0 at wall-adjacent fluid grains (D0 check).
    return arr, np.full(len(arr), dx ** 3)


def _pairs_generic(x, h_ref, max_support):
    n = len(x)
    if n < 2:
        return np.zeros(0, int), np.zeros(0, int)
    tree = cKDTree(x)
    pr = tree.query_pairs(max_support * 1.000001, output_type='ndarray')
    if len(pr) == 0:
        return np.zeros(0, int), np.zeros(0, int)
    i = pr[:, 0].astype(int); j = pr[:, 1].astype(int)
    d = np.linalg.norm(x[i] - x[j], axis=1)
    ok = d < np.maximum(2.0 * h_ref[i], 2.0 * h_ref[j])
    return i[ok], j[ok]


def dfsph_compute_nb(s):
    h = s.h
    maxsup = float(2.0 * np.max(h))
    i, j = _pairs_generic(s.x, h, maxsup)
    bi = []; bj = []; bg = []; bd = []
    if len(s.bx):
        tree = cKDTree(s.bx)
        # query all boundary neighbors per fluid particle (uniform h)
        lists = tree.query_ball_point(s.x, r=maxsup)
        for fi, lst in enumerate(lists):
            if not lst:
                continue
            bx = s.bx[lst]
            diff = s.x[fi] - bx
            d = np.linalg.norm(diff, axis=1)
            ok = d < maxsup
            if np.any(ok):
                for bidx, dd, df in zip(np.array(lst)[ok], d[ok], diff[ok]):
                    bi.append(fi); bj.append(int(bidx)); bd.append(float(dd)); bg.append(df)
    bi = np.array(bi, dtype=int); bj = np.array(bj, dtype=int)
    return i, j, bi, bj, (np.array(bg, float) if len(bg) else np.zeros((0, 3)))


def dfsph_grads(s, nb):
    i, j, bi, bj, bg = nb
    h = s.h
    if len(i):
        diff = s.x[i] - s.x[j]
        gij = cubic_grad(diff, np.maximum(h[i], h[j]))
    else:
        gij = np.zeros((0, 3))
    if len(bi):
        gb = cubic_grad(bg, h[bi])
    else:
        gb = np.zeros((0, 3))
    return gij, gb


def dfsph_density(s, nb, gij_unused=None):
    i, j, bi, bj, bg = nb
    h = s.h
    rho0 = s.rho0
    rho = s.m * cubic_w(0.0, h)
    if len(i):
        d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
        hh = np.maximum(h[i], h[j])
        W = cubic_w(d, hh)
        np.add.at(rho, i, s.m[j] * W)
        np.add.at(rho, j, s.m[i] * W)
    if len(bi):
        d = np.linalg.norm(bg, axis=1)
        hh = h[bi]
        W = cubic_w(d, hh)
        np.add.at(rho, bi, rho0 * s.bv[bj] * W)
    s.rho = rho
    return rho


def dfsph_pressure_accel(s, nb, gij, gb, pvec):
    """a_i from p/rho^2-like scalar pvec (volume form)."""
    i, j, bi, bj, bg = nb
    n = len(s.x)
    a = np.zeros((n, 3))
    if len(i):
        psum = pvec[i] + pvec[j]
        f = gij * (psum)[:, None]
        np.add.at(a, i, -(s.V[j])[:, None] * f)
        np.add.at(a, j, +(s.V[i])[:, None] * f)
        # NB: above gives a_i -= V_j (pi+pj) grad_ij; a_j -= V_i (pi+pj) grad_ji = +...
    if len(bi):
        # SPlisHSPlasH Akinci boundary term: a = p_i * grad_p_j = -V_b p_i gradW.
        # Optional factor is a research knob (default 1.0 = literal port).
        f = gb * (DFSPH_BC_P_FACTOR * pvec[bi])[:, None]
        np.add.at(a, bi, -(s.bv[bj])[:, None] * f)
    return a


def dfsph_aij_pj(s, nb, a, gij, gb):
    i, j, bi, bj, bg = nb
    val = np.zeros(len(s.x))
    if len(i):
        dotij = np.sum((a[i] - a[j]) * gij, axis=1)
        np.add.at(val, i, s.V[i] * dotij)
        np.add.at(val, j, s.V[j] * dotij)
    if len(bi):
        dotb = np.sum(a[bi] * gb, axis=1)
        np.add.at(val, bi, s.bv[bj] * dotb)
    return val


def dfsph_delta(s, nb, gij, gb):
    """delta_i = V_i*sum_f (v_i-v_j).grad + sum_b V_b (v_i-v_b).grad (1/s)."""
    i, j, bi, bj, bg = nb
    delta = np.zeros(len(s.x))
    if len(i):
        dotij = np.sum((s.v[i] - s.v[j]) * gij, axis=1)
        np.add.at(delta, i, s.V[i] * dotij)
        np.add.at(delta, j, s.V[j] * dotij)
    if len(bi):
        dotb = np.sum((s.v[bi] - 0.0) * gb, axis=1)
        np.add.at(delta, bi, s.bv[bj] * dotb)
    return delta


def dfsph_neighbor_count(s, nb):
    i, j, bi, bj, bg = nb
    cnt = np.zeros(len(s.x), dtype=int)
    if len(i):
        np.add.at(cnt, i, 1); np.add.at(cnt, j, 1)
    if len(bi):
        np.add.at(cnt, bi, 1)
    return cnt


def dfsph_step(s, prm, ledger=None):
    """Port of SPlisHSPlasH TimeStepDFSPH::step (no warmstart, no viscosity)."""
    dt = prm.dt
    n = len(s.x)
    res = {"status": "OK", "iter_v": 0, "iter_p": 0, "density_err_v_pct": 0.0,
           "density_err_p_pct": 0.0, "boundary_impulse_Ns": np.zeros(3),
           "W_pressure_J": 0.0, "ke_before_pressure": 0.0}
    if not (np.isfinite(dt) and dt > 0) or n == 0:
        res["status"] = "INVALID_INPUT"; return res
    nb = dfsph_compute_nb(s)
    gij, gb = dfsph_grads(s, nb)
    i, j, bi, bj, bg = nb
    h = s.h
    rho0 = s.rho0
    dfsph_density(s, nb)
    # computeDFSPHFactor
    sum_grad_p_k = np.zeros(n)
    grad_p_i = np.zeros((n, 3))
    if len(i):
        Vg_i = gij * s.V[j][:, None]   # V_j * gradW(x_i - x_j) -> grad_p_i at i
        Vg_j = gij * s.V[i][:, None]   # V_i * gradW(x_j - x_i) = -V_i * gij
        np.add.at(sum_grad_p_k, i, np.sum(Vg_i * Vg_i, axis=1))
        np.add.at(sum_grad_p_k, j, np.sum(Vg_j * Vg_j, axis=1))
        np.add.at(grad_p_i, i, Vg_i)
        np.add.at(grad_p_i, j, -Vg_j)
    if len(bi):
        # SPlisHSPlasH: boundary contributes to grad_p_i only (no separate |grad_p_j|^2 add).
        Vbg = gb * (DFSPH_BC_P_FACTOR * s.bv[bj])[:, None]
        np.add.at(grad_p_i, bi, Vbg)
    sum_grad_p_k += np.sum(grad_p_i * grad_p_i, axis=1)
    factor = np.where(sum_grad_p_k > 1e-20, 1.0 / np.maximum(sum_grad_p_k, 1e-30), 0.0)
    ncnt = dfsph_neighbor_count(s, nb)
    deficient = ncnt < 20
    # ---- divergence solve
    if prm.use_divergence:
        delta = dfsph_delta(s, nb, gij, gb)
        densityAdv = np.maximum(delta, 0.0)
        densityAdv[deficient] = 0.0
        factorV = factor / dt
        pv = densityAdv * factorV
        maxIter = prm.max_iter_v
        eta = (1.0 / dt) * prm.max_error_v_pct * 0.01 * rho0
        it = 0
        chk = False
        avg_err = 0.0
        while ((not chk) or (it < 1)) and it < maxIter:
            chk = True
            a = dfsph_pressure_accel(s, nb, gij, gb, pv)
            aij = dfsph_aij_pj(s, nb, a, gij, gb) * dt
            s_i = -densityAdv
            resid = np.minimum(s_i - aij, 0.0)
            resid[deficient] = 0.0
            pv = np.maximum(pv - 0.5 * resid * factorV, 0.0)
            density_error = -rho0 * float(np.sum(resid))
            avg_err = density_error / n
            chk = avg_err <= eta
            it += 1
            if it >= maxIter:
                break
        res["iter_v"] = it
        res["density_err_v_pct"] = 100.0 * max(abs(avg_err), 0.0) / rho0
        # apply velocity update from pv, boundary forces
        a = dfsph_pressure_accel(s, nb, gij, gb, pv)
        ke0 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
        s.v = s.v + dt * a
        ke1 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
        res["W_pressure_J"] += ke1 - ke0
        # boundary impulse = -sum m_i * a_boundary_i * dt
        if len(bi):
            ab = -(s.bv[bj][:, None] * gb * pv[bi][:, None])
            imp = np.zeros(3)
            for q in range(len(bi)):
                imp += -s.m[bi[q]] * ab[q] * dt
            res["boundary_impulse_Ns"] += imp
        factor = factorV * dt  # restore the step factor (SPlisHSPlasH: factor *= h after *= invH)
    # ---- non-pressure forces: gravity + optional Monaghan viscosity (AM-compatible alpha/eps)
    s.v = s.v + prm.gvec[None, :] * dt
    if getattr(prm, "visc_alpha", 0.0) > 0.0 and len(i):
        diff = s.x[i] - s.x[j]
        d2 = np.sum(diff * diff, axis=1)
        d = np.sqrt(d2)
        hh = np.maximum(h[i], h[j])
        vdotr = np.sum((s.v[i] - s.v[j]) * diff, axis=1)
        # c(ρ) for Tait-like sound speed from DFSPH? Incompressible: use rho0-based c = sqrt(B*gamma/rho0)
        c = np.sqrt(2000.0 * 7.0 / rho0 * np.maximum(s.rho / rho0, 1e-12) ** 6)
        cbar = 0.5 * (c[i] + c[j])
        rhobar = 0.5 * (s.rho[i] + s.rho[j])
        eps2 = (0.01 ** 2) * hh * hh
        pi = np.where(vdotr < 0.0, -prm.visc_alpha * cbar * hh * vdotr /
                      np.maximum(rhobar * (d2 + eps2), 1e-30), 0.0)
        Fv = gij * (-s.m[i] * s.m[j] * pi)[:, None]
        pwr = np.sum(Fv * (s.v[i] - s.v[j]), axis=1)
        res["visc_diss_J"] = float(np.sum(np.maximum(-pwr, 0.0))) * dt
        acc = np.zeros((n, 3))
        np.add.at(acc, i, Fv / s.m[i][:, None])
        np.add.at(acc, j, -Fv / s.m[j][:, None])
        s.v = s.v + dt * acc
    # ---- pressure solve (constant density)
    delta = dfsph_delta(s, nb, gij, gb)
    densityAdv = s.rho / rho0 + dt * delta
    factorP = factor / (dt * dt)
    s_i0 = 1.0 - densityAdv
    resid0 = np.minimum(s_i0, 0.0)
    p = -resid0 * factorP
    eta = prm.max_error_pct * 0.01 * rho0
    it = 0
    chk = False
    avg_err = 0.0
    while ((not chk) or (it < prm.min_iter)) and it < prm.max_iter:
        chk = True
        a = dfsph_pressure_accel(s, nb, gij, gb, p)
        aij = dfsph_aij_pj(s, nb, a, gij, gb) * (dt * dt)
        resid_vec = np.minimum(s_i0 - aij, 0.0)
        p = np.maximum(p - 0.5 * (s_i0 - aij) * factorP, 0.0)
        density_error = -rho0 * float(np.sum(resid_vec))
        avg_err = density_error / n
        chk = avg_err <= eta
        it += 1
        if it >= prm.max_iter:
            break
    res["iter_p"] = it
    res["density_err_p_pct"] = 100.0 * max(abs(avg_err), 0.0) / rho0
    a = dfsph_pressure_accel(s, nb, gij, gb, p)
    ke0 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
    s.v = s.v + dt * a
    ke1 = 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))
    res["W_pressure_J"] += ke1 - ke0
    if len(bi):
        ab = -(s.bv[bj][:, None] * gb * p[bi][:, None])
        imp = np.zeros(3)
        for q in range(len(bi)):
            imp += -s.m[bi[q]] * ab[q] * dt
        res["boundary_impulse_Ns"] += imp
    # final positions
    s.x = s.x + dt * s.v
    if prm.bounds is not None:
        lo = np.asarray(prm.bounds[0], float); hi = np.asarray(prm.bounds[1], float)
        R = prm.bounds_radius if prm.bounds_radius is not None else 0.5 * float(np.min(s.h))
        imp = np.zeros(3)
        pens = 0
        for ax in range(3):
            low = s.x[:, ax] < lo[ax] + R
            if np.any(low):
                s.x[low, ax] = lo[ax] + R
                neg = low & (s.v[:, ax] < 0)
                imp[ax] += -float(np.sum(s.m[neg] * s.v[neg, ax]))
                s.v[neg, ax] = 0.0
                pens += int(np.sum(low))
            high = s.x[:, ax] > hi[ax] - R
            if np.any(high):
                s.x[high, ax] = hi[ax] - R
                pos = high & (s.v[:, ax] > 0)
                imp[ax] += float(np.sum(s.m[pos] * s.v[pos, ax]))
                s.v[pos, ax] = 0.0
                pens += int(np.sum(high))
        res["bounds_impulse_Ns"] = imp
        res["bounds_corrections"] = pens
    return res


# ---------------------------------------------------------------- surface fields
def marching_tetrahedra_volume(field, spacing, iso):
    f = np.asarray(field, dtype=np.float64)
    nx, ny, nz = f.shape
    vol = 0.0
    tets = [((0, 0, 0), (1, 0, 0), (1, 1, 0), (1, 1, 1)),
            ((0, 0, 0), (0, 1, 0), (1, 1, 0), (1, 1, 1)),
            ((0, 0, 0), (0, 1, 0), (0, 1, 1), (1, 1, 1)),
            ((0, 0, 0), (0, 0, 1), (0, 1, 1), (1, 1, 1)),
            ((0, 0, 0), (1, 0, 0), (1, 0, 1), (1, 1, 1)),
            ((0, 0, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1))]
    for i in range(nx - 1):
        for j in range(ny - 1):
            for k in range(nz - 1):
                vals = np.array([[[f[i + a, j + b, k + c] for c in (0, 1)] for b in (0, 1)] for a in (0, 1)])
                if np.all(vals > iso) or np.all(vals <= iso):
                    continue
                for tet in tets:
                    pv = np.array([vals[a, b, c] for (a, b, c) in tet])
                    pp = np.array([(a, b, c) for (a, b, c) in tet], dtype=np.float64) * spacing
                    inside = pv > iso
                    if inside.all() or not inside.any():
                        continue
                    poly = []
                    for (u, v) in ((0, 1), (0, 2), (0, 3), (1, 2), (1, 3), (2, 3)):
                        if inside[u] != inside[v]:
                            t = (iso - pv[u]) / (pv[v] - pv[u])
                            poly.append(pp[u] + t * (pp[v] - pp[u]))
                    if len(poly) < 3:
                        continue
                    poly = np.array(poly)
                    for q in range(1, len(poly) - 1):
                        vol += abs(np.dot(poly[0], np.cross(poly[q], poly[q + 1]))) / 6.0
    return float(vol)


def density_field_points(x, V, lo, hi, n, field_fn):
    """Evaluate field_fn(points)->values on regular grid; returns (field, spacing)."""
    axes = [np.linspace(lo[a], hi[a], n) for a in range(3)]
    sp = (hi[0] - lo[0]) / (n - 1)
    X, Y, Z = np.meshgrid(*axes, indexing='ij')
    pts = np.stack([X.ravel(), Y.ravel(), Z.ravel()], axis=1)
    val = field_fn(pts)
    return val.reshape(n, n, n), sp
