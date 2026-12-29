"""Candidate B: 2D bond-based peridynamics (PMB) on a triangular lattice.

Units SI (m, s, kg, N, J). Thickness = 1 m (plane stress, per unit thickness).
The micromodulus c is calibrated from the lattice bond-angle moments so that the
bulk plane-stress Young's modulus equals E_target. Bond-based PMB has a fixed
Poisson ratio (measured, not assumed). See REPORT.md limitations.
"""
from __future__ import annotations

import numpy as np

_DX_BASE = 1.0


def _lattice_neighbors(dx: float, delta: float, max_ring: int = 8):
    """All triangular-lattice points within horizon delta of the origin."""
    a = dx * np.sqrt(3.0) / 2.0
    pts = []
    for j in range(-max_ring, max_ring + 1):
        y = j * a
        off = 0.5 * dx if (j % 2) else 0.0
        for i in range(-max_ring, max_ring + 1):
            x = i * dx + off
            r = np.hypot(x, y)
            if 1e-12 < r <= delta * (1.0 + 1e-9):
                pts.append((x, y))
    return np.asarray(pts)


def calibrate_pmb(dx: float, delta: float, E_target: float, thickness: float = 1.0):
    """Return micromodulus c and measured plane-stress (E, nu) of the lattice."""
    nbr = _lattice_neighbors(dx, delta)
    L = np.linalg.norm(nbr, axis=1)
    n = nbr / L[:, None]
    V = (np.sqrt(3.0) / 2.0) * dx * dx * thickness  # representative cell volume
    # C_ijkl = (c/2) * sum_b |xi| V n_i n_j n_k n_l over neighbors of one particle
    # Build 3x3 plane-stress Voigt matrix for sigma = [sxx,syy,sxy] vs
    # eps = [exx,eyy,2exy] at c = 1.
    D = np.zeros((3, 3))
    basis = [np.array([[1.0, 0.0], [0.0, 0.0]]),
             np.array([[0.0, 0.0], [0.0, 1.0]]),
             np.array([[0.0, 0.5], [0.5, 0.0]])]  # engineering gamma_xy=1
    for col, eps in enumerate(basis):
        # sigma_ij = 0.5 * sum |xi| V * (n^T eps n) * n_i n_j (per c)
        proj = np.einsum("bi,ij,bj->b", n, eps, n)
        sig = 0.5 * np.sum((L * V * proj)[:, None, None] * n[:, :, None] * n[:, None, :], axis=0)
        D[0, col] = sig[0, 0]
        D[1, col] = sig[1, 1]
        D[2, col] = sig[0, 1]
    # isotropic check: D00 == D11, D22 relates to shear
    C11 = D[0, 0]
    C12 = D[0, 1]
    C22 = D[1, 1]
    E_unit = C11 - C12 * C12 / C22
    nu_eff = C12 / C22
    c = E_target / E_unit
    return {"c": float(c), "E": float(E_target), "nu_eff": float(nu_eff),
            "anisotropy_ratio": float(C11 / C22), "neighbors": int(len(nbr)),
            "V": float(V), "horizon": float(delta), "dx": float(dx)}


