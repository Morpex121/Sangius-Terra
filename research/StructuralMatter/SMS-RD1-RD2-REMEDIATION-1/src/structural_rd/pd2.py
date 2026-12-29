"""RD-2 peridynamics: calibrated fracture law, arbitrary crack segments,
rotated lattices, symmetric surface/stiffness correction, static linear solver
and stress extraction. SI units, 2D plane stress, thickness=1 m.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from .peridynamics import calibrate_pmb, _lattice_neighbors


def _tri_lattice_in_box(Lx, Ly, dx, angle_deg=0.0, margin=0.0):
    """Triangular lattice points inside [0,Lx]x[0,Ly]; optionally rotated."""
    a = dx * np.sqrt(3.0) / 2.0
    if abs(angle_deg) < 1e-12:
        ny = int(np.floor(Ly / a + 1e-9)) + 1
        pts = []
        for j in range(ny):
            y = j * a
            off = 0.5 * dx if (j % 2) else 0.0
            i = 0
            while True:
                x = i * dx + off
                if x > Lx + 1e-9:
                    break
                pts.append((x, y))
                i += 1
        return np.asarray(pts, float)
    # rotated lattice: generate in rotated frame covering bounding box
    th = np.radians(angle_deg)
    R = np.array([[np.cos(th), -np.sin(th)], [np.sin(th), np.cos(th)]])
    # corners of box in rotated frame
    corners = np.array([[0, 0], [Lx, 0], [0, Ly], [Lx, Ly]], float) @ R  # R^T x
    xmin, ymin = corners.min(axis=0) - margin
    xmax, ymax = corners.max(axis=0) + margin
    ny = int(np.ceil((ymax - ymin) / a)) + 2
    j0 = int(np.floor(ymin / a)) - 1
    pts = []
    for j in range(j0, j0 + ny + 2):
        y = j * a
        off = 0.5 * dx if (j % 2) else 0.0
        i0 = int(np.floor(xmin / dx)) - 2
        i1 = int(np.ceil(xmax / dx)) + 2
        for i in range(i0, i1 + 1):
            x = i * dx + off
            p = R @ np.array([x, y])
            if -1e-9 <= p[0] <= Lx + 1e-9 and -1e-9 <= p[1] <= Ly + 1e-9:
                pts.append((p[0], p[1]))
    return np.asarray(pts, float)


def _segment_intersects(p0, p1, q0, q1, tol=1e-12):
    """Vectorised segment intersection (including collinear overlap/endpoints)."""
    p0 = np.asarray(p0, float)
    p1 = np.asarray(p1, float)
    q0 = np.broadcast_to(np.asarray(q0, float), p0.shape).copy()
    q1 = np.broadcast_to(np.asarray(q1, float), p0.shape).copy()
    shape3 = p0.ndim == 3
    if shape3:
        p0 = p0.reshape(-1, 2); p1 = p1.reshape(-1, 2)
        q0 = q0.reshape(-1, 2); q1 = q1.reshape(-1, 2)

    def cross(a, b):
        return a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]
    r = p1 - p0
    s = q1 - q0
    denom = cross(r, s)
    qp = q0 - p0
    rn = np.maximum(np.linalg.norm(r, axis=1), 1e-30)
    sn = np.maximum(np.linalg.norm(s, axis=1), 1e-30)
    parallel = np.abs(denom) <= tol * rn * sn
    t = cross(qp, s) / np.where(parallel, 1.0, denom)
    u = cross(qp, r) / np.where(parallel, 1.0, denom)
    hit = (~parallel) & (t >= -1e-9) & (t <= 1 + 1e-9) & (u >= -1e-9) & (u <= 1 + 1e-9)
    if np.any(parallel):
        idx = np.nonzero(parallel)[0]
        for k in idx:
            rr = r[k]
            ss = s[k]
            rr2 = float(np.dot(rr, rr))
            ss2 = float(np.dot(ss, ss))
            # collinear? distance of q0[k] from line p0-p1
            v = q0[k] - p0[k]
            col = abs(rr[0] * v[1] - rr[1] * v[0]) <= 1e-9 * max(np.sqrt(rr2), 1e-30) * max(np.linalg.norm(v), 1e-30)
            if not col:
                continue
            # bounding boxes overlap -> segments overlap/touch
            if (max(min(p0[k, 0], p1[k, 0]), min(q0[k, 0], q1[k, 0])) <=
                    min(max(p0[k, 0], p1[k, 0]), max(q0[k, 0], q1[k, 0])) + 1e-9 and
                    max(min(p0[k, 1], p1[k, 1]), min(q0[k, 1], q1[k, 1])) <=
                    min(max(p0[k, 1], p1[k, 1]), max(q0[k, 1], q1[k, 1])) + 1e-9):
                hit[k] = True
    return hit.reshape(-1) if shape3 else hit


def build_strip2(Lx, Ly, dx, delta, thickness=1.0, hole=None, crack=None,
                 angle_deg=0.0, lattice_shift=(0.0, 0.0)):
    """Build triangular-lattice strip.

    hole: {'cx','cy','r'}
    crack: {'p0':(x0,y0), 'p1':(x1,y1)}  arbitrary crack segment (removed bonds crossing it)
    angle_deg: lattice rotation relative to specimen axes (boundary becomes irregular if !=0)
    """
    X = _tri_lattice_in_box(Lx, Ly, dx, angle_deg=angle_deg)
    X = X + np.asarray(lattice_shift, float)
    if hole is not None:
        inside = np.hypot(X[:, 0] - hole["cx"], X[:, 1] - hole["cy"]) < hole["r"]
        X = X[~inside]
    N = len(X)
    # pair search within horizon
    bi_list, bj_list = [], []
    delta2 = (delta * (1.0 + 1e-9)) ** 2
    for i in range(N):
        d2 = np.sum((X[i + 1:] - X[i]) ** 2, axis=1)
        js = np.nonzero(d2 <= delta2)[0] + i + 1
        if len(js):
            bi_list.append(np.full(len(js), i, dtype=np.int64))
            bj_list.append(js.astype(np.int64))
    if bi_list:
        bi = np.concatenate(bi_list)
        bj = np.concatenate(bj_list)
    else:
        bi = np.zeros(0, np.int64)
        bj = np.zeros(0, np.int64)
    if hole is not None and len(bi):
        p0, p1 = X[bi], X[bj]
        c = np.array([hole["cx"], hole["cy"]])
        d = p1 - p0
        den = np.sum(d * d, axis=1)
        t = np.clip(np.sum((c - p0) * d, axis=1) / np.maximum(den, 1e-30), 0, 1)
        closest = p0 + t[:, None] * d
        dist = np.hypot(closest[:, 0] - c[0], closest[:, 1] - c[1])
        keep = dist >= hole["r"] * 0.999
        # also remove particles? particles already removed; remove bonds crossing void
        bi, bj = bi[keep], bj[keep]
    if crack is not None and len(bi):
        p0, p1 = X[bi], X[bj]
        q0 = np.asarray(crack["p0"], float)
        q1 = np.asarray(crack["p1"], float)
        q0v = np.broadcast_to(q0, p0.shape)
        q1v = np.broadcast_to(q1, p0.shape)
        cut = _segment_intersects(p0, p1, q0v, q1v)
        keep = ~cut
        bi, bj = bi[keep], bj[keep]
    cell_area = (np.sqrt(3.0) / 2.0) * dx * dx
    V = np.full(N, cell_area * thickness)
    return {"X": X, "bonds_i": bi, "bonds_j": bj, "V": V, "dx": dx,
            "delta": delta, "thickness": thickness, "Lx": Lx, "Ly": Ly,
            "cell_area": cell_area}


def neighbor_table_for_lattice(dx, delta):
    nbr = _lattice_neighbors(dx, delta)
    L = np.linalg.norm(nbr, axis=1)
    n = nbr / L[:, None]
    return nbr, L, n


def calibration_fracture(dx, delta, E_target, G_c, thickness=1.0, anisotropy=None):
    """Energy-calibrated critical stretch for orientation-averaged crack-normal
    crossing sum: G_c = (V^2 s_c^2 /(4 A_cell)) * (2/pi) * sum_directed c L0^2.
    Returns dict with c, s_c, theory range."""
    cal = calibrate_pmb(dx, delta, E_target)
    c = cal["c"]
    Acell = (np.sqrt(3.0) / 2.0) * dx * dx
    V = Acell * thickness
    _, L, n = neighbor_table_for_lattice(dx, delta)
    cb = np.full(len(L), c)
    if anisotropy is not None:
        proj = np.abs(n @ np.asarray(anisotropy["axis"], float))
        cb = np.where(proj > 0.5, c * anisotropy["k_par"], c * anisotropy["k_perp"])
    S2 = float(np.sum(cb * L * L))
    s_c = float(np.sqrt(2.0 * np.pi * G_c * Acell / (V * V * S2)))
    angles = np.linspace(0.0, np.pi, 360, endpoint=False)
    Gs = []
    for a in angles:
        nn = np.array([np.cos(a), np.sin(a)])
        Gs.append((V * V * s_c * s_c / (4.0 * Acell)) * float(np.sum(cb * L * L * np.abs(n @ nn))))
    return {"c": c, "s_c": s_c, "G_c": G_c, "nu_eff": cal["nu_eff"],
            "A_cell": Acell, "V": V, "S2": S2,
            "G_theory_min": float(min(Gs)), "G_theory_max": float(max(Gs)),
            "G_theory_mean": float(np.mean(Gs)),
            "G_theory_anisotropy": float(max(Gs) / min(Gs)),
            "dx": dx, "delta": delta, "horizon_ratio": delta / dx}


class PDStrip2:
    def __init__(self, mesh, rho, c, s_break, s_yield=None, thickness=1.0,
                 anisotropy=None, bond_scale=1.0, surface_correction=None,
                 unbreakable_mask=None):
        self.X = mesh["X"].copy()
        self.bi = mesh["bonds_i"].copy()
        self.bj = mesh["bonds_j"].copy()
        self.N = len(self.X)
        self.V = mesh["V"].copy()
        self.thickness = thickness
        self.rho = rho
        self.m = rho * self.V
        self.L0 = np.linalg.norm(self.X[self.bj] - self.X[self.bi], axis=1)
        n0 = (self.X[self.bj] - self.X[self.bi]) / np.maximum(self.L0[:, None], 1e-30)
        cb = np.full(len(self.bi), c * bond_scale)
        if anisotropy is not None:
            proj = np.abs(n0 @ np.asarray(anisotropy["axis"], float))
            cb *= np.where(proj > 0.5, anisotropy["k_par"], anisotropy["k_perp"])
        # surface / volume correction: symmetric stiffness factor sqrt(g_i g_j)
        self.g_node = np.ones(self.N)
        if surface_correction is not None:
            if surface_correction.get("mode") == "volume_stiffness":
                # m_i = sum_j L0^2 V_j ; g_i = m_full / m_i
                mi = np.zeros(self.N)
                w = self.L0 * self.L0 * self.V[self.bj]
                np.add.at(mi, self.bi, w)
                np.add.at(mi, self.bj, self.L0 * self.L0 * self.V[self.bi])
                # reference full-neighborhood weighted volume from bulk calibration lattice
                # use max of interior median (robust) or explicit m_full
                m_full = surface_correction.get("m_full", float(np.percentile(mi, 90)))
                g = np.where(mi > 1e-30, m_full / np.maximum(mi, 1e-30), 1.0)
                g = np.clip(g, 0.5, surface_correction.get("g_max", 4.0))
                if surface_correction.get("corrupt_factor") is not None:
                    g = g * surface_correction["corrupt_factor"]
                self.g_node = g
                cb = cb * np.sqrt(g[self.bi] * g[self.bj])
            elif surface_correction.get("mode") == "volume_symmetric":
                # symmetric pair volume correction using corrected V
                Vc = self.V.copy()
                # (not used for now; kept for completeness)
                self.V = Vc
        self.cb = cb
        self.c_unscaled = c
        self.s_break = s_break
        self.s_yield = s_yield
        self.y = self.X.copy()
        self.v = np.zeros_like(self.X)
        self.sp = np.zeros(len(self.bi))
        self.broken = np.zeros(len(self.bi), dtype=bool)
        self.break_step = np.full(len(self.bi), -1, dtype=np.int64)
        self.unbreakable = (np.zeros(len(self.bi), dtype=bool)
                            if unbreakable_mask is None else unbreakable_mask.copy())
        self.E_plast = 0.0
        self.E_frac = 0.0
        self.E_break_bond = np.zeros(len(self.bi))
        self.E_damp = 0.0
        self.W_ext = 0.0
        self.step_count = 0
        self._omega_est = None
        self._update_state()
        self.f_int = self._force_only()
        self.f_ext = np.zeros_like(self.X)

    def estimate_omega_max(self):
        if self._omega_est is not None:
            return self._omega_est
        kb = self.cb * self.V[self.bi] * self.V[self.bj] / self.L0
        ktot = np.zeros(self.N)
        np.add.at(ktot, self.bi, kb)
        np.add.at(ktot, self.bj, kb)
        self._omega_est = float(np.sqrt(np.max(ktot / self.m)))
        return self._omega_est

    def energies(self):
        r = self.y[self.bj] - self.y[self.bi]
        ln = np.linalg.norm(r, axis=1)
        s = (ln - self.L0) / self.L0
        active = ~self.broken
        se = s - self.sp
        U = 0.5 * self.cb * se * se * self.L0 * self.V[self.bi] * self.V[self.bj] * active
        K = 0.5 * np.sum(self.m * np.sum(self.v * self.v, axis=1))
        return float(K), float(np.sum(U)), s

    def _stretch(self):
        r = self.y[self.bj] - self.y[self.bi]
        ln = np.linalg.norm(r, axis=1)
        return r, ln, (ln - self.L0) / self.L0

    def _update_state(self):
        bi, bj = self.bi, self.bj
        r, ln, s = self._stretch()
        active = ~self.broken
        changed = False
        se = s - self.sp
        if self.s_yield is not None:
            pload = active & (se > self.s_yield) & (~self.unbreakable)
            if np.any(pload):
                se_old = se[pload].copy()
                dsp = se_old - self.s_yield
                self.sp[pload] += dsp
                dU = 0.5 * self.cb[pload] * (se_old ** 2 - self.s_yield ** 2) * \
                    self.L0[pload] * self.V[bi[pload]] * self.V[bj[pload]]
                self.E_plast += float(np.sum(dU))
                se = s - self.sp
                changed = True
        bnew = active & (s > self.s_break) & (~self.unbreakable)
        if np.any(bnew):
            U_b = 0.5 * self.cb[bnew] * se[bnew] ** 2 * self.L0[bnew] * \
                self.V[bi[bnew]] * self.V[bj[bnew]]
            self.E_frac += float(np.sum(U_b))
            self.E_break_bond[bnew] += U_b
            self.broken[bnew] = True
            self.break_step[bnew] = self.step_count
            changed = True
        return changed

    def _force_only(self):
        bi, bj = self.bi, self.bj
        r = self.y[bj] - self.y[bi]
        ln = np.linalg.norm(r, axis=1)
        ln_safe = np.maximum(ln, 1e-30)
        s = (ln - self.L0) / self.L0
        active = ~self.broken
        se = s - self.sp
        F = np.where(active, self.cb * se * self.V[bi] * self.V[bj], 0.0)
        nvec = r / ln_safe[:, None]
        fpair = F[:, None] * nvec
        f = np.zeros_like(self.y)
        np.add.at(f, bi, fpair)
        np.add.at(f, bj, -fpair)
        return f

    def step(self, dt, fixed=None, prescribed_v=None, damping=0.0):
        self.step_count += 1
        if fixed is not None and prescribed_v is not None:
            v_old = self.v[fixed]
            v_new = prescribed_v[fixed]
            self.W_ext += 0.5 * float(np.sum(self.m[fixed, None] * (v_new * v_new - v_old * v_old)))
            self.v[fixed] = v_new
        if self._update_state():
            self.f_int = self._force_only()
        f_tot_old = self.f_int + self.f_ext
        a = f_tot_old / self.m[:, None]
        self.v += 0.5 * dt * a
        if fixed is not None:
            self.v[fixed] = 0.0 if prescribed_v is None else prescribed_v[fixed]
        if damping > 0.0:
            free = ~fixed if fixed is not None else np.ones(self.N, dtype=bool)
            v_before = self.v[free].copy()
            self.v[free] *= (1.0 - damping)
            self.E_damp += 0.5 * float(np.sum(self.m[free, None] * (v_before * v_before - self.v[free] * self.v[free])))
        dy = self.v * dt
        self.y += dy
        f_old = self.f_int
        f_new = self._force_only()
        if fixed is not None:
            self.W_ext += float(np.sum((-0.5 * (f_old + f_new))[fixed] * dy[fixed]))
        # external (traction) work with constant f_ext over the step
        if np.any(self.f_ext):
            self.W_ext += float(np.sum(self.f_ext * dy))
        self.f_int = f_new
        f_tot_new = f_new + self.f_ext
        self.v += 0.5 * dt * (f_tot_new / self.m[:, None])
        if fixed is not None:
            self.v[fixed] = 0.0 if prescribed_v is None else prescribed_v[fixed]
        return self

    def virial_stress(self):
        """Per-particle virial stress tensor (xx, yy, xy), tension positive."""
        bi, bj = self.bi, self.bj
        r = self.y[bj] - self.y[bi]
        ln = np.linalg.norm(r, axis=1)
        s = (ln - self.L0) / self.L0
        active = ~self.broken
        F = np.where(active, self.cb * (s - self.sp) * self.V[bi] * self.V[bj], 0.0)
        nvec = r / np.maximum(ln, 1e-30)[:, None]
        fpair = F[:, None] * nvec  # force on i
        xi = self.X[bj] - self.X[bi]
        # sigma_i = (1/(2V_i)) sum_j f_ij (x) xi_j ; f on i from j = +fpair towards j
        prof = fpair[:, :, None] * xi[:, None, :]  # (M,2,2)
        sig = np.zeros((self.N, 2, 2))
        np.add.at(sig, bi, prof)
        # on j force is -fpair, xi for j = X_i - X_j = -xi -> product same: (-fpair) (x) (-xi)= prof
        np.add.at(sig, bj, prof)
        sig /= (2.0 * self.V[:, None, None])
        return np.stack([sig[:, 0, 0], sig[:, 1, 1], sig[:, 0, 1]], axis=1)

    def bond_energy_total(self):
        r = self.y[self.bj] - self.y[self.bi]
        ln = np.linalg.norm(r, axis=1)
        s = (ln - self.L0) / self.L0
        active = ~self.broken
        se = s - self.sp
        return 0.5 * self.cb * se * se * self.L0 * self.V[self.bi] * self.V[self.bj] * active


def connected_components(sim):
    """Connected components of particles via intact bonds (removed bonds absent)."""
    from collections import deque
    adj = [[] for _ in range(sim.N)]
    active = ~sim.broken
    for i, j in zip(sim.bi[active], sim.bj[active]):
        adj[int(i)].append(int(j)); adj[int(j)].append(int(i))
    comp = np.full(sim.N, -1, dtype=np.int64)
    cid = 0
    for s in range(sim.N):
        if comp[s] >= 0:
            continue
        comp[s] = cid
        q = deque([s])
        while q:
            u = q.popleft()
            for v in adj[u]:
                if comp[v] < 0:
                    comp[v] = cid; q.append(v)
        cid += 1
    return comp


def left_right_disconnected(sim, left, right):
    comp = connected_components(sim)
    return len(set(comp[left].tolist()) & set(comp[right].tolist())) == 0


def run_traction2(mesh, rho, c, s_break, sigma_max=150e6, sigma_rate=2e8,
                  dt_factor=0.05, time_max=2.5e-3, max_steps=120000, log_every=100,
                  notch_tip_y=None, surface_correction=None, anisotropy=None,
                  thickness=1.0, strain_stop=0.035, a_nominal=None,
                  stop_on_through_crack=True):
    """Symmetric uniform traction with predeclared topology stop / strain cap.

    A_nominal uses SPEC nominal ligament ((mesh['Ly']-notch_tip_y)*thickness)
    or explicit a_nominal; actual lattice geometry is reported separately.
    """
    X = mesh["X"]
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx_dom = x1 - x0
    Ly_dom = y1 - y0
    sim = PDStrip2(mesh, rho, c, s_break, s_yield=None, thickness=thickness,
                   anisotropy=anisotropy, surface_correction=surface_correction)
    omega = sim.estimate_omega_max()
    dt = dt_factor / omega
    bw = 0.6 * mesh["dx"]
    left = X[:, 0] <= x0 + bw
    right = X[:, 0] >= x1 - bw
    Ly_eff = float(y1 - y0)
    nL, nR = int(left.sum()), int(right.sum())
    if nL == 0 or nR == 0:
        raise ValueError("empty boundary side")
    x0_mean = float(np.mean(X[left, 0])); x1_mean = float(np.mean(X[right, 0]))
    L_eff = x1_mean - x0_mean
    if a_nominal is not None:
        A_nom = float(a_nominal)
    elif notch_tip_y is not None:
        # SPEC nominal ligament: bottom-to-tip (nominal Ly - y_tip), NOT top-to-tip
        A_nom = max(float(mesh.get("Ly", Ly_dom)) - float(notch_tip_y), 1e-12) * thickness
    else:
        A_nom = max(float(mesh.get("Ly", Ly_dom)), 1e-12) * thickness
    K0, U0, _ = sim.energies()
    hist = []
    n = 0
    first_break = None
    through_step = None
    through_reached = False
    stop_reason = "max_steps"
    max_strain_seen = 0.0
    last_broken_count = 0
    t_end = min(time_max, max_steps * dt)
    while n < max_steps:
        t = n * dt
        frac = min(1.0, t / max(time_max * 0.25, 1e-12))
        sig = sigma_max * frac
        f_mag_now = sig * Ly_eff * thickness
        sim.f_ext[:] = 0.0
        sim.f_ext[left, 0] -= f_mag_now / nL
        sim.f_ext[right, 0] += f_mag_now / nR
        sim.step(dt, fixed=None, prescribed_v=None)
        n += 1
        if first_break is None and np.any(sim.broken):
            first_break = int(np.min(sim.break_step[sim.break_step >= 0]))
        elong = float(np.mean(sim.y[right, 0]) - np.mean(sim.y[left, 0]))
        strain_now = (elong - (x1_mean - x0_mean)) / L_eff
        if strain_now > max_strain_seen:
            max_strain_seen = float(strain_now)
        bc = int(np.sum(sim.broken))
        if stop_on_through_crack and bc > last_broken_count:
            last_broken_count = bc
            if left_right_disconnected(sim, left, right):
                through_reached = True
                through_step = n
                stop_reason = "through_crack"
        if n % log_every == 0:
            K, U, _ = sim.energies()
            hist.append({"step": n, "t": n * dt, "sigma_applied": sig,
                         "strain": strain_now, "K": K, "U": U, "Ep": sim.E_plast,
                         "Ef": sim.E_frac, "W": sim.W_ext, "broken": bc})
        if through_reached:
            break
        if strain_stop is not None and strain_now >= strain_stop:
            stop_reason = "strain_limit"
            break
        if t >= t_end:
            stop_reason = "time_limit"
            break
    K, U, _ = sim.energies()
    broken_idx = np.nonzero(sim.broken)[0]
    mids = 0.5 * (X[sim.bi[broken_idx]] + X[sim.bj[broken_idx]]) if len(broken_idx) else np.zeros((0, 2))
    comp = connected_components(sim)
    E_frac_total = float(sim.E_frac)
    if len(broken_idx):
        cut_mask = sim.broken & (comp[sim.bi] != comp[sim.bj])
        E_frac_cut = float(np.sum(sim.E_break_bond[cut_mask]))
    else:
        E_frac_cut = 0.0
    E_frac_second = float(E_frac_total - E_frac_cut)
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_plast - E_frac_total - sim.E_damp
    E0_scale = max(abs(K0) + abs(U0), 1e-12)
    drift_denom = max(abs(sim.W_ext), E0_scale)
    res = {"dx": mesh["dx"], "delta": mesh["delta"], "dt": dt, "steps": n,
           "N": sim.N, "bonds": int(len(sim.bi)), "broken": int(len(broken_idx)),
           "first_break_step": first_break,
           "through_crack_reached": bool(through_reached),
           "through_crack_step": through_step, "stop_reason": stop_reason,
           "strain_stop_limit": strain_stop, "strain_at_stop": float(max_strain_seen),
           "K": K, "U": U, "K0": K0, "U0": U0, "E_plast": sim.E_plast,
           "E_frac": E_frac_total, "E_frac_total": E_frac_total,
           "E_frac_cut": E_frac_cut, "E_frac_secondary": E_frac_second,
           "W_ext": sim.W_ext, "drift": drift,
           "drift_rel": drift / drift_denom,
           "drift_abs": abs(drift),
           "peak_applied_sigma_Pa": sigma_max,
           "max_strain": max_strain_seen,
           "G_f_total_J_m2": (E_frac_total / A_nom) if len(broken_idx) else 0.0,
           "G_f_cut_J_m2": (E_frac_cut / A_nom) if len(broken_idx) else 0.0,
           "G_f_nominal_J_m2": (E_frac_cut / A_nom) if len(broken_idx) else 0.0,
           "A_nominal_m2": A_nom, "A_nominal_source": "SPEC_nominal_Ly_minus_tip",
           "ligament_m": A_nom / thickness,
           "actual_geometry": {"xmin": float(x0), "xmax": float(x1),
                               "ymin": float(y0), "ymax": float(y1),
                               "height_actual": Ly_dom,
                               "Lx_nominal": float(mesh.get("Lx", Lx_dom)),
                               "Ly_nominal": float(mesh.get("Ly", Ly_dom))},
           "broken_midpoints": mids, "history": hist,
           "momentum_final": (sim.m[:, None] * sim.v).sum(axis=0).tolist()}
    return res, sim


def run_affine2(mesh, rho, c, s_break, v_load=8.0, dt_factor=0.05, strain_max=0.035,
                max_steps=120000, log_every=100, notch_tip_y=None,
                surface_correction=None, anisotropy=None, thickness=1.0, nu_poisson=1.0 / 3.0):
    """Displacement-controlled tension with affine (uniaxial-stress-compatible)
    boundary velocity on left/right staggered edge layers:
      vx = v_load*(x-x_center)/Lx ; vy = -nu*v_load*(y-y_center)/Lx on grips.
    Top/bottom free; stable post-peak; no clamped-free corner mismatch."""
    X = mesh["X"]
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx = x1 - x0
    Ly = y1 - y0
    xc, yc = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    sim = PDStrip2(mesh, rho, c, s_break, y=None, s_yield=None, thickness=thickness,
                   anisotropy=anisotropy, surface_correction=surface_correction) if False else \
        PDStrip2(mesh, rho, c, s_break, s_yield=None, thickness=thickness,
                 anisotropy=anisotropy, surface_correction=surface_correction)
    omega = sim.estimate_omega_max()
    dt = dt_factor / omega
    bw = 0.6 * mesh["dx"]
    left = X[:, 0] <= x0 + bw
    right = X[:, 0] >= x1 - bw
    grips = left | right
    prescribed = np.zeros_like(sim.X)
    prescribed[grips, 0] = -0.5 * v_load * np.sign(xc - X[grips, 0])
    # exact affine x profile: v_x = v_load*(x-xc)/Lx (gives +/- v/2 at faces)
    prescribed[grips, 0] = v_load * (X[grips, 0] - xc) / Lx * (Lx / (x1 - x0)) if False else \
        v_load * (X[grips, 0] - xc) / Lx
    # note: relative face speed = v_load*(x1-x0)/Lx = v_load
    prescribed[grips, 1] = -nu_poisson * v_load * (X[grips, 1] - yc) / Lx
    sim.v[grips] = prescribed[grips]
    K0, U0, _ = sim.energies()
    area = Ly * thickness
    target_disp = strain_max * Lx
    hist = []
    n = 0
    first_break_step = None
    peak_force = 0.0
    while n < max_steps:
        sim.step(dt, fixed=grips, prescribed_v=prescribed)
        n += 1
        disp = float(np.mean(sim.y[right, 0] - X[right, 0]) - np.mean(sim.y[left, 0] - X[left, 0]))
        if first_break_step is None and np.any(sim.broken):
            first_break_step = int(np.min(sim.break_step[sim.break_step >= 0]))
        # reaction = external actuator force = -sum f_int on grips; compute x reaction
        react_x = float(-np.sum(sim.f_int[right, 0]) + np.sum(sim.f_int[left, 0]))
        peak_force = max(peak_force, react_x)
        if n % log_every == 0 or disp >= target_disp:
            K, U, _ = sim.energies()
            hist.append({"step": n, "t": n * dt, "strain": disp / Lx,
                         "K": K, "U": U, "Ep": sim.E_plast, "Ef": sim.E_frac,
                         "W": sim.W_ext, "force": react_x, "stress": react_x / area,
                         "broken": int(np.sum(sim.broken))})
        if disp >= target_disp:
            break
    K, U, _ = sim.energies()
    broken_idx = np.nonzero(sim.broken)[0]
    mids = 0.5 * (X[sim.bi[broken_idx]] + X[sim.bj[broken_idx]]) if len(broken_idx) else np.zeros((0, 2))
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_plast - sim.E_frac - sim.E_damp
    ligament = (y1 - y0 - (notch_tip_y - y0)) if notch_tip_y is not None else Ly
    A_nom = max(ligament, 1e-12) * thickness
    res = {"dx": mesh["dx"], "delta": mesh["delta"], "dt": dt, "steps": n,
           "N": sim.N, "bonds": int(len(sim.bi)), "broken": int(len(broken_idx)),
           "first_break_step": first_break_step, "K": K, "U": U, "K0": K0, "U0": U0,
           "E_plast": sim.E_plast, "E_frac": sim.E_frac, "E_damp": sim.E_damp,
           "W_ext": sim.W_ext, "drift": drift,
           "drift_rel": drift / max(abs(sim.W_ext), 1e-12),
           "peak_force_N": peak_force, "peak_stress_Pa": peak_force / area,
           "max_strain": max([h["strain"] for h in hist], default=0.0),
           "G_f_nominal_J_m2": sim.E_frac / A_nom if len(broken_idx) else 0.0,
           "A_nominal_m2": A_nom, "ligament_m": ligament,
           "broken_midpoints": mids, "history": hist,
           "momentum_final": (sim.m[:, None] * sim.v).sum(axis=0).tolist()}
    return res, sim


def run_tension2(mesh, rho, c, s_break, s_yield=None, v_load=8.0, dt_factor=0.05,
                 strain_max=0.035, max_steps=120000, log_every=100,
                 loading="displacement", notch_tip_y=None, surface_correction=None,
                 anisotropy=None, unbreakable_mask=None, thickness=1.0,
                 stop_on_crack=False, initial_velocity_mode=False):
    """Dynamic tension test. Returns summary dict + sim object.

    loading='displacement': left column fixed, right column prescribed v_load.
    initial_velocity_mode=True: free plate, symmetric initial vx = v_load*(x-xc)/L.
    """
    X = mesh["X"]
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx_dom = x1 - x0
    Ly_dom = y1 - y0
    sim = PDStrip2(mesh, rho, c, s_break, s_yield=s_yield, thickness=thickness,
                   anisotropy=anisotropy, surface_correction=surface_correction,
                   unbreakable_mask=unbreakable_mask)
    omega = sim.estimate_omega_max()
    dt = dt_factor / omega
    # include staggered triangular-lattice edge rows (within 0.6 dx of the face)
    # so boundary loading is not applied to only every other row.
    bw = 0.6 * mesh["dx"]
    left = X[:, 0] <= x0 + bw
    right = X[:, 0] >= x1 - bw
    if initial_velocity_mode:
        xc = 0.5 * (x0 + x1)
        sim.v[:, 0] = v_load * (X[:, 0] - xc) / (0.5 * Lx_dom)
        fixed = np.zeros(sim.N, dtype=bool)
        prescribed = np.zeros_like(sim.X)
    else:
        fixed = left | right
        prescribed = np.zeros_like(sim.X)
        prescribed[right, 0] = v_load
        sim.v[right, 0] = v_load
        sim.v[left] = 0.0
    K0, U0, _ = sim.energies()
    area = Ly_dom * thickness
    hist = []
    target_disp = strain_max * Lx_dom
    n = 0
    peak_force = 0.0
    first_break_step = None
    while n < max_steps:
        if initial_velocity_mode:
            # measure elongation from extreme particles mean relative to initial
            strain_now = (float(np.mean(sim.v[right, 0])) * n * dt) if False else None
        sim.step(dt, fixed=fixed if not initial_velocity_mode else None,
                 prescribed_v=prescribed if not initial_velocity_mode else None)
        n += 1
        if not initial_velocity_mode:
            disp = float(np.mean(sim.y[right, 0] - X[right, 0]))
            if disp >= target_disp:
                break
        else:
            # stop when total elongation of boundary-following extremes reaches target
            disp = float(np.max(sim.y[:, 0]) - np.max(X[:, 0])) - float(np.min(sim.y[:, 0]) - np.min(X[:, 0]))
            if disp >= target_disp:
                break
        if first_break_step is None and np.any(sim.broken):
            first_break_step = int(np.min(sim.break_step[sim.break_step >= 0]))
        if n % log_every == 0:
            K, U, _ = sim.energies()
            if initial_velocity_mode:
                disp = float(np.max(sim.y[:, 0]) - np.max(X[:, 0])) - float(np.min(sim.y[:, 0]) - np.min(X[:, 0]))
                force = float(K + U)  # not a boundary reaction; store energy proxy
                stress = 0.0
            else:
                disp = float(np.mean(sim.y[right, 0] - X[right, 0]))
                force = float(-np.sum(sim.f_int[right, 0]))
                stress = force / area
                peak_force = max(peak_force, force)
            hist.append({"step": n, "t": n * dt, "strain": disp / Lx_dom,
                         "K": K, "U": U, "Ep": sim.E_plast, "Ef": sim.E_frac,
                         "Ed": sim.E_damp, "W": sim.W_ext, "force": force,
                         "stress": stress, "broken": int(np.sum(sim.broken))})
    K, U, _ = sim.energies()
    broken_idx = np.nonzero(sim.broken)[0]
    broken_count = int(len(broken_idx))
    # final midpoints of broken bonds
    mids = 0.5 * (X[sim.bi[broken_idx]] + X[sim.bj[broken_idx]]) if broken_count else np.zeros((0, 2))
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_plast - sim.E_frac - sim.E_damp
    # nominal ligament: from notch tip y (if given) else bottom/top span; height from notch tip to bottom
    if notch_tip_y is not None:
        ligament = max(float(mesh.get("Ly", Ly_dom)) - float(notch_tip_y), 1e-12)
    else:
        ligament = float(mesh.get("Ly", Ly_dom))
    A_nom = ligament * thickness
    Gf_nom = sim.E_frac / A_nom if broken_count else 0.0
    E0_scale = max(abs(K0) + abs(U0), 1e-12)
    drift_denom = max(abs(sim.W_ext), E0_scale)
    max_strain_hist = max([h["strain"] for h in hist], default=0.0)
    res = {"dx": mesh["dx"], "delta": mesh["delta"], "dt": dt, "steps": n,
           "N": sim.N, "bonds": int(len(sim.bi)), "broken": broken_count,
           "first_break_step": first_break_step, "K": K, "U": U, "K0": K0, "U0": U0,
           "E_plast": sim.E_plast, "E_frac": sim.E_frac, "E_damp": sim.E_damp,
           "W_ext": sim.W_ext, "drift": drift, "drift_abs": abs(drift),
           "E0_scale": E0_scale, "drift_rel": drift / drift_denom,
           "peak_force_N": peak_force, "peak_stress_Pa": peak_force / area,
           "max_strain": max_strain_hist,
           "threshold_reached": bool(broken_count > 0),
           "G_f_nominal_J_m2": Gf_nom, "A_nominal_m2": A_nom,
           "ligament_m": ligament, "broken_midpoints": mids,
           "history": hist, "wall_energy_balance": abs(drift) / drift_denom}
    return res, sim


# ---------------------------------------------------------------------------
# Static linear PD (bond-based) and state-based (2D plane stress) solvers
# ---------------------------------------------------------------------------

def _cg_dirichlet(apply_free, b_free, n_free, tol=1e-8, max_iter=3000, x0=None):
    x = np.zeros(n_free) if x0 is None else x0.copy()
    r = b_free - apply_free(x)
    p = r.copy()
    rs = float(np.dot(r, r))
    bnorm = float(np.linalg.norm(b_free))
    if bnorm < 1e-30:
        return x, 0, 0.0
    it = 0
    for it in range(1, max_iter + 1):
        Ap = apply_free(p)
        denom = float(np.dot(p, Ap))
        if denom <= 1e-300:
            break
        alpha = rs / denom
        x += alpha * p
        r -= alpha * Ap
        rs_new = float(np.dot(r, r))
        if np.sqrt(rs_new) <= tol * bnorm:
            break
        p = r + (rs_new / max(rs, 1e-300)) * p
        rs = rs_new
    return x, it, float(np.sqrt(rs_new) / max(bnorm, 1e-30))


def bond_force_linear(X, bi, bj, kb_tensor, u, ndof):
    """Linearised bond-based PD internal force F_int = K u (vector 2N).
    kb_tensor: (M,2,2) stiffness tensor k * n n^T."""
    du = u[bj] - u[bi]  # (M,2)
    fpair = np.einsum("mij,mj->mi", kb_tensor, du)
    f = np.zeros(ndof)
    np.add.at(f, (2 * bi), fpair[:, 0])
    np.add.at(f, (2 * bi + 1), fpair[:, 1])
    np.add.at(f, (2 * bj), -fpair[:, 0])
    np.add.at(f, (2 * bj + 1), -fpair[:, 1])
    return f


def bond_stiffness_tensor(mesh, c, surface_correction=None, anisotropy=None):
    X = mesh["X"]
    bi, bj = mesh["bonds_i"], mesh["bonds_j"]
    V = mesh["V"]
    L0 = np.linalg.norm(X[bj] - X[bi], axis=1)
    n = (X[bj] - X[bi]) / L0[:, None]
    cb = np.full(len(bi), c)
    if anisotropy is not None:
        proj = np.abs(n @ np.asarray(anisotropy["axis"], float))
        cb *= np.where(proj > 0.5, anisotropy["k_par"], anisotropy["k_perp"])
    if surface_correction is not None and surface_correction.get("mode") == "volume_stiffness":
        mi = np.zeros(len(X))
        w = L0 * L0 * V[bj]
        np.add.at(mi, bi, w)
        np.add.at(mi, bj, L0 * L0 * V[bi])
        m_full = surface_correction.get("m_full", float(np.percentile(mi, 90)))
        g = np.where(mi > 1e-30, m_full / np.maximum(mi, 1e-30), 1.0)
        g = np.clip(g, 0.5, surface_correction.get("g_max", 4.0))
        if surface_correction.get("corrupt_factor") is not None:
            g = g * surface_correction["corrupt_factor"]
        cb = cb * np.sqrt(g[bi] * g[bj])
    k = cb * V[bi] * V[bj] / L0
    Kten = k[:, None, None] * n[:, :, None] * n[:, None, :]
    return Kten


def solve_bond_based_linear(mesh, c, fixed_dofs_vals, surface_correction=None,
                            anisotropy=None, tol=1e-8, max_iter=4000):
    X = mesh["X"]
    N = len(X)
    ndof = 2 * N
    Kten = bond_stiffness_tensor(mesh, c, surface_correction, anisotropy)
    bi, bj = mesh["bonds_i"], mesh["bonds_j"]

    def Kmat_vec(u_flat):
        # physical internal force = -K u ; stiffness operator = +K u
        du = u_flat.reshape(-1, 2)
        return -bond_force_linear(X, bi, bj, Kten, du, ndof)

    fixed = np.zeros(ndof, dtype=bool)
    u = np.zeros(ndof)
    for d, val in fixed_dofs_vals.items():
        fixed[int(d)] = True
        u[int(d)] = float(val)
    free = ~fixed
    f_fixed = Kmat_vec(u)
    b_free = -f_fixed[free]

    def apply_free(x):
        uf = np.zeros(ndof)
        uf[free] = x
        return Kmat_vec(uf)[free]

    x, iters, relres = _cg_dirichlet(apply_free, b_free, int(np.sum(free)), tol=tol, max_iter=max_iter)
    u[free] = x
    return {"u": u.reshape(-1, 2), "iters": iters, "relres": relres,
            "free_dofs": int(np.sum(free))}


def state_based_force(u, X, bi, bj, V, K2, mu, w_mode="L2"):
    """Linear state-based 2D plane-stress PD force F = K u.

    Energy density at particle i:
      theta_i = (2/m_i) sum_j w_ij s_ij V_j
      W_i = 0.5 K2 theta_i^2 + 4 mu (1/m_i) sum_j w_ij e_ij^2 V_j
      e_ij = s_ij - 0.25(theta_i+theta_j)
    with s_ij = n_ij . (u_j - u_i) / L0_ij.
    """
    N = len(X)
    L0 = np.linalg.norm(X[bj] - X[bi], axis=1)
    nvec = (X[bj] - X[bi]) / L0[:, None]
    w = L0 * L0 if w_mode == "L2" else np.ones_like(L0)
    mi = np.zeros(N)
    np.add.at(mi, bi, w * V[bj])
    np.add.at(mi, bj, w * V[bi])
    mi = np.maximum(mi, 1e-30)
    du = u[bj] - u[bi]
    s = np.sum(nvec * du, axis=1) / L0
    # theta_i = 2/m_i sum_j w s V_j
    theta = np.zeros(N)
    np.add.at(theta, bi, 2.0 * w * s * V[bj] / mi[bi])
    np.add.at(theta, bj, 2.0 * w * s * V[bi] / mi[bj])
    A_ij = 2.0 * w * V[bj] / mi[bi]
    A_ji = 2.0 * w * V[bi] / mi[bj]
    B_ij = V[bi] * 4.0 * mu * w * V[bj] / mi[bi]
    B_ji = V[bj] * 4.0 * mu * w * V[bi] / mi[bj]
    Cij = B_ij + B_ji
    e = s - 0.25 * (theta[bi] + theta[bj])
    # R_i = dU/dtheta_i = V_i K2 theta_i - 0.5 sum_j Cij eij
    R = V * K2 * theta
    np.add.at(R, bi, -0.5 * Cij * e)
    np.add.at(R, bj, -0.5 * Cij * e)
    P = 2.0 * Cij * e + R[bi] * A_ij + R[bj] * A_ji
    G = nvec / L0[:, None]
    fpair = P[:, None] * G  # force on i (tension positive toward j)
    f = np.zeros(2 * N)
    np.add.at(f, 2 * bi, fpair[:, 0])
    np.add.at(f, 2 * bi + 1, fpair[:, 1])
    np.add.at(f, 2 * bj, -fpair[:, 0])
    np.add.at(f, 2 * bj + 1, -fpair[:, 1])
    return f


def solve_state_based_linear(mesh, E, nu, fixed_dofs_vals, tol=1e-8, max_iter=4000):
    X = mesh["X"]
    bi, bj = mesh["bonds_i"], mesh["bonds_j"]
    V = mesh["V"]
    N = len(X)
    ndof = 2 * N
    K2 = E / (2.0 * (1.0 - nu))
    mu = E / (2.0 * (1.0 + nu))
    fixed = np.zeros(ndof, dtype=bool)
    u = np.zeros(ndof)
    for d, val in fixed_dofs_vals.items():
        fixed[int(d)] = True
        u[int(d)] = float(val)
    free = ~fixed
    f_fixed = -state_based_force(u.reshape(-1, 2), X, bi, bj, V, K2, mu).reshape(-1, 2).ravel()
    b_free = -f_fixed[free]

    def apply_free(x):
        uf = np.zeros(ndof)
        uf[free] = x
        return -state_based_force(uf.reshape(-1, 2), X, bi, bj, V, K2, mu).reshape(-1, 2).ravel()[free]

    x, iters, relres = _cg_dirichlet(apply_free, b_free, int(np.sum(free)), tol=tol, max_iter=max_iter)
    u[free] = x
    return {"u": u.reshape(-1, 2), "iters": iters, "relres": relres,
            "free_dofs": int(np.sum(free))}


def local_gradient(X, bi, bj, u):
    """Weighted least-squares displacement gradient G[n] (2x2, G[a,b]=du_a/dx_b)."""
    N = len(X)
    A = np.zeros((N, 2, 2))
    B = np.zeros((N, 2, 2))
    dX = X[bj] - X[bi]
    du = u[bj] - u[bi]
    outer_xx = dX[:, :, None] * dX[:, None, :]
    outer_du = dX[:, :, None] * du[:, None, :]
    np.add.at(A, bi, outer_xx)
    np.add.at(A, bj, outer_xx)
    np.add.at(B, bi, outer_du)
    np.add.at(B, bj, outer_du)
    Ainv = np.linalg.inv(A + 1e-12 * np.eye(2)[None, :, :])
    GT = np.einsum("nij,njk->nik", Ainv, B)
    return np.transpose(GT, (0, 2, 1))


def build_ghost_extension(mesh, c, ghost_layers=1, anisotropy=None):
    """Ghost particles outside the real rectangular boundary within horizon.
    Returns combined arrays for static ghost solver (real first, then ghosts)."""
    from scipy.spatial import cKDTree
    Xr = mesh["X"]
    dx, delta, V = mesh["dx"], mesh["delta"], mesh["V"]
    x0, x1 = Xr[:, 0].min(), Xr[:, 0].max()
    y0, y1 = Xr[:, 1].min(), Xr[:, 1].max()
    a = dx * np.sqrt(3.0) / 2.0
    margin = delta * 1.05
    jmin = int(np.floor((y0 - margin) / a)) - 1
    jmax = int(np.ceil((y1 + margin) / a)) + 1
    imin = int(np.floor((x0 - margin) / dx)) - 1
    imax = int(np.ceil((x1 + margin) / dx)) + 1
    pts = []
    for j in range(jmin, jmax + 1):
        y = j * a
        off = 0.5 * dx if (j % 2) else 0.0
        for i in range(imin, imax + 1):
            x = i * dx + off
            if x < x0 - margin or x > x1 + margin or y < y0 - margin or y > y1 + margin:
                continue
            inside = (x >= x0 - 1e-9) and (x <= x1 + 1e-9) and (y >= y0 - 1e-9) and (y <= y1 + 1e-9)
            if inside:
                continue
            pts.append((x, y))
    Xg = np.asarray(pts, float) if pts else np.zeros((0, 2))
    if len(Xg):
        tree = cKDTree(Xr)
        dist, _ = tree.query(Xg)
        Xg = Xg[dist <= delta * 1.0001]
    Nr = len(Xr)
    Ng = len(Xg)
    if Ng == 0:
        return None
    Xall = np.vstack([Xr, Xg] if Ng else [Xr])
    # real-real bonds
    bi_rr = mesh["bonds_i"].copy(); bj_rr = mesh["bonds_j"].copy()
    # real-ghost bonds within delta
    bi_rg, bj_rg = [], []
    tree_r = cKDTree(Xr)
    for g in range(Ng):
        idx = tree_r.query_ball_point(Xg[g], delta * 1.0001)
        for i in idx:
            bi_rg.append(int(i)); bj_rg.append(Nr + g)
    bi_rg = np.asarray(bi_rg, np.int64); bj_rg = np.asarray(bj_rg, np.int64)
    # stiffness tensors using same c, V for both real and ghosts (cell volume)
    def kten_for(bi, bj):
        dX = Xall[bj] - Xall[bi]
        L = np.linalg.norm(dX, axis=1)
        n = dX / L[:, None]
        cb = np.full(len(bi), c)
        if anisotropy is not None:
            proj = np.abs(n @ np.asarray(anisotropy["axis"], float))
            cb *= np.where(proj > 0.5, anisotropy["k_par"], anisotropy["k_perp"])
        Vg = V[0]
        k = cb * Vg * Vg / L
        return k[:, None, None] * n[:, :, None] * n[:, None, :]
    K_rr = kten_for(bi_rr, bj_rr)
    K_rg = kten_for(bi_rg, bj_rg)
    # nearest real particle for each ghost (for affine extrapolation)
    tree = cKDTree(Xr)
    _, nearest = tree.query(Xg)
    return {"X": Xall, "Nr": Nr, "Ng": Ng, "bi_rr": bi_rr, "bj_rr": bj_rr,
            "bi_rg": bi_rg, "bj_rg": bj_rg, "K_rr": K_rr, "K_rg": K_rg,
            "nearest": nearest, "V": V}


def solve_ghost_static(mesh, c, fixed_dofs_vals, n_iter=10, tol=1e-8,
                       ghost_layers=1, anisotropy=None):
    """Bond-based linear static solver with an affine-extrapolated ghost layer.
    Ghost displacements are tied to the local real displacement gradient
    (estimate from real neighbors); fixed-point iteration outside the real
    equilibrium solve. Ghost bonds do not break (fictitious exterior material)."""
    ext = build_ghost_extension(mesh, c, ghost_layers=ghost_layers, anisotropy=anisotropy)
    if ext is None:
        res = solve_bond_based_linear(mesh, c, fixed_dofs_vals, anisotropy=anisotropy)
        return {**res, "ghost_count": 0, "iterations_fixedpoint": 0, "ghost_u": np.zeros((0, 2))}
    Xr = mesh["X"]
    Nr = ext["Nr"]
    Ng = ext["Ng"]
    Xg = ext["X"][Nr:]
    bi_rr, bj_rr, K_rr = ext["bi_rr"], ext["bj_rr"], ext["K_rr"]
    bi_rg, bj_rg, K_rg = ext["bi_rg"], ext["bj_rg"], ext["K_rg"]
    V = ext["V"]
    nearest = ext["nearest"]
    ndof_r = 2 * Nr
    # real-real stiffness operator plus diagonal ghost stiffness on real particles
    Kg_diag = np.zeros((Nr, 2, 2))
    np.add.at(Kg_diag, bi_rg, K_rg)
    # fixed boundary values on real dofs
    fixed = np.zeros(ndof_r, dtype=bool)
    u_bc = np.zeros(ndof_r)
    for d, val in fixed_dofs_vals.items():
        fixed[int(d)] = True
        u_bc[int(d)] = float(val)
    free = ~fixed

    def A_matvec(u_flat, u_ghost=None):
        """Matrix K u with K = K_rr + diag(Kg_diag) plus RHS ghost term handled
        separately; returns K_total u (physical force = -K_total u + Kg u_g)."""
        du = u_flat.reshape(-1, 2)
        # K_rr u = -physical force from real-real bonds
        f_env = np.zeros(ndof_r)
        # reuse bond_force_linear but it expects arrays sized Nr
        frr = bond_force_linear(Xr, bi_rr, bj_rr, K_rr, du, ndof_r)
        out = -frr
        # + ghost diagonal stiffness * u_real
        out += np.einsum("nij,nj->ni", Kg_diag, du).ravel()
        return out

    # initial ghost displacement: affine extrapolation from zero? start with
    # gradient of initial prescribed boundary displacement only (u_bc)
    u_real = u_bc.reshape(-1, 2).copy()
    u_ghost = np.zeros((Ng, 2))
    it_fp = 0
    for it_fp in range(1, n_iter + 1):
        # estimate real displacement gradient from current real u
        G = local_gradient(Xr, bi_rr, bj_rr, u_real)
        p = nearest
        # u_g = u_p + G_p (X_g - X_p)
        u_ghost_new = u_real[p] + np.einsum("nij,nj->ni", G[p], Xg - Xr[p])
        change = float(np.max(np.abs(u_ghost_new - u_ghost))) if Ng else 0.0
        u_ghost = u_ghost_new
        # solve real equilibrium: K_total u = b, on free dofs
        # ghost RHS contribution to real forces: physical force from ghost bonds
        # on real i = sum K_rg (u_g - u_i) = (Kg_ug)_i - Kg_diag u_i
        # equation K_rr u + Kg_diag u = Kg_ug  (+ fixed BC contributions)
        # physical F = -K_rr u + Kg_ug - Kg_diag u = 0 -> (K_rr+Kg_diag) u = Kg_ug
        kg_ug = np.zeros((Nr, 2))
        np.add.at(kg_ug, bi_rg, np.einsum("mij,mj->mi", K_rg, u_ghost[bj_rg - Nr]))
        b_full = kg_ug.ravel()
        # subtract contribution of fixed u_bc via A_matvec(full u_bc)
        b_free = (b_full - A_matvec(u_bc.ravel()))[free]

        def apply_free(x):
            uf = np.zeros(ndof_r)
            uf[free] = x
            return A_matvec(uf)[free]

        x, iters, relres = _cg_dirichlet(apply_free, b_free, int(np.sum(free)),
                                         tol=tol, max_iter=4000)
        u_real = u_bc.reshape(-1, 2).copy()
        u_real[free.reshape(-1, 2)] = x.reshape(-1, 2) if False else 0.0
        u_flat = u_bc.copy()
        u_flat[free] = x
        u_real = u_flat.reshape(-1, 2)
        if it_fp > 1 and change <= tol * max(np.max(np.abs(u_real)), 1e-12):
            break
    # virial stress on real particles including real-ghost bonds
    du_rr = u_real[bj_rr] - u_real[bi_rr]
    f_rr = np.einsum("mij,mj->mi", K_rr, du_rr)  # force on i from real j
    xi_rr = Xr[bj_rr] - Xr[bi_rr]
    prof_rr = f_rr[:, :, None] * xi_rr[:, None, :]
    du_rg = u_ghost[bj_rg - Nr] - u_real[bi_rg]
    f_rg = np.einsum("mij,mj->mi", K_rg, du_rg)  # force on real i from ghost j
    xi_rg = Xg[bj_rg - Nr] - Xr[bi_rg]
    prof_rg = f_rg[:, :, None] * xi_rg[:, None, :]
    sig = np.zeros((Nr, 2, 2))
    np.add.at(sig, bi_rr, prof_rr); np.add.at(sig, bj_rr, prof_rr)
    np.add.at(sig, bi_rg, prof_rg)
    sig /= (2.0 * V[:, None, None])
    stress = np.stack([sig[:, 0, 0], sig[:, 1, 1], sig[:, 0, 1]], axis=1)
    return {"u": u_real, "ghost_u": u_ghost, "ghost_count": int(Ng),
            "iterations_fixedpoint": it_fp, "cg_iters": iters, "relres": relres,
            "stress": stress, "G_local": local_gradient(Xr, bi_rr, bj_rr, u_real)}


def local_stress_from_displacement(X, bi, bj, u, E, nu, thickness=1.0, dx=None):
    """Weighted least-squares local strain estimate using neighbor displacements,
    converted to plane-stress stress. For both PD variants comparison."""
    N = len(X)
    # accumulate normal equations per particle: min sum_j |u_j-u_i - G (X_j-X_i)|^2
    A = np.zeros((N, 2, 2))
    B = np.zeros((N, 2, 2))
    dX = X[bj] - X[bi]
    du = u[bj] - u[bi]
    w = 0.5 * (np.linalg.norm(dX, axis=1) + 1e-12)
    # for particle i: dX ~ row, du ~ row -> G^T? Solve du ≈ dX @ G^T? u_j-u_i = G @ dX -> rows: du_a = sum_b G_ab dX_b
    # normal equations: (sum dX dX^T) G^T = sum dX du^T -> G^T = A^{-1} B
    outer_xx = dX[:, :, None] * dX[:, None, :]
    outer_du = dX[:, :, None] * du[:, None, :]
    np.add.at(A, bi, outer_xx)
    np.add.at(A, bj, outer_xx)
    np.add.at(B, bi, outer_du)
    np.add.at(B, bj, -outer_du)
    # For particle i, sum over bonds (i,j): dX = X_j-X_i, du=u_j-u_i → outer positive
    # For particle j, dX_j = X_i-X_j = -dX, du_j = -du → outer_du positive as well! Fix sign:
    # we added -outer_du at bj, wrong; recompute properly.
    B = np.zeros((N, 2, 2))
    np.add.at(B, bi, outer_du)
    np.add.at(B, bj, outer_du)  # (-dX)(-du)^T = same
    Ainv = np.linalg.inv(A + 1e-18 * np.eye(2)[None, :, :])
    GT = np.einsum("nij,njk->nik", Ainv, B)  # G^T (2x2)
    G = np.transpose(GT, (0, 2, 1))
    exx = G[:, 0, 0]
    eyy = G[:, 1, 1]
    exy = 0.5 * (G[:, 0, 1] + G[:, 1, 0])
    lam = E * nu / ((1.0 + nu) * (1.0 - 2.0 * nu))
    # plane stress constitutive: sigma = E/(1-nu^2)*[[1,nu],[nu,1]] eps + 2mu exy
    mu = E / (2.0 * (1.0 + nu))
    fac = E / (1.0 - nu * nu)
    sxx = fac * (exx + nu * eyy)
    syy = fac * (eyy + nu * exx)
    sxy = 2.0 * mu * exy
    return np.stack([sxx, syy, sxy], axis=1)
