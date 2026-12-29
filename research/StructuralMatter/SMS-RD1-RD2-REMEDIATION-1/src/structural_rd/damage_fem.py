"""RD-2 Gate B candidate 2: 2D plane-stress explicit FEM with crack-band
regularized isotropic damage. SI units, thickness = 1 m.

Damage law: eps_eq = max(0, largest principal strain); kappa = max history;
D=0 for kappa<=eps0=sigma0/E; linear softening to D=1 at
eps_c = 2 G_c /(sigma0 * h_char) (Bazant crack band); dissipation is the
elastic potential drop at fixed strain 0.5*dD*(eps^T D eps)*V, tracked exactly.
"""
from __future__ import annotations

import numpy as np


def _plane_stress_D(E, nu):
    f = E / (1.0 - nu * nu)
    return f * np.array([[1.0, nu, 0.0], [nu, 1.0, 0.0], [0.0, 0.0, (1.0 - nu) / 2.0]])


def _tri_B(coords):
    """coords (3,2) -> B (3,6) engineering strain [exx,eyy,gxy], area."""
    x = coords[:, 0]
    y = coords[:, 1]
    area = 0.5 * ((x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]))
    if area < 0:
        coords = coords[[0, 2, 1]]
        x = coords[:, 0]
        y = coords[:, 1]
        area = -area
    b = np.array([y[1] - y[2], y[2] - y[0], y[0] - y[1]]) / (2.0 * area)
    c = np.array([x[2] - x[1], x[0] - x[2], x[1] - x[0]]) / (2.0 * area)
    B = np.zeros((3, 6))
    for k in range(3):
        B[0, 2 * k] = b[k]
        B[1, 2 * k + 1] = c[k]
        B[2, 2 * k] = c[k]
        B[2, 2 * k + 1] = b[k]
    return B, area, coords


def exact_epsc(sigma0, E, Gc, h):
    """Exact eps_c for sigma=(1-D)E eps with D linear in kappa from e0 to ec.

    Total dissipated energy density at D=1 is sigma0^2/(6E)*(r^2+r+1),
    r=ec/e0, e0=sigma0/E; setting it to Gc/h gives
    r=(-1+sqrt(12*R-3))/2 with R=2*l_ch/h, l_ch=E*Gc/sigma0^2; needs R>=1.
    Returns (epsc, r, R, legacy_epsc, intrinsic_ratio).
    """
    e0 = sigma0 / E
    R = 2.0 * (E * Gc / (sigma0 * sigma0)) / h
    legacy = 2.0 * Gc / (sigma0 * h)
    if R < 1.0:
        raise ValueError(f"exact_epsc requires R=2*l_ch/h>=1 (got R={R:.6g})")
    r = (-1.0 + np.sqrt(12.0 * R - 3.0)) / 2.0
    ec = e0 * r
    legacy_factor = (R * R + R + 1.0) / (3.0 * R)
    return float(ec), float(r), float(R), float(legacy), float(legacy_factor)


def _point_seg_dist(p, a, b):
    ab = b - a
    den = float(np.dot(ab, ab))
    if den < 1e-30:
        return float(np.linalg.norm(p - a)), 0.0
    t = float(np.clip(np.dot(p - a, ab) / den, 0.0, 1.0))
    return float(np.linalg.norm(p - (a + t * ab))), t