def build_strip(Lx: float, Ly: float, dx: float, delta: float, thickness: float = 1.0,
                hole: dict | None = None, crack: dict | None = None):
    """Triangular lattice strip [0,Lx]x[0,Ly], bonds within horizon.

    hole: {'cx','cy','r'} removes particles inside and bonds crossing the void.
    crack: {'x','y_tip'} removes bonds crossing the vertical line x=x0 at y>=y_tip.
    """
    a = dx * np.sqrt(3.0) / 2.0
    ny = int(np.floor(Ly / a + 1e-9)) + 1
    pts = []
    row = []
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
    X = np.asarray(pts, dtype=float)
    if hole is not None:
        inside = np.hypot(X[:, 0] - hole["cx"], X[:, 1] - hole["cy"]) < hole["r"]
        X = X[~inside]
    N = len(X)
    # bonds: vectorized pair search via candidate cell lists (simple N small)
    i_list, j_list = [], []
    delta2 = (delta * (1.0 + 1e-9)) ** 2
    for i in range(N):
        d2 = np.sum((X[i + 1:] - X[i]) ** 2, axis=1)
        js = np.nonzero(d2 <= delta2)[0] + i + 1
        if len(js):
            i_list.append(np.full(len(js), i, dtype=np.int64))
            j_list.append(js.astype(np.int64))
    if i_list:
        bi = np.concatenate(i_list)
        bj = np.concatenate(j_list)
    else:
        bi = np.zeros(0, dtype=np.int64)
        bj = np.zeros(0, dtype=np.int64)
    # remove bonds crossing void / pre-crack
    if hole is not None and len(bi):
        p0 = X[bi]
        p1 = X[bj]
        d = p1 - p0
        denom = np.sum(d * d, axis=1)
        t = np.clip(np.sum((np.array([hole["cx"], hole["cy"]]) - p0) * d, axis=1) / np.maximum(denom, 1e-30), 0, 1)
        closest = p0 + t[:, None] * d
        dist = np.hypot(closest[:, 0] - hole["cx"], closest[:, 1] - hole["cy"])
        keep = dist >= hole["r"] * 0.999
        bi, bj = bi[keep], bj[keep]
    if crack is not None and len(bi):
        p0 = X[bi]
        p1 = X[bj]
        xc = crack["x"]
        crosses = (p0[:, 0] - xc) * (p1[:, 0] - xc) <= 0
        dxb = p1[:, 0] - p0[:, 0]
        t = np.where(np.abs(dxb) > 1e-15, (xc - p0[:, 0]) / np.where(np.abs(dxb) > 1e-15, dxb, 1.0), -1.0)
        ycross = p0[:, 1] + t * (p1[:, 1] - p0[:, 1])
        cut = crosses & (t >= -1e-9) & (t <= 1 + 1e-9) & (ycross >= crack["y_tip"])
        keep = ~cut
        bi, bj = bi[keep], bj[keep]
    cell_area = (np.sqrt(3.0) / 2.0) * dx * dx
    V = np.full(N, cell_area * thickness)
    return {"X": X, "bonds_i": bi, "bonds_j": bj, "V": V, "dx": dx,
            "delta": delta, "thickness": thickness, "Lx": Lx, "Ly": Ly}


