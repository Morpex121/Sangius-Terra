"""CPU research mirror of Game/Source/Game/Runes/WaterSphCore.cpp (WATER-SYSTEM-COMPREHENSIVE-RD-1).

Units mirror the C++ core: positions cm, velocity cm/s, mass kg, density kg/m3,
pressure Pa, acceleration cm/s2.  The mirror is NOT compiled UE code: every result
produced with it is CPU_EXPERIMENT_VERIFIED, never UE/native verification.

Includes:
  * mirror_step        - line-for-line algorithm of FCore::ComputeDensityPressure,
                         StepForces, Step, ResolveCells, CflSubstepCount
  * pressure law variants: "current" ((Pi+Pj)/(rhoi rhoj) grad W(max h)),
                           "consistent" (Pi/rhoi^2 + Pj/rhoj^2) grad W(max h),
                           "cubic" (Monaghan cubic spline, 3D)
  * pbf_step           - Position Based Fluids (Macklin & Mueller 2013)
  * dfsph_step         - simplified DFSPH (Bender & Koschier 2015)
  * neighbor pairs: brute force oracle vs spatial hash (mirror of FNeighborGrid)
  * marching tetrahedra isosurface volume (D10)
"""
from __future__ import annotations
import math
import time
import numpy as np
from scipy.spatial import cKDTree

RHO0 = 1000.0
STIFF_B = 2000.0
GAMMA = 7.0
VISC = 0.018
GRAV = 980.0
M5_TO_CM5 = 100.0 ** 5