def mesh_rect(Lx, Ly, h, diag="/", notch=None, notch_band_factor=0.6):
    nx = int(round(Lx / h))
    ny = int(round(Ly / h))
    xs = np.linspace(0.0, nx * h, nx + 1)
    ys = np.linspace(0.0, ny * h, ny + 1)
    Xg, Yg = np.meshgrid(xs, ys, indexing="xy")
    X = np.column_stack([Xg.ravel(), Yg.ravel()])
    def nid(i, j):
        return j * (nx + 1) + i
    tris = []
    for j in range(ny):
        for i in range(nx):
            bl, br, tl, tr = nid(i, j), nid(i + 1, j), nid(i, j + 1), nid(i + 1, j + 1)
            if diag == "/":
                tris.append((bl, br, tr))
                tris.append((bl, tr, tl))
            else:
                tris.append((bl, br, tl))
                tris.append((br, tr, tl))
    tris = np.asarray(tris, np.int64)
    # enforce positive orientation in connectivity BEFORE building B
    for e in range(len(tris)):
        t = tris[e]
        c = X[t]
        signed = (c[1, 0] - c[0, 0]) * (c[2, 1] - c[0, 1]) - (c[2, 0] - c[0, 0]) * (c[1, 1] - c[0, 1])
        if signed < 0:
            tris[e, 1], tris[e, 2] = tris[e, 2], tris[e, 1]
    # build B
    Bs = []
    areas = []
    coords_list = []
    for t in tris:
        B, A, c = _tri_B(X[t])
        Bs.append(B); areas.append(A); coords_list.append(c)
    return {"X": X, "tris": tris, "B": np.array(Bs), "area": np.array(areas),
            "coords": np.array(coords_list), "h": h, "nx": nx, "ny": ny,
            "Lx": nx * h, "Ly": ny * h, "n_elem": len(tris)}


def apply_vertical_slit(mesh, xline, y_tip, side="top"):
    """Zero-width straight slit along a mesh node column: duplicate nodes on
    x==xline for y>y_tip ('top') or y<y_tip ('bottom'); elements on the left
    use the left copy, elements on the right use the right copy. The tip node
    stays shared; all elements/mass are retained (no material removal)."""
    X = mesh["X"].copy()
    tris = mesh["tris"].copy()
    h = mesh["h"]
    tol = 1e-9
    # nodes on the slit line to duplicate
    on_line = np.abs(X[:, 0] - xline) < tol
    if side == "top":
        slit_nodes = on_line & (X[:, 1] > y_tip + tol)
    else:
        slit_nodes = on_line & (X[:, 1] < y_tip - tol)
    dup_map = {}
    new_pts = [p for p in X]
    for n in np.nonzero(slit_nodes)[0]:
        dup_map[int(n)] = len(new_pts)
        new_pts.append(X[n].copy())
    new_X = np.asarray(new_pts, float)
    new_tris = tris.copy()
    for e in range(len(tris)):
        c = X[tris[e]]
        cx = float(np.mean(c[:, 0]))
        is_right = cx > xline + tol
        is_left = cx < xline - tol
        if not (is_left or is_right):
            continue
        for k in range(3):
            n = int(tris[e, k])
            if n in dup_map:
                if is_left:
                    new_tris[e, k] = n
                else:
                    new_tris[e, k] = dup_map[n]
    # rebuild B/area/coords with orientation fix
    Bs, areas, coords_list = [], [], []
    for e in range(len(new_tris)):
        t = new_tris[e]
        c = new_X[t]
        signed = (c[1, 0] - c[0, 0]) * (c[2, 1] - c[0, 1]) - (c[2, 0] - c[0, 0]) * (c[1, 1] - c[0, 1])
        if signed < 0:
            new_tris[e, 1], new_tris[e, 2] = new_tris[e, 2], new_tris[e, 1]
        B, A, cc = _tri_B(new_X[new_tris[e]])
        Bs.append(B); areas.append(A); coords_list.append(cc)
    out = dict(mesh)
    out.update({"X": new_X, "tris": new_tris, "B": np.array(Bs),
                "area": np.array(areas), "coords": np.array(coords_list),
                "n_elem": len(new_tris), "crack_nodes": len(dup_map)})
    return out