class PDStrip:
    def __init__(self, mesh: dict, rho: float, c: float, s_break: float,
                 s_yield: float | None = None, thickness: float = 1.0,
                 anisotropy: dict | None = None, bond_scale: float = 1.0):
        self.X = mesh["X"].copy()
        self.bi = mesh["bonds_i"].copy()
        self.bj = mesh["bonds_j"].copy()
        self.N = len(self.X)
        self.V = mesh["V"].copy()
        self.m = rho * self.V
        self.rho = rho
        self.L0 = np.linalg.norm(self.X[self.bj] - self.X[self.bi], axis=1)
        n0 = (self.X[self.bj] - self.X[self.bi]) / np.maximum(self.L0[:, None], 1e-30)
        cb = np.full(len(self.bi), c * bond_scale)
        if anisotropy is not None:
            # directional stiffness: along fiber axis (projection^2 > 0.5)
            proj = np.abs(n0 @ np.asarray(anisotropy["axis"], float))
            k_par = anisotropy["k_par"]
            k_perp = anisotropy["k_perp"]
            cb *= np.where(proj > 0.5, k_par, k_perp)
        self.cb = cb
        self.s_break = s_break
        self.s_yield = s_yield
        self.y = self.X.copy()
        self.v = np.zeros_like(self.X)
        self.sp = np.zeros(len(self.bi))  # plastic stretch (irreversible)
        self.broken = np.zeros(len(self.bi), dtype=bool)
        self.E_plast = 0.0
        self.E_frac = 0.0
        self.E_damp = 0.0
        self.W_ext = 0.0
        self.dt = None
        self.step_count = 0
        self.break_step = np.full(len(self.bi), -1, dtype=np.int64)
        self._update_state()
        self.f_int = self._force_only()
        self._omega_est = None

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
        s = (ln - self.L0) / self.L0
        return r, ln, s

    def _update_state(self):
        """Irreversible plastic/break updates at current positions. Called once
        at the start of each step before any kick, so the potential drop is
        accounted for at the exact position where the force is removed."""
        bi, bj = self.bi, self.bj
        r, ln, s = self._stretch()
        active = ~self.broken
        changed = False
        se = s - self.sp
        if self.s_yield is not None:
            pload = active & (se > self.s_yield)
            if np.any(pload):
                se_old = se[pload].copy()
                dsp = se_old - self.s_yield
                self.sp[pload] += dsp
                se_new = self.s_yield
                # exact potential drop at fixed positions converts to plastic
                # dissipation: 0.5*c*(se_old^2 - se_new^2)*L0*V_i*V_j
                dU = 0.5 * self.cb[pload] * (se_old ** 2 - se_new ** 2) * self.L0[pload] * self.V[bi[pload]] * self.V[bj[pload]]
                self.E_plast += float(np.sum(dU))
                se = s - self.sp
                changed = True
        bnew = active & (s > self.s_break)
        if np.any(bnew):
            U_b = 0.5 * self.cb[bnew] * se[bnew] ** 2 * self.L0[bnew] * self.V[bi[bnew]] * self.V[bj[bnew]]
            self.E_frac += float(np.sum(U_b))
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
        # tension (F>0) pulls i toward j (+n) and j toward i (-n)
        np.add.at(f, bi, fpair)
        np.add.at(f, bj, -fpair)
        return f

    def step(self, dt: float, fixed: np.ndarray | None = None,
             prescribed_v: np.ndarray | None = None, damping: float = 0.0):
        """One velocity-Verlet step. State updates (plastic/break) happen at the
        start of the step; within the step forces act conservatively."""
        self.step_count += 1
        if fixed is not None and prescribed_v is not None:
            v_old = self.v[fixed]
            v_new = prescribed_v[fixed]
            # actuator work needed to accelerate the prescribed boundary mass
            self.W_ext += 0.5 * float(np.sum(self.m[fixed, None] * (v_new * v_new - v_old * v_old)))
            self.v[fixed] = v_new
        if self._update_state():
            self.f_int = self._force_only()
        a = self.f_int / self.m[:, None]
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
            f_ext_mid = -0.5 * (f_old + f_new)
            self.W_ext += float(np.sum(f_ext_mid[fixed] * dy[fixed]))
        self.f_int = f_new
        self.v += 0.5 * dt * (f_new / self.m[:, None])
        if fixed is not None:
            self.v[fixed] = 0.0 if prescribed_v is None else prescribed_v[fixed]
        return self

    def run_tension(self, dx: float, E_target: float, rho: float, s_break: float,
                    s_yield: float | None = None, strain_max: float = 0.04,
                    v_load: float = 5.0, dt_factor: float = 0.05,
                    notch: dict | None = None, hole: dict | None = None,
                    anisotropy: dict | None = None, strip=(0.4, 0.2),
                    unload_to_zero_stress: bool = False,
                    unload_speed_factor: float = 0.5,
                    max_steps: int = 200000, log_every: int = 20):
        """Tension test: left boundary fixed, right boundary pulled at v_load.
        With unload_to_zero_stress the right boundary is reversed at constant
        speed until the mean axial reaction crosses zero (residual strain)."""
        Lx, Ly = strip
        delta = 3.0 * dx
        cal = calibrate_pmb(dx, delta, E_target)
        mesh = build_strip(Lx, Ly, dx, delta, hole=hole, crack=notch)
        sim = PDStrip(mesh, rho, cal["c"], s_break, s_yield=s_yield, anisotropy=anisotropy)
        omega = sim.estimate_omega_max()
        dt = dt_factor / omega
        left = sim.X[:, 0] <= (sim.X[:, 0].min() + 1e-9)
        right = sim.X[:, 0] >= (sim.X[:, 0].max() - 1e-9)
        fixed = left | right
        prescribed = np.zeros_like(sim.X)
        prescribed[right, 0] = v_load
        # initial kinematic velocity jump is part of the initial state/energy ledger
        sim.v[right, 0] = v_load
        sim.v[left] = 0.0
        K0, U0, _ = sim.energies()
        hist = []
        phase = "load"
        x0 = float(sim.X[:, 0].min())
        x1 = float(sim.X[:, 0].max())
        target_disp = strain_max * (x1 - x0)
        area = (sim.X[:, 1].max() - sim.X[:, 1].min()) * mesh["thickness"]
        n_steps = 0
        peak_stress = 0.0
        unload_crossed = False
        unload_start = None
        ramp_steps = 500
        v_unload = -v_load * unload_speed_factor
        while n_steps < max_steps:
            if phase == "load":
                disp = float(np.mean(sim.y[right, 0] - sim.X[right, 0]))
                if disp >= target_disp:
                    if unload_to_zero_stress and s_yield is not None and not unload_crossed:
                        phase = "unload"
                        unload_start = n_steps
                    else:
                        phase = "stop"
                        break
                else:
                    prescribed[right, 0] = v_load
            if phase == "unload":
                frac = min(1.0, (n_steps - unload_start + 1) / float(ramp_steps))
                prescribed[right, 0] = v_load + (v_unload - v_load) * frac
            sim.step(dt, fixed=fixed, prescribed_v=prescribed)
            n_steps += 1
            if phase == "unload":
                stress_now = float(-np.sum(sim.f_int[right, 0]) / area)
                if stress_now <= 0.0 and n_steps > 10:
                    phase = "stop"
                    unload_crossed = True
                    break
            if n_steps % log_every == 0 or phase == "stop":
                K, U, s = sim.energies()
                disp = float(np.mean(sim.y[right, 0] - sim.X[right, 0]))
                strain = disp / (x1 - x0)
                stress = float(-np.sum(sim.f_int[right, 0]) / area)
                peak_stress = max(peak_stress, stress)
                hist.append({"step": n_steps, "t": n_steps * dt, "strain": strain,
                             "K": K, "U": U, "Ep": sim.E_plast, "Ef": sim.E_frac,
                             "Ed": sim.E_damp, "W": sim.W_ext, "stress": stress,
                             "broken": int(np.sum(sim.broken))})
        K, U, s = sim.energies()
        hist_final = {
            "dx": dx, "delta": delta, "dt": dt, "steps": n_steps,
            "c": cal["c"], "nu_eff": cal["nu_eff"], "N": sim.N,
            "bonds": int(len(sim.bi)), "broken": int(np.sum(sim.broken)),
            "K": K, "U": U, "E_plast": sim.E_plast, "E_frac": sim.E_frac,
            "E_damp": sim.E_damp, "W_ext": sim.W_ext,
            "K0": K0, "U0": U0,
            "drift": sim.W_ext - (K - K0) - (U - U0) - sim.E_plast - sim.E_frac - sim.E_damp,
            "max_strain": max([h["strain"] for h in hist], default=0.0),
            "max_stress": max([h["stress"] for h in hist], default=float(peak_stress)),
            "history": hist, "calibration": cal,
            "E_frac_history": [h["Ef"] for h in hist],
            "plastic_final_sp_mean": float(np.mean(sim.sp)),
            "plastic_final_sp_max": float(np.max(sim.sp)) if len(sim.sp) else 0.0,
            "bond_sp_sum": float(np.sum(sim.sp)),
            "break_step": sim.break_step.copy(),
            "final_stress": float(-np.sum(sim.f_int[right, 0]) / area),
            "final_U": U,
        }
        if unload_to_zero_stress:
            disp = float(np.mean(sim.y[right, 0] - sim.X[right, 0]))
            eps_res = disp / (x1 - x0)
            hist_final["residual_strain"] = eps_res
            hist_final["unload_crossed"] = bool(unload_crossed)
            hist_final["final_right_x_mean"] = float(np.mean(sim.y[right, 0]))
            hist_final["initial_right_x_mean"] = float(np.mean(sim.X[right, 0]))
        return hist_final, sim, mesh