# ----------------------------------------------------------------- kernels
def poly6_w(r, h):
    """3D Poly6 W (cm^-3). Scalar/array r, scalar or array h (broadcast)."""
    r = np.asarray(r, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    q = h * h - r * r
    val = 315.0 / (64.0 * math.pi * h ** 9) * q ** 3
    # C++: `if (DistCm < 0.f || DistCm >= H) return 0.f;` - NaN fails both
    # comparisons and is NOT rejected, so it propagates (D12 mutation mirror).
    return np.where((r < 0.0) | (r >= h), 0.0, val)


def poly6_grad_cpp(diff, h):
    """Vectorised WaterSph::Poly6GradW. diff: (M,3), h scalar or (M,)."""
    diff = np.asarray(diff, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    r = np.linalg.norm(diff, axis=1)
    hb = np.broadcast_to(h, r.shape)
    q = hb * hb - r * r
    t = -945.0 / (32.0 * math.pi * hb ** 9)
    mask = (r > 1.0e-6) & (r < hb)
    coef = np.where(mask, t * q * q, 0.0)
    return diff * coef[:, None]


def cubic_w(r, h):
    """3D Monaghan cubic spline W (cm^-3), support h."""
    r = np.asarray(r, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    sig = 1.0 / (math.pi * h ** 3)
    q = r / h
    w = np.where(q <= 0.5, 1.0 - 6.0 * q * q + 6.0 * q ** 3, 2.0 * (1.0 - q) ** 3)
    w = np.where((q > 0.5) & (q < 1.0), w, np.where(q <= 0.5, w, 0.0))
    return sig * w


def cubic_grad_cpp(diff, h):
    """dW/dr * (diff/r) for the cubic spline, support h."""
    diff = np.asarray(diff, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    r = np.linalg.norm(diff, axis=1)
    hb = np.broadcast_to(h, r.shape)
    q = r / hb
    sig = 1.0 / (math.pi * hb ** 3)
    dw = np.where(q <= 0.5, (-12.0 * q + 18.0 * q * q) / hb,
                  np.where(q < 1.0, -6.0 * (1.0 - q) ** 2 / hb, 0.0))
    mask = (r > 1.0e-6) & (q < 1.0)
    coef = np.where(mask, sig * dw / np.where(r > 0, r, 1.0), 0.0)
    return diff * coef[:, None]


# ----------------------------------------------------------------- state
class State:
    def __init__(self, x, v, m, r):
        n = len(x)
        self.x = np.array(x, dtype=np.float64)
        self.v = np.array(v, dtype=np.float64)
        self.m = np.array(m, dtype=np.float64)
        self.r = np.full(n, float(r), dtype=np.float64) if np.ndim(r) == 0 else np.array(r, dtype=np.float64)
        self.rho = np.full(n, RHO0, dtype=np.float64)
        self.P = np.zeros(n, dtype=np.float64)

    def copy(self):
        s = State(self.x.copy(), self.v.copy(), self.m.copy(), self.r.copy())
        s.rho = self.rho.copy(); s.P = self.P.copy()
        return s


def _pairs(x, h):
    maxh = float(np.max(h)) if len(h) else 0.0
    if maxh <= 0:
        return np.zeros(0, np.int64), np.zeros(0, np.int64)
    if not np.all(np.isfinite(x)):
        # FNeighborGrid::Build returns false (Full/sequential) for NaN positions.
        ii, jj = np.triu_indices(len(x), 1)
        return ii.astype(np.int64), jj.astype(np.int64)
    tree = cKDTree(x)
    pairs = tree.query_pairs(maxh * 1.000001, output_type='ndarray')
    if len(pairs) == 0:
        return np.zeros(0, np.int64), np.zeros(0, np.int64)
    i = pairs[:, 0].astype(np.int64); j = pairs[:, 1].astype(np.int64)
    d = np.linalg.norm(x[i] - x[j], axis=1)
    ok = (np.maximum(h[i], h[j]) > d)
    return i[ok], j[ok]


# ----------------------------------------------------------------- density / pressure (mirror)
def compute_density_pressure(s: State, kernel="poly6", rho0=RHO0, B=STIFF_B, gamma=GAMMA,
                              p_clamp=False):
    n = len(s.x)
    h = 2.0 * s.r
    W0 = poly6_w(0.0, h) if kernel == "poly6" else cubic_w(0.0, h)
    rho = s.m * W0
    i, j = _pairs(s.x, h)
    d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
    # C++ mirror: density of i receives m_j W(d, 2 r_j); density of j receives
    # m_i W(d, 2 r_i). Unordered pair list -> add both directions.
    Wi = poly6_w(d, h[j]) if kernel == "poly6" else cubic_w(d, h[j])
    Wj = poly6_w(d, h[i]) if kernel == "poly6" else cubic_w(d, h[i])
    np.add.at(rho, i, s.m[j] * Wi)
    np.add.at(rho, j, s.m[i] * Wj)
    s.rho = np.maximum(rho * 1.0e6, 1.1754944e-38)
    s.P = B * (np.power(s.rho / rho0, gamma) - 1.0)
    if p_clamp:
        s.P = np.maximum(s.P, 0.0)
    return i, j, d


def compute_forces_current(s: State, i, j, d, gravity=GRAV, gvec=None,
                           law="current", kernel="poly6", mu=VISC,
                           with_viscosity=True, B=STIFF_B):
    n = len(s.x)
    a = np.zeros((n, 3))
    if gvec is None:
        a[:, 2] = -gravity
    else:
        a[:] = gvec
    h = 2.0 * s.r
    diff = s.x[i] - s.x[j]
    pairh = np.maximum(h[i], h[j])
    grad = poly6_grad_cpp(diff, pairh) if kernel == "poly6" else cubic_grad_cpp(diff, pairh)
    if law == "current":
        # C++: (Pi+Pj)/(rhoi*rhoj) * 100^5 * grad, per-pair once (j<=i skip -> unordered pair)
        po = (s.P[i] + s.P[j]) / (s.rho[i] * s.rho[j]) * M5_TO_CM5
    elif law == "consistent":
        po = (s.P[i] / s.rho[i] ** 2 + s.P[j] / s.rho[j] ** 2) * M5_TO_CM5
    elif law == "none":
        po = np.zeros_like(d)
    else:
        raise ValueError(law)
    # C++ keeps the pair force only when both masses are positive; mirror that
    # guard so a zero-mass grain receives gravity only (D12 mutation).
    pair_ok = (s.m[i] > 0) & (s.m[j] > 0)
    F = grad * (s.m[i] * s.m[j] * po * pair_ok)[:, None]
    ai = np.zeros((n, 3)); aj = np.zeros((n, 3))
    # C++: Accel[i] -= Common ; Accel[j] += Common, Common = m_i * po * grad_i W.
    # Symmetric per-particle force magnitude F = m_i m_j po grad_i W gives the
    # same acceleration for equal masses and satisfies Newton's third law for
    # unequal masses (the C++ unequal-mass branch).
    np.add.at(ai, i, F)
    np.add.at(aj, j, F)
    posm = s.m > 0
    a[posm] -= (ai / np.where(posm, s.m, 1.0)[:, None])[posm]
    a[posm] += (aj / np.where(posm, s.m, 1.0)[:, None])[posm]
    if with_viscosity and mu > 0:
        H = 2.0 * np.maximum(s.r[i], s.r[j])
        ok = (d > 1e-6) & (d < H)
        W = poly6_w(d, H) if kernel == "poly6" else cubic_w(d, H)
        rel = s.v[j] - s.v[i]
        damp = mu * 10.0 * W[ok][:, None] * rel[ok]
        vi = np.zeros((n, 3)); vj = np.zeros((n, 3))
        np.add.at(vi, i[ok], damp)
        np.add.at(vj, j[ok], -damp)
        a += vi / np.maximum(s.m, 1e-12)[:, None]
        a -= vj / np.maximum(s.m, 1e-12)[:, None]
    return a


def pressure_work_rate(s: State, a: np.ndarray, kernel="poly6", law="current", B=STIFF_B):
    """Independent dE/dt check (SPH-PRESSURE-SI-1): P_mech = sum m v.a vs -sum m P/rho^2 drho/dt."""
    h = 2.0 * s.r
    i, j = _pairs(s.x, h)
    diff = s.x[i] - s.x[j]
    ph = np.maximum(h[i], h[j])
    grad = poly6_grad_cpp(diff, ph) if kernel == "poly6" else cubic_grad_cpp(diff, ph)
    if law == "current":
        po = (s.P[i] + s.P[j]) / (s.rho[i] * s.rho[j]) * M5_TO_CM5
    elif law == "consistent":
        po = (s.P[i] / s.rho[i] ** 2 + s.P[j] / s.rho[j] ** 2) * M5_TO_CM5
    else:
        po = np.zeros_like(d)
    F = grad * (s.m[i] * s.m[j] * po)[:, None]
    # pair force on i is -F; on j is +F; F is m_i*a_i (kg cm/s2) so F*v*1e-4 is W.
    power = np.sum((-F) * s.v[i] + F * s.v[j]) * 1e-4
    # independent: d rho_i/dt = sum_j m_j (vi-vj) . grad_i W_ij(h_j)
    d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
    diff = s.x[i] - s.x[j]
    grad_for_i = poly6_grad_cpp(diff, h[j]) if kernel == "poly6" else cubic_grad_cpp(diff, h[j])
    grad_for_j = poly6_grad_cpp(diff, h[i]) if kernel == "poly6" else cubic_grad_cpp(diff, h[i])
    # C++ gradient convention: Poly6GradW(Diff = Pi - Pj) is grad_i W.
    # For j, Diff_j = Pj - Pi = -diff -> -gradW_j, and (v_j - v_i) . (-gradW_j)
    # = (v_i - v_j) . gradW_j. Mirror uses the same positive-diff convention.
    drho = np.zeros(len(s.x))
    np.add.at(drho, i, s.m[j] * np.sum((s.v[i] - s.v[j]) * grad_for_i, axis=1))
    np.add.at(drho, j, s.m[i] * np.sum((s.v[i] - s.v[j]) * grad_for_j, axis=1))
    work = -np.sum(s.m * s.P / (s.rho ** 2) * drho) * 1e6  # P/rho^2 (m^5) -> cm^5
    return float(power), float(work)


def cfl_substeps(s: State, dt, rho0=RHO0, B=STIFF_B, gamma=GAMMA, mu=VISC):
    """Exact mirror of FCore::CflSubstepCount (HMax, initial RhoMax, VMax)."""
    if dt <= 0 or len(s.x) == 0:
        return 1
    HMax = float(np.max(2.0 * s.r))
    RhoMax = max(rho0, float(np.max(s.rho)))
    VMax = float(np.max(np.linalg.norm(s.v, axis=1)))
    if HMax <= 1e-4:
        return 1
    c0 = 100.0 * math.sqrt(B * gamma / rho0)
    cs = c0 * (RhoMax / rho0) ** 3
    nu = mu / rho0 * 1e4
    limit = 0.4 * HMax / max(cs, 1e-6)
    if VMax > 1e-6:
        limit = min(limit, 0.4 * HMax / VMax)
    limit = min(limit, 0.125 * HMax * HMax / max(nu, 1e-6))
    return max(1, int(math.ceil(dt / max(limit, 1e-6))))


def resolve_cells(s: State, bounds, restitution=0.2, impact_min=100.0):
    """Mirror of FCore::ResolveCells on axis-aligned bounds [min, max]."""
    lo = np.asarray(bounds[0], dtype=np.float64)
    hi = np.asarray(bounds[1], dtype=np.float64)
    hits = 0
    for ax in range(3):
        r = s.r
        low = lo[ax] + r
        high = hi[ax] - r
        m = s.x[:, ax] < low
        s.x[m, ax] = low[m]
        inv = m & (s.v[:, ax] < 0)
        vin = -s.v[inv, ax]
        s.v[inv, ax] = np.where(vin >= impact_min, vin * restitution, 0.0)
        hits += int(np.sum(inv))
        m = s.x[:, ax] > high
        s.x[m, ax] = high[m]
        inv = m & (s.v[:, ax] > 0)
        vin = s.v[inv, ax]
        s.v[inv, ax] = np.where(vin >= impact_min, -vin * restitution, 0.0)
        hits += int(np.sum(inv))
    return hits


def step_mirror(s: State, dt, rho0=RHO0, B=STIFF_B, gamma=GAMMA, mu=VISC,
                gvec=None, law="current", kernel="poly6", bounds=None,
                viscosity=True, use_cfl=True, restitution=0.2, p_clamp=False):
    """FCore::Step mirror. Returns dict of diagnostics."""
    i, j, d = compute_density_pressure(s, kernel=kernel, rho0=rho0, B=B, gamma=gamma,
                                       p_clamp=p_clamp)
    N = cfl_substeps(s, dt, rho0, B, gamma, mu) if use_cfl else 1
    dts = dt / N
    maxrho = float(np.max(s.rho))
    maxP = float(np.max(s.P))
    for k in range(N):
        a = compute_forces_current(s, i, j, d, gvec=gvec, law=law, kernel=kernel,
                                   mu=mu, with_viscosity=viscosity, B=B)
        s.v += a * dts
        s.x += s.v * dts
        if bounds is not None:
            resolve_cells(s, bounds, restitution=restitution)
        if k + 1 < N:
            i, j, d = compute_density_pressure(s, kernel=kernel, rho0=rho0, B=B, gamma=gamma,
                                               p_clamp=p_clamp)
            maxrho = max(maxrho, float(np.max(s.rho)))
            maxP = max(maxP, float(np.max(s.P)))
    return {"substeps": N, "dt_sub": dts, "rho_max_mid": maxrho, "P_max_mid": maxP}


def kinetic_energy(s: State):
    return float(np.sum(0.5 * s.m * np.sum(s.v ** 2, axis=1)) * 1e-4)


def eos_potential(s: State, rho0=RHO0, B=STIFF_B, gamma=GAMMA):
    """Uc = sum m u(rho), u = B/rho0 * [((s^(gamma-1)-1)/(gamma-1)) + 1/s - 1] for rho0 units (s=rho/rho0)."""
    ss = s.rho / rho0
    u = B / rho0 * ((ss ** (gamma - 1.0) - 1.0) / (gamma - 1.0) + 1.0 / ss - 1.0)
    return float(np.sum(s.m * u))


def momentum(s: State):
    return s.m @ s.v


# ----------------------------------------------------------------- alternative solvers
def _density_only(p, m, r, kernel="poly6"):
    h = 2.0 * r
    W0 = poly6_w(0.0, h) if kernel == "poly6" else cubic_w(0.0, h)
    rho = m * W0 * 1e6
    i, j = _pairs(p, h)
    d = np.linalg.norm(p[i] - p[j], axis=1)
    ph = np.maximum(h[i], h[j])
    Wi = poly6_w(d, h[j]) if kernel == "poly6" else cubic_w(d, h[j])
    Wj = poly6_w(d, h[i]) if kernel == "poly6" else cubic_w(d, h[i])
    np.add.at(rho, i, m[j] * Wi * 1e6)
    np.add.at(rho, j, m[i] * Wj * 1e6)
    return rho, i, j, d, ph


def pbf_step(s: State, dt, rho0=RHO0, iterations=4, eps_relax=1e-4, viscosity_c=0.01,
             gvec=None, bounds=None, kernel="poly6", with_viscosity=True,
             restitution=0.2):
    """Position Based Fluids (Macklin & Mueller 2013) with mass-weighted Poly6
    constraint C_i = rho_i/rho0 - 1 (support h = 2r, same kernel as the mirror)."""
    g = np.array([0.0, 0.0, -GRAV]) if gvec is None else np.asarray(gvec, dtype=np.float64)
    s.v += g * dt
    if with_viscosity and viscosity_c > 0:
        i, j = _pairs(s.x, 2.0 * s.r)
        d = np.linalg.norm(s.x[i] - s.x[j], axis=1)
        ph = np.maximum(2.0 * s.r[i], 2.0 * s.r[j])
        w = np.where(d < ph, (1.0 - d / ph) ** 3, 0.0)
        diff = s.v[j] - s.v[i]
        num = np.zeros((len(s.x), 3)); den = np.zeros(len(s.x))
        for k in range(3):
            np.add.at(num[:, k], i, diff[:, k] * w)
        np.add.at(den, i, w)
        s.v += viscosity_c * num / np.maximum(den, 1e-8)[:, None]
    p = s.x.copy()
    sc = 1e6 / rho0  # cm-based scaling to dimensionless C gradient
    for it in range(iterations):
        rho, i, j, d, ph = _density_only(p, s.m, s.r, kernel)
        C = rho / rho0 - 1.0
        diff = p[i] - p[j]
        grad = poly6_grad_cpp(diff, ph) if kernel == "poly6" else cubic_grad_cpp(diff, ph)
        # |grad_i C_k|^2 summed over all constraints k, per particle i
        g2 = np.sum(grad ** 2, axis=1) * sc * sc
        sum_k = np.zeros(len(p))
        np.add.at(sum_k, i, s.m[j] ** 2 * g2)
        np.add.at(sum_k, j, s.m[i] ** 2 * g2)
        lam = -C / (sum_k + eps_relax)
        dx = np.zeros_like(p)
        for k in range(3):
            np.add.at(dx[:, k], i, sc * (lam[i] + lam[j]) * s.m[j] * grad[:, k])
            np.add.at(dx[:, k], j, -sc * (lam[i] + lam[j]) * s.m[i] * grad[:, k])
        p += dx
    s.v = (p - s.x) / dt
    s.x = p
    if bounds is not None:
        resolve_cells(s, bounds, restitution=restitution)
    compute_density_pressure(s, kernel=kernel, rho0=rho0)
    return {"substeps": iterations}


def pcisph_step(s: State, dt, rho0=RHO0, iterations=3, gvec=None, bounds=None,
                kernel="poly6", restitution=0.2, with_viscosity=True, max_rho_ratio=0.01):
    """PCISPH (Solenthaler & Pajarola 2009) style: predicted density Jacobi pressure
    iterations on the same Poly6/Tait-free constraint. Delta calibrated by probe."""
    g = np.array([0.0, 0.0, -GRAV]) if gvec is None else np.asarray(gvec, dtype=np.float64)
    h = 2.0 * s.r
    i, j = _pairs(s.x, h)
    diff = s.x[i] - s.x[j]
    ph = np.maximum(h[i], h[j])
    grad = poly6_grad_cpp(diff, ph) if kernel == "poly6" else cubic_grad_cpp(diff, ph)
    # delta probe: unit pressure increment pair response (Monaghan/PCISPH)
    # a_i from pressure p_i = 1 -> sum_j m_j * (1/rho0^2 + 1/rho0^2) * 1e10 * grad * ...
    unit = np.sum(grad ** 2, axis=1)
    s_i = np.zeros(len(s.x))
    np.add.at(s_i, i, 2.0 * s.m[j] * (1.0 / rho0 ** 2) * 1e10 * s.m[j] * unit)
    np.add.at(s_i, j, 2.0 * s.m[i] * (1.0 / rho0 ** 2) * 1e10 * s.m[i] * unit)
    delta = 1.0 / max(float(np.max(s_i)) * dt * dt * 1e6, 1e-12)
    # Hydrostatic-friendly delta: d(drho)/dp ~ delta_lag; use Monaghan scale
    P = np.zeros(len(s.x))
    v0 = s.v.copy()
    x0 = s.x.copy()
    rho0_vec, _, _, _, _ = _density_only(x0, s.m, s.r, kernel)
    for it in range(iterations):
        # pressure acceleration with scalar per-particle P
        F = grad * (s.m[i] * s.m[j] * (P[i] + P[j]) / (rho0 * rho0) * 1e10)[:, None]
        acc = np.zeros((len(s.x), 3))
        np.add.at(acc, i, -F); np.add.at(acc, j, F)
        acc = acc / s.m[:, None]
        s.v = v0 + g * dt + acc * dt
        s.x = x0 + s.v * dt
        if bounds is not None:
            resolve_cells(s, bounds, restitution=restitution)
        rho, _, _, _, _ = _density_only(s.x, s.m, s.r, kernel)
        err = np.maximum(rho - rho0, 0.0)
        P += delta * err
        if float(np.max(err)) <= max_rho_ratio * rho0:
            # one more consistent acceleration step with final P
            F = grad * (s.m[i] * s.m[j] * (P[i] + P[j]) / (rho0 * rho0) * 1e10)[:, None]
            acc = np.zeros((len(s.x), 3))
            np.add.at(acc, i, -F); np.add.at(acc, j, F)
            acc = acc / s.m[:, None]
            s.v = v0 + g * dt + acc * dt
            s.x = x0 + s.v * dt
            if bounds is not None:
                resolve_cells(s, bounds, restitution=restitution)
            break
    compute_density_pressure(s, kernel=kernel, rho0=rho0)
    return {"substeps": iterations, "iterations_run": it + 1}


# ----------------------------------------------------------------- neighbors
def neighbors_brute(x, h):
    """Oracle: all unordered pairs (i<j) with dist < max(h_i, h_j), sorted."""
    x = np.asarray(x, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    n = len(x)
    out = []
    for i in range(n):
        d = np.linalg.norm(x[i + 1:] - x[i], axis=1) if i + 1 < n else np.zeros(0)
        hh = np.maximum(h[i], h[i + 1:]) if i + 1 < n else np.zeros(0)
        for off in np.nonzero(d < hh)[0]:
            out.append((i, i + 1 + int(off)))
    return np.array(out, dtype=np.int64).reshape(-1, 2)


def neighbors_grid(x, h):
    """Mirror of FNeighborGrid: cell size W = max(h), 27-cell scan, head/next chains."""
    x = np.asarray(x, dtype=np.float64)
    h = np.asarray(h, dtype=np.float64)
    W = float(np.max(h)) if len(h) else 0.0
    if not (W > 0):
        return np.zeros((0, 2), np.int64)
    # float32 mirror of the C++ guard: |x| >= W*16777216 -> Full (fallback all pairs)
    if np.any(~np.isfinite(x)) or np.max(np.abs(x)) >= W * 16777216.0:
        pairs = []
        for i in range(len(x)):
            for j in range(i + 1, len(x)):
                if np.linalg.norm(x[i] - x[j]) < max(h[i], h[j]):
                    pairs.append((i, j))
        return np.array(pairs, dtype=np.int64).reshape(-1, 2)
    cell = np.floor(x / W).astype(np.int64)
    head = {}
    nxt = [-1] * len(x)
    for i in range(len(x)):
        key = (int(cell[i, 0]), int(cell[i, 1]), int(cell[i, 2]))
        nxt[i] = head.get(key, -1)
        head[key] = i
    pairs = set()
    for i in range(len(x)):
        cx, cy, cz = cell[i]
        for dz in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    j = head.get((cx + dx, cy + dy, cz + dz), -1)
                    while j != -1:
                        if j != i:
                            a, b = (i, j) if i < j else (j, i)
                            if np.linalg.norm(x[a] - x[b]) < max(h[a], h[b]):
                                pairs.add((a, b))
                        j = nxt[j]
    arr = np.array(sorted(pairs), dtype=np.int64)
    return arr.reshape(-1, 2)


# ----------------------------------------------------------------- D10 surface
def marching_tetrahedra_volume(field, origin, spacing, iso):
    """Isosurface volume by marching tetrahedra (6 tets/cube), field[i,j,k] scalar.
    A vertex is inside where field > iso. Returns enclosed volume (cm^3)."""
    f = np.asarray(field, dtype=np.float64)
    nx, ny, nz = f.shape
    vol = 0.0
    # cube corner offsets and 6-tet decomposition (Kuhn subdivision)
    tets = [((0,0,0),(1,0,0),(1,1,0),(1,1,1)),
            ((0,0,0),(0,1,0),(1,1,0),(1,1,1)),
            ((0,0,0),(0,1,0),(0,1,1),(1,1,1)),
            ((0,0,0),(0,0,1),(0,1,1),(1,1,1)),
            ((0,0,0),(1,0,0),(1,0,1),(1,1,1)),
            ((0,0,0),(0,0,1),(1,0,1),(1,1,1))]
    ox, oy, oz = origin
    for i in range(nx - 1):
        for j in range(ny - 1):
            for k in range(nz - 1):
                vals = np.array([[[f[i+a, j+b, k+c] for c in (0,1)] for b in (0,1)] for a in (0,1)])
                if np.all(vals > iso) or np.all(vals <= iso):
                    continue
                for tet in tets:
                    pv = np.array([vals[a, b, c] for (a, b, c) in tet])
                    pp = np.array([(ox + (i + a) * spacing, oy + (j + b) * spacing,
                                    oz + (k + c) * spacing) for (a, b, c) in tet])
                    inside = pv > iso
                    cnt = int(inside.sum())
                    if cnt == 0 or cnt == 4:
                        continue
                    poly = []
                    for (u, v) in ((0,1),(0,2),(0,3),(1,2),(1,3),(2,3)):
                        if inside[u] != inside[v]:
                            t = (iso - pv[u]) / (pv[v] - pv[u])
                            poly.append(pp[u] + t * (pp[v] - pp[u]))
                    if len(poly) < 3:
                        continue
                    poly = np.array(poly)
                    # fan triangulation around poly[0]
                    for q in range(1, len(poly) - 1):
                        vol += abs(np.dot(poly[0], np.cross(poly[q], poly[q + 1]))) / 6.0
    return vol


def density_field_grid(x, m, grid_lo, grid_hi, n, h, kernel="poly6"):
    """Evaluate SPH density on a regular grid (cm). Returns field and spacing."""
    axes = [np.linspace(grid_lo[a], grid_hi[a], n) for a in range(3)]
    sp = (grid_hi[0] - grid_lo[0]) / (n - 1)
    X, Y, Z = np.meshgrid(*axes, indexing='ij')
    pts = np.stack([X.ravel(), Y.ravel(), Z.ravel()], axis=1)
    tree = cKDTree(x)
    d, idx = tree.query(pts, k=min(64, len(x)))
    if d.ndim == 1:
        d = d[:, None]; idx = idx[:, None]
    rho = np.zeros(len(pts))
    W0 = poly6_w(0.0, h)
    for q in range(idx.shape[1]):
        dd = d[:, q]
        rho += np.where(dd < h, m[idx[:, q]] * (poly6_w(dd, h) if kernel == "poly6" else cubic_w(dd, h)) * 1e6, 0.0)
    rho += 0.0 * W0  # self term already in kNN (distance 0 to own particle)
    return rho.reshape(n, n, n), sp