class DamageFEM:
    def __init__(self, mesh, rho, E, nu, sigma0, Gc, thickness=1.0,
                 notch=None, notch_band_factor=0.6):
        self.mesh = mesh
        self.X = mesh["X"].copy()
        self.tris = mesh["tris"].copy()
        self.B = mesh["B"].copy()
        self.area = mesh["area"].copy()
        self.ne = mesh["n_elem"]
        self.N = len(self.X)
        self.rho = rho
        self.E = E
        self.nu = nu
        self.sigma0 = sigma0
        self.Gc = Gc
        self.thickness = thickness
        self.h = mesh["h"]
        self.Dmat = _plane_stress_D(E, nu)
        # lumped mass from full mesh (pre-crack elements retain mass but zero stress)
        m = np.zeros(self.N)
        emass = rho * self.area * thickness / 3.0
        for k in range(3):
            np.add.at(m, self.tris[:, k], emass)
        self.m = m
        self.y = self.X.copy()
        self.v = np.zeros_like(self.X)
        self.u = np.zeros_like(self.X)
        self.damage = np.zeros(self.ne)
        self.kappa = np.zeros(self.ne)
        self.active = np.ones(self.ne, dtype=bool)
        if notch is not None:
            cen = self.coords_centroids()
            if notch.get("vertical_x") is not None:
                # straight one-element-wide slot along mesh column left of x=line
                # (keeps crack wall straight, tip sharp within one element)
                xline = float(notch["vertical_x"])
                ytip = float(notch["y_tip"])
                side = notch.get("side", "top")  # 'top' (notch from top down) or 'bottom'
                for e in range(self.ne):
                    cx, cy = cen[e]
                    in_x = (cx > xline - 1.05 * self.h) and (cx < xline - 1e-9)
                    in_y = (cy > ytip) if side == "top" else (cy < ytip)
                    if in_x and in_y:
                        self.active[e] = False
                        self.damage[e] = 1.0
            else:
                p0 = np.asarray(notch["p0"], float)
                p1 = np.asarray(notch["p1"], float)
                for e in range(self.ne):
                    dist, tproj = _point_seg_dist(cen[e], p0, p1)
                    if dist <= notch_band_factor * self.h:
                        self.active[e] = False
                        self.damage[e] = 1.0
        self.eps0 = sigma0 / E
        self.epsc, self.epsc_r, self.epsc_R, self.epsc_legacy, self.epsc_intrinsic_ratio = \
            exact_epsc(sigma0, E, Gc, self.h)
        self.epsc_formula = "exact_energy_consistent_r=(-1+sqrt(12R-3))/2"
        self.E_diss = 0.0
        self.W_ext = 0.0
        self.dt = None
        self.f_int = self._force()
        self.f_ext = np.zeros_like(self.X)

    def coords_centroids(self):
        return np.mean(self.mesh["coords"], axis=1)

    def _strain(self):
        ue = self.u[self.tris].reshape(self.ne, 6)
        eps = np.einsum("eij,ej->ei", self.B, ue)
        return eps

    def _principal_max(self, eps):
        exx, eyy, gxy = eps[:, 0], eps[:, 1], eps[:, 2]
        cen = 0.5 * (exx + eyy)
        rad = np.sqrt((0.5 * (exx - eyy)) ** 2 + (0.5 * gxy) ** 2)
        return cen + rad

    def _update_damage(self):
        eps = self._strain()
        e1 = self._principal_max(eps)
        eq = np.maximum(0.0, e1)
        # only active non-failed elements evolve
        upd = self.active & (self.damage < 1.0)
        new_k = np.maximum(self.kappa, eq)
        Dnew = np.clip((new_k - self.eps0) / (self.epsc - self.eps0), 0.0, 1.0)
        Dnew = np.where(upd, Dnew, self.damage)
        dD = np.maximum(0.0, Dnew - self.damage)
        if np.any(dD > 0):
            # elastic energy density at current strain = 0.5 eps^T Dmat eps
            epsT_D_eps = np.einsum("ei,ij,ej->e", eps, self.Dmat, eps)
            vol = self.area * self.thickness
            self.E_diss += float(np.sum(0.5 * dD * epsT_D_eps * vol))
        self.kappa = np.where(upd, new_k, self.kappa)
        self.damage = Dnew
        return bool(np.any(dD > 0))

    def _force(self):
        eps = self._strain()
        stress = (1.0 - self.damage)[:, None] * (eps @ self.Dmat.T)
        stress[~self.active] = 0.0
        fe = np.einsum("eji,ej->ei", self.B, stress) * (self.area * self.thickness)[:, None]
        f = np.zeros(2 * self.N)
        nodes = self.tris.reshape(-1)
        fpair = fe.reshape(-1)
        # scatter: for each element 6 entries map to node*2 components
        dofs = np.empty((self.ne, 6), dtype=np.int64)
        for k in range(3):
            dofs[:, 2 * k] = 2 * self.tris[:, k]
            dofs[:, 2 * k + 1] = 2 * self.tris[:, k] + 1
        np.add.at(f, dofs.reshape(-1), fpair)
        return f.reshape(-1, 2)

    def energies(self):
        eps = self._strain()
        stress = (1.0 - self.damage)[:, None] * (eps @ self.Dmat.T)
        stress[~self.active] = 0.0
        U = float(np.sum(0.5 * np.einsum("ei,ei->e", eps, stress) * self.area * self.thickness))
        # above uses 0.5 eps:sigma = 0.5(1-D) eps^T D eps (since sigma=(1-D)D eps)
        K = 0.5 * float(np.sum(self.m[:, None] * self.v * self.v))
        return K, U

    def step(self, dt, fixed_mask, prescribed_v):
        """fixed_mask: (N,2) bool? Use (N,) bool and prescribed_v (N,2)."""
        # velocity change of prescribed mass (actuator work)
        if fixed_mask is not None:
            v_old = self.v[fixed_mask]
            v_new = prescribed_v[fixed_mask]
            self.W_ext += 0.5 * float(np.sum(self.m[fixed_mask, None] * (v_new * v_new - v_old * v_old)))
            self.v[fixed_mask] = v_new
        if self._update_damage():
            self.f_int = self._force()
        # _force returns f_int = dU/du = B^T sigma A; physical acceleration = M^-1 (f_ext - f_int)
        a = (self.f_ext - self.f_int) / self.m[:, None]
        self.v += 0.5 * dt * a
        if fixed_mask is not None:
            self.v[fixed_mask] = prescribed_v[fixed_mask]
        dy = self.v * dt
        self.y += dy
        self.u = self.y - self.X
        f_old = self.f_int
        f_new = self._force()
        if fixed_mask is not None:
            # actuator force on prescribed dofs equals +f_int (see equilibrium M a + f_int = f_ext)
            self.W_ext += float(np.sum((0.5 * (f_old + f_new))[fixed_mask] * dy[fixed_mask]))
        if np.any(self.f_ext):
            self.W_ext += float(np.sum(self.f_ext * dy))
        self.f_int = f_new
        self.v += 0.5 * dt * ((self.f_ext - f_new) / self.m[:, None])
        if fixed_mask is not None:
            self.v[fixed_mask] = prescribed_v[fixed_mask]
        return self