def measure_affine_modulus(mesh: dict, rho: float, c: float, anisotropy: dict | None,
                           direction: np.ndarray, strain: float = 1e-4):
    """Measure effective E along direction by homogeneous affine strain of a
    periodic-like central particle neighbor set (returns stress/strain)."""
    dx = mesh["dx"]
    delta = mesh["delta"]
    nbr = _lattice_neighbors(dx, delta)
    L = np.linalg.norm(nbr, axis=1)
    n = nbr / L[:, None]
    V = (np.sqrt(3.0) / 2.0) * dx * dx
    cb = np.full(len(L), c)
    if anisotropy is not None:
        proj = np.abs(n @ np.asarray(anisotropy["axis"], float))
        cb = np.where(proj > 0.5, c * anisotropy["k_par"], c * anisotropy["k_perp"])
    d = np.asarray(direction, float)
    d = d / np.linalg.norm(d)
    # uniaxial strain along d, free transverse strain chosen for zero transverse stress
    # compute D2 for this lattice then plane-stress E along d by rotating.
    D = np.zeros((3, 3))
    basis = [np.array([[1.0, 0.0], [0.0, 0.0]]),
             np.array([[0.0, 0.0], [0.0, 1.0]]),
             np.array([[0.0, 0.5], [0.5, 0.0]])]
    for col, eps in enumerate(basis):
        proj = np.einsum("bi,ij,bj->b", n, eps, n)
        sig = 0.5 * np.sum((cb * L * V * proj)[:, None, None] * n[:, :, None] * n[:, None, :], axis=0)
        D[0, col] = sig[0, 0]
        D[1, col] = sig[1, 1]
        D[2, col] = sig[0, 1]
    # 2D plane-stress stiffness in engineering Voigt [exx,eyy,gxy]
    # Convert sigma_xy engineering: build 3x3 with stress [sxx,syy,sxy] and
    # strain [exx,eyy,gxy]; for strain basis 3 we used gxy=1 -> col3.
    # rotate coordinate system so d is x' axis
    cth, sth = d[0], d[1]
    R = np.array([[cth, sth], [-sth, cth]])
    # stiffness in tensor form from D (engineering):
    # D maps [exx,eyy,gxy] -> [sxx,syy,sxy]
    def rotate_D(Dm):
        # reconstruct 4th order for isotropic/orthotropic plane, via engineering
        # easy: build constitutive response numerically in rotated basis
        Dr = np.zeros((3, 3))
        for col in range(3):
            if col == 0:
                Eps = np.diag([1.0, 0.0])
            elif col == 1:
                Eps = np.diag([0.0, 1.0])
            else:
                Eps = np.array([[0.0, 0.5], [0.5, 0.0]])
            # transform strain to local
            El = R @ Eps @ R.T
            ev = np.array([El[0, 0], El[1, 1], 2 * El[0, 1]])
            sl = Dm @ ev
            Sl = np.array([[sl[0], sl[2]], [sl[2], sl[1]]])
            Sg = R.T @ Sl @ R
            Dr[:, col] = [Sg[0, 0], Sg[1, 1], Sg[0, 1]]
        return Dr
    Dr = rotate_D(D)
    C11, C12, C22 = Dr[0, 0], Dr[0, 1], Dr[1, 1]
    E = C11 - C12 * C12 / C22
    return float(E), float(C12 / C22)