def run_damage_tension(mesh, rho, E, nu, sigma0, Gc, notch=None, v_load=8.0,
                       strain_max=0.035, max_steps=80000, log_every=100,
                       thickness=1.0, cfl=0.3):
    sim = DamageFEM(mesh, rho, E, nu, sigma0, Gc, thickness=thickness,
                    notch=notch, notch_band_factor=0.6)
    c_wave = np.sqrt(E / (rho * (1.0 - nu * nu)))
    dt = cfl * mesh["h"] / c_wave
    sim.dt = dt
    X = sim.X
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx, Ly = x1 - x0, y1 - y0
    left = X[:, 0] <= x0 + 1e-9
    right = X[:, 0] >= x1 - 1e-9
    fixed = left | right
    prescribed = np.zeros_like(X)
    prescribed[right, 0] = v_load
    sim.v[right, 0] = v_load
    sim.v[left] = 0.0
    K0, U0 = sim.energies()
    area = Ly * thickness
    target = strain_max * Lx
    hist = []
    n = 0
    peak_force = 0.0
    last_log = 0
    while n < max_steps:
        sim.step(dt, fixed, prescribed)
        n += 1
        disp = float(np.mean(sim.y[right, 0] - X[right, 0]))
        force_now = float(np.sum(sim.f_int[right, 0]))
        peak_force = max(peak_force, force_now)
        done = disp >= target
        if n % log_every == 0 or done:
            K, U = sim.energies()
            stress = force_now / area
            hist.append({"step": n, "t": n * dt, "strain": disp / Lx,
                         "K": K, "U": U, "Ediss": sim.E_diss, "W": sim.W_ext,
                         "force": force_now, "stress": stress,
                         "damaged": int(np.sum(sim.active & (sim.damage >= 0.999))),
                         "maxD": float(np.max(sim.damage[sim.active])) if np.any(sim.active) else 0.0})
            last_log = n
        if done:
            break
    K, U = sim.energies()
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_diss
    # crack path: centroids of newly damaged (D>=0.999) active elements
    new_failed = sim.active & (sim.damage >= 0.999)
    cen = sim.coords_centroids()
    src = []
    if notch is not None:
        a = np.asarray(notch["p0"], float)
        b = np.asarray(notch["p1"], float)
        # ligament length = distance from tip to opposite boundary along notch direction
        # nominal A = (Ly - y_tip) for vertical; parameter passed separately in caller
    # nominal ligament from geometry: vertical notch -> y_tip = min y of notch segment
    if notch is not None:
        y_tip = min(notch["p0"][1], notch["p1"][1])
        y_top = max(notch["p0"][1], notch["p1"][1])
        # if notch starts at boundary, ligament is from tip to far boundary:
        dist_to_far = max(y_tip - y0, y1 - y_tip)
        if abs(y_tip - y0) < 1e-9 or abs(y_tip - y1) < 1e-9:
            ligament = max(y_top, y1 - y0 - (y_tip - y0))
        else:
            ligament = max(y1 - y0 - (y_tip - y0), y_tip - y0)
        # simpler: caller gives A via ligament override? use nominal heuristic:
    else:
        ligament = Ly
    res = {"h": mesh["h"], "dt": dt, "steps": n, "n_nodes": sim.N, "dof": 2 * sim.N,
           "n_elem": sim.ne, "active_elem": int(np.sum(sim.active)),
           "K": K, "U": U, "K0": K0, "U0": U0, "E_diss": sim.E_diss,
           "W_ext": sim.W_ext, "drift": drift,
           "drift_rel": drift / max(abs(sim.W_ext), 1e-12),
           "peak_force_N": peak_force, "peak_stress_Pa": peak_force / area,
           "failed_new_elements": int(np.sum(new_failed)),
           "failed_centroids": cen[new_failed].tolist(),
           "history": hist,
           "eps0": sim.eps0, "epsc": sim.epsc,
           "epsc_legacy": sim.epsc_legacy, "epsc_r": sim.epsc_r,
           "epsc_R": sim.epsc_R, "epsc_intrinsic_ratio": sim.epsc_intrinsic_ratio,
           "epsc_formula": sim.epsc_formula}
    return res, sim


def run_damage_affine(mesh, rho, E, nu, sigma0, Gc, notch=None, v_load=8.0,
                      strain_max=0.02, cfl=0.2, max_steps=80000, log_every=50,
                      thickness=1.0, A_nominal=None):
    """Displacement-controlled affine boundary velocities on left/right faces:
    vx = v_load*(x-xc)/Lx ; vy = -nu*v_load*(y-yc)/Lx; top/bottom free."""
    sim = DamageFEM(mesh, rho, E, nu, sigma0, Gc, thickness=thickness,
                    notch=notch, notch_band_factor=0.6)
    c_wave = np.sqrt(E / (rho * (1.0 - nu * nu)))
    dt = cfl * mesh["h"] / c_wave
    sim.dt = dt
    X = sim.X
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx, Ly = x1 - x0, y1 - y0
    xc, yc = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    left = X[:, 0] <= x0 + 1e-9
    right = X[:, 0] >= x1 - 1e-9
    grips = left | right
    prescribed = np.zeros_like(X)
    prescribed[grips, 0] = v_load * (X[grips, 0] - xc) / Lx
    prescribed[grips, 1] = -nu * v_load * (X[grips, 1] - yc) / Lx
    sim.v[grips] = prescribed[grips]
    K0, U0 = sim.energies()
    area = Ly * thickness
    target = strain_max * Lx
    hist = []
    n = 0
    peak_force = 0.0
    first_damage_step = None
    while n < max_steps:
        sim.step(dt, grips, prescribed)
        n += 1
        if first_damage_step is None and np.any(sim.active & (sim.damage > 0)):
            first_damage_step = n
        disp = float(np.mean(sim.y[right, 0] - X[right, 0]) - np.mean(sim.y[left, 0] - X[left, 0]))
        # actuator x force: right grip +sum f_int, left grip -sum f_int; average both
        react_x = 0.5 * float(np.sum(sim.f_int[right, 0]) - np.sum(sim.f_int[left, 0]))
        peak_force = max(peak_force, react_x)
        if n % log_every == 0 or disp >= target:
            K, U = sim.energies()
            hist.append({"step": n, "t": n * dt, "strain": disp / Lx,
                         "K": K, "U": U, "Ediss": sim.E_diss, "W": sim.W_ext,
                         "force": react_x, "stress": react_x / area,
                         "damaged": int(np.sum(sim.active & (sim.damage > 0))),
                         "failed": int(np.sum(sim.active & (sim.damage >= 0.999)))})
        failed_now = int(np.sum(sim.active & (sim.damage >= 0.999)))
        # stop at complete loss of load path after peak (displacement-controlled
        # post-peak), or at strain_max
        if failed_now > 0 and peak_force > 1.0 and react_x < 0.05 * peak_force and n > 10:
            K, U = sim.energies()
            hist.append({"step": n, "t": n * dt, "strain": disp / Lx,
                         "K": K, "U": U, "Ediss": sim.E_diss, "W": sim.W_ext,
                         "force": react_x, "stress": react_x / area,
                         "damaged": int(np.sum(sim.active & (sim.damage > 0))),
                         "failed": failed_now})
            break
        if disp >= target:
            break
    K, U = sim.energies()
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_diss
    new_failed = sim.active & (sim.damage >= 0.999)
    cen = sim.coords_centroids()
    if A_nominal is None:
        if notch is not None:
            if notch.get("vertical_x") is not None:
                ytip = float(notch["y_tip"])
                side = notch.get("side", "top")
                A_nom = (max(abs(ytip - y0), 1e-12) if side == "top" else max(abs(y1 - ytip), 1e-12)) * thickness
            else:
                ytip = min(notch["p0"][1], notch["p1"][1])
                A_nom = max(abs(ytip - y0), 1e-12) * thickness
        else:
            A_nom = Ly * thickness
    else:
        A_nom = A_nominal
    res = {"h": mesh["h"], "dt": dt, "steps": n, "n_nodes": sim.N, "dof": 2 * sim.N,
           "n_elem": sim.ne, "active_elem": int(np.sum(sim.active)),
           "K": K, "U": U, "K0": K0, "U0": U0, "E_diss": sim.E_diss,
           "W_ext": sim.W_ext, "drift": drift,
           "drift_rel": drift / max(abs(sim.W_ext), 1e-12),
           "first_damage_step": first_damage_step,
           "peak_force_N": peak_force, "peak_stress_Pa": peak_force / area,
           "failed_new_elements": int(np.sum(new_failed)),
           "failed_centroids": cen[new_failed].tolist(),
           "G_f_nominal_J_m2": sim.E_diss / A_nom if np.any(new_failed) else 0.0,
           "A_nominal_m2": A_nom,
           "max_strain": max([h["strain"] for h in hist], default=0.0),
           "history": hist, "eps0": sim.eps0, "epsc": sim.epsc,
           "epsc_legacy": sim.epsc_legacy, "epsc_r": sim.epsc_r,
           "epsc_R": sim.epsc_R, "epsc_intrinsic_ratio": sim.epsc_intrinsic_ratio,
           "epsc_formula": sim.epsc_formula,
           "momentum_final": (sim.m[:, None] * sim.v).sum(axis=0).tolist()}
    return res, sim


def run_damage_traction(mesh, rho, E, nu, sigma0, Gc, notch=None, sigma_max=150e6,
                        time_max=2.5e-3, cfl=0.2, max_steps=120000, log_every=50,
                        thickness=1.0, notch_tip_y=None, A_nominal_override=None):
    """Symmetric uniform traction on left/right faces (net force zero, free
    top/bottom, no clamped corners); linear ramp to sigma_max over 25% time_max."""
    sim = DamageFEM(mesh, rho, E, nu, sigma0, Gc, thickness=thickness,
                    notch=notch, notch_band_factor=0.6)
    c_wave = np.sqrt(E / (rho * (1.0 - nu * nu)))
    dt = cfl * mesh["h"] / c_wave
    sim.dt = dt
    X = sim.X
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    Lx, Ly = x1 - x0, y1 - y0
    left = X[:, 0] <= x0 + 1e-9
    right = X[:, 0] >= x1 - 1e-9
    nL, nR = int(left.sum()), int(right.sum())
    K0, U0 = sim.energies()
    area_force = Ly * thickness
    hist = []
    n = 0
    first_damage_step = None
    steps_max = min(max_steps, int(np.ceil(time_max / dt)))
    for n in range(1, steps_max + 1):
        t = (n - 1) * dt
        frac = min(1.0, t / (0.25 * time_max))
        sig = sigma_max * frac
        F = sig * area_force
        sim.f_ext[:] = 0.0
        sim.f_ext[left, 0] -= F / nL
        sim.f_ext[right, 0] += F / nR
        sim.step(dt, None, None)
        if first_damage_step is None:
            if np.any(sim.active & (sim.damage > 0.0)):
                first_damage_step = n
        if n % log_every == 0 or n == steps_max:
            K, U = sim.energies()
            elong = float(np.mean(sim.y[right, 0]) - np.mean(sim.y[left, 0]))
            strain = (elong - Lx) / Lx
            hist.append({"step": n, "t": n * dt, "sigma_applied": sig, "strain": strain,
                         "K": K, "U": U, "Ediss": sim.E_diss, "W": sim.W_ext,
                         "damaged": int(np.sum(sim.active & (sim.damage > 0.0))),
                         "failed": int(np.sum(sim.active & (sim.damage >= 0.999)))})
    K, U = sim.energies()
    drift = sim.W_ext - (K - K0) - (U - U0) - sim.E_diss
    new_failed = sim.active & (sim.damage >= 0.999)
    cen = sim.coords_centroids()
    if A_nominal_override is not None:
        A_nom = A_nominal_override
    elif notch is not None:
        seglen = float(np.linalg.norm(np.asarray(notch["p1"]) - np.asarray(notch["p0"])))
        # nominal ligament: for vertical notch from top to tip use distance tip->bottom
        ytip = min(notch["p0"][1], notch["p1"][1])
        A_nom = max(abs(ytip - y0), 1e-12) * thickness
    else:
        A_nom = Ly * thickness
    res = {"h": mesh["h"], "dt": dt, "steps": n, "n_nodes": sim.N, "dof": 2 * sim.N,
           "n_elem": sim.ne, "active_elem": int(np.sum(sim.active)),
           "K": K, "U": U, "K0": K0, "U0": U0, "E_diss": sim.E_diss,
           "W_ext": sim.W_ext, "drift": drift,
           "drift_rel": drift / max(abs(sim.W_ext), 1e-12),
           "sigma_max_Pa": sigma_max, "first_damage_step": first_damage_step,
           "failed_new_elements": int(np.sum(new_failed)),
           "failed_centroids": cen[new_failed].tolist(),
           "G_f_nominal_J_m2": sim.E_diss / A_nom if np.any(new_failed) else 0.0,
           "A_nominal_m2": A_nom,
           "max_strain": max([h["strain"] for h in hist], default=0.0),
           "history": hist, "eps0": sim.eps0, "epsc": sim.epsc,
           "epsc_legacy": sim.epsc_legacy, "epsc_r": sim.epsc_r,
           "epsc_R": sim.epsc_R, "epsc_intrinsic_ratio": sim.epsc_intrinsic_ratio,
           "epsc_formula": sim.epsc_formula,
           "momentum_final": (sim.m[:, None] * sim.v).sum(axis=0).tolist()}
    return res, sim
