"""Corrected SPH candidate (PROPOSED_ADAPTER, offline CPU prototype).

Baseline-compatible attributes for reuse of RD-1 contact/SWE/adaptive tooling.
Internals use cm/cm-s, kg, Pa (as WaterSphCore); metrics report SI.

Corrections vs RD-1 WaterSphCore:
- cubic B-spline kernel h=dx, support 2h (option poly6 baseline)
- Tait B=45000 Pa, no-tension P>=0 (options B, no_tension)
- standard symmetric variational pressure force (option r0 baseline)
- Monaghan artificial viscosity (option lump baseline/off)
- static ghost boundary particles (option hydrostatic pressure extrapolation or fixed lattice)
- local per-substep CFL with ratio audit
- complete periodic-image neighbor list via KD-tree + unique image pairs, verified vs brute force
- hydrostatic-consistent spacing initializer (aw2.init)
"""
from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Optional

import numpy as np
try:
    from scipy.spatial import cKDTree
except Exception:  # pragma: no cover
    cKDTree = None

KINDA = 1.0e-4
M5_TO_CM5 = 1.0e10


def poly6_w(dist, h_support):
    d = np.asarray(dist, dtype=float)
    H = np.asarray(h_support, dtype=float)
    t = 315.0 / (64.0 * math.pi * np.power(H, 9.0))
    q = np.maximum(H * H - d * d, 0.0)
    return np.where((d >= 0.0) & (d < H), t * q * q * q, 0.0)


def poly6_grad(diff, h_support):
    d = np.sqrt(np.sum(diff * diff, axis=-1))
    H = np.asarray(h_support, dtype=float)
    t = -945.0 / (32.0 * math.pi * np.power(H, 9.0))
    q = np.maximum(H * H - d * d, 0.0)
    coeff = t * q * q
    return diff * coeff[..., None]


def cubic_w(dist, h):
    """3-D cubic B-spline, smoothing length h, support 2h, integral 1."""
    q = np.asarray(dist, dtype=float) / np.asarray(h, dtype=float)
    hh = np.asarray(h, dtype=float)
    shape = np.broadcast(q, hh).shape
    qb = np.broadcast_to(q, shape)
    hb = np.broadcast_to(hh, shape)
    qsafe = np.where(np.isfinite(qb), qb, 2.0)
    m1 = (qb >= 0.0) & (qb < 1.0)
    m2 = (qb >= 1.0) & (qb < 2.0)
    out = np.where(m1, 1.0 - 1.5 * qsafe ** 2 + 0.75 * qsafe ** 3, 0.0)
    out = np.where(m2, 0.25 * (2.0 - qsafe) ** 3, out)
    return out / (math.pi * hb ** 3)


def cubic_grad(diff, h):
    """Gradient wrt particle i of cubic spline: (dW/dr) * diff/r (cm^-4)."""
    r = np.sqrt(np.sum(diff * diff, axis=-1))
    hh = np.asarray(h, dtype=float)
    q = r / hh
    out = np.zeros_like(r)
    r_safe = np.maximum(r, 1e-30)
    m1 = (q > 1e-12) & (q < 1.0)
    m2 = (q >= 1.0) & (q < 2.0)
    out = np.where(m1, (-3.0 * q + 2.25 * q ** 2) / (math.pi * hh ** 4 * r_safe), out)
    out = np.where(m2, (-0.75 * (2.0 - q) ** 2) / (math.pi * hh ** 4 * r_safe), out)
    return diff * out[..., None]


def tait_p(rho, rho0, B, gamma):
    r = np.maximum(rho, KINDA)
    return B * (np.power(r / rho0, gamma) - 1.0)


def tait_u_specific(rho, rho0, B, gamma, no_tension=True):
    s = np.maximum(np.asarray(rho, dtype=float) / rho0, 1e-9)
    u = (B / rho0) * ((np.power(s, gamma - 1.0) - 1.0) / (gamma - 1.0) + 1.0 / s - 1.0)
    if no_tension:
        u = np.where(s >= 1.0, u, 0.0)
    return u


@dataclass
class Sph2Params:
    rho0: float = 1000.0
    B: float = 45000.0
    gamma: float = 7.0
    gravity_cm_s2: float = 980.0
    dx_cm: float = 2.0
    kernel: str = "cubic"            # cubic | poly6
    no_tension: bool = True
    force_form: str = "standard"     # standard | r0
    viscosity_mode: str = "monaghan" # monaghan | lump | off
    alpha: float = 0.05
    eps_visc: float = 0.01
    lump_mu: float = 0.018
    integrator: str = "euler"        # euler | verlet
    cfl_mode: str = "local"          # local | global
    cfl_coeff: float = 0.4
    ghost_mode: str = "hydrostatic"  # hydrostatic | mirror | fixed | off
    wall_safety: bool = True
    precision: str = "f64"           # f64 | f32
    neighbor_mode: str = "kdtree"    # kdtree | brute
    # mutation flags (Gate F only; default OFF)
    mut_wrong_pressure_sign: bool = False
    mut_skip_pair: bool = False
    mut_wrong_h: bool = False
    mut_wrong_hdx: bool = False
    mut_bc_error: bool = False
    mut_mass_loss: bool = False
    mut_cfl_broken: bool = False
    mut_hidden_clamp: bool = False


class Sph2Core:
    def __init__(self, params: Optional[Sph2Params] = None):
        self.p = params or Sph2Params()
        self.dtype = np.float32 if self.p.precision == "f32" else np.float64
        self.pos = np.zeros((0, 3), dtype=self.dtype)
        self.vel = np.zeros((0, 3), dtype=self.dtype)
        self.mass = np.zeros(0, dtype=self.dtype)
        self.radius = np.zeros(0, dtype=self.dtype)  # smoothing length h
        self.density = np.zeros(0, dtype=self.dtype)
        self.pressure = np.zeros(0, dtype=self.dtype)
        self.temp = np.zeros(0, dtype=self.dtype)
        self.ids = np.zeros(0, dtype=np.int64)
        self.next_id = 1
        self.has_boundary = False
        self.lo = np.zeros(3, dtype=float)
        self.hi = np.zeros(3, dtype=float)
        self.faces = []
        self.x_periodic = 0.0
        self.y_periodic = 0.0
        self.z_periodic = 0.0
        self.wall_impulse = np.zeros(3, dtype=float)
        self.wall_hits = 0
        self.wall_safety_corrections = 0
        self.dissipation_j = 0.0
        self.last_accel = np.zeros((0, 3))
        self.last_substeps = 0
        self.cfl_max_ratio = 0.0
        self.cfl_ratios = []
        self.gpos = np.zeros((0, 3)); self.gvel = np.zeros((0, 3))
        self.gmass = np.zeros(0); self.gradius = np.zeros(0)
        self.gdensity = np.zeros(0); self.gpressure = np.zeros(0)
        self.gparent = np.zeros(0, dtype=int)
        self.n_ghosts = 0
        self.pair_count = 0
        self.ghost_pair_count = 0
        self.ledger = []
        self._wall_initialized = False
        self._wall_pos = np.zeros((0, 3)); self._wall_mass = np.zeros(0); self._wall_radius = np.zeros(0)
        self._pairs_ready = False
        self._ff_ij = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        self._fg_ig = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        self._ghost_acc = np.zeros((0, 3))
        self._visc_diss_power = 0.0

    @property
    def n(self) -> int:
        return int(self.pos.shape[0])

    @property
    def h(self) -> np.ndarray:
        if self.p.mut_wrong_h or self.p.mut_wrong_hdx:
            return self.radius * 2.0
        return self.radius

    @property
    def support(self) -> np.ndarray:
        return 2.0 * self.h

    def add_particle(self, pos, vel, mass, radius=None, temp=293.15) -> int:
        r = self.p.dx_cm if radius is None else radius
        self.pos = np.vstack([self.pos, np.asarray(pos, dtype=float)[None, :].astype(self.dtype)])
        self.vel = np.vstack([self.vel, np.asarray(vel, dtype=float)[None, :].astype(self.dtype)])
        self.mass = np.append(self.mass, self.dtype(mass))
        self.radius = np.append(self.radius, self.dtype(r))
        self.density = np.append(self.density, self.dtype(self.p.rho0))
        self.pressure = np.append(self.pressure, self.dtype(0.0))
        self.temp = np.append(self.temp, self.dtype(temp))
        self.ids = np.append(self.ids, self.next_id)
        self.next_id += 1
        return self.n - 1

    def add_lattice_block(self, origin_xyz, nx, ny, nz, dx_cm, vel=(0, 0, 0), rho0=None):
        rho = self.p.rho0 if rho0 is None else rho0
        m = rho * dx_cm ** 3 * 1e-6
        o = np.asarray(origin_xyz, dtype=float)
        for k in range(nz):
            for j in range(ny):
                for i in range(nx):
                    self.add_particle(o + np.array([i, j, k]) * dx_cm, vel, m, radius=dx_cm)
        return self.n

    def set_boundary(self, lo, hi, faces=None):
        self.lo = np.asarray(lo, dtype=float)
        self.hi = np.asarray(hi, dtype=float)
        self.has_boundary = True
        self.faces = list(faces) if faces is not None else ["xlo", "xhi", "ylo", "yhi", "zlo", "zhi"]

    def _planes(self):
        planes = []
        if "xlo" in self.faces: planes.append((0, float(self.lo[0]), +1.0, "xlo"))
        if "xhi" in self.faces: planes.append((0, float(self.hi[0]), -1.0, "xhi"))
        if "ylo" in self.faces: planes.append((1, float(self.lo[1]), +1.0, "ylo"))
        if "yhi" in self.faces: planes.append((1, float(self.hi[1]), -1.0, "yhi"))
        if "zlo" in self.faces: planes.append((2, float(self.lo[2]), +1.0, "zlo"))
        if "zhi" in self.faces: planes.append((2, float(self.hi[2]), -1.0, "zhi"))
        return planes

    def _copy_shifts(self):
        sx = (-self.x_periodic, 0.0, self.x_periodic) if self.x_periodic > 0 else (0.0,)
        sy = (-self.y_periodic, 0.0, self.y_periodic) if self.y_periodic > 0 else (0.0,)
        sz = (-self.z_periodic, 0.0, self.z_periodic) if self.z_periodic > 0 else (0.0,)
        return [(a, b, c) for a in sx for b in sy for c in sz]

    def _fold_periodic(self, coords):
        out = coords.copy()
        if self.x_periodic > 0: out[:, 0] = np.mod(out[:, 0], self.x_periodic)
        if self.y_periodic > 0: out[:, 1] = np.mod(out[:, 1], self.y_periodic)
        if self.z_periodic > 0: out[:, 2] = np.mod(out[:, 2], self.z_periodic)
        return out

    def _kernel_w(self, dist, h):
        if self.p.kernel == "cubic":
            return cubic_w(dist, h)
        return poly6_w(dist, 2.0 * h)

    def _kernel_grad(self, diff, h):
        if self.p.kernel == "cubic":
            return cubic_grad(diff, h)
        return poly6_grad(diff, 2.0 * h)

    # --- ghosts / wall particles -------------------------------------------
    def _init_fixed_walls(self):
        pos = self.pos.astype(float)
        H = self.support.astype(float)
        n = self.n
        planes = self._planes()
        dist_p = np.full((n, len(planes)), np.inf)
        for pi, (ax, val, nrm, name) in enumerate(planes):
            dist_p[:, pi] = nrm * (pos[:, ax] - val)
        wp = []; wm = []; wr = []
        for i in range(n):
            near = [pi for pi in range(len(planes)) if dist_p[i, pi] < H[i] + 1e-9]
            if not near:
                continue
            subsets = [[pi] for pi in near] + [[a, b] for idx, a in enumerate(near) for b in near[idx + 1:]]
            for sub in subsets:
                gp = pos[i].copy()
                for pi in sub:
                    ax, val, nrm, name = planes[pi]
                    gp[ax] = 2.0 * val - gp[ax]
                wp.append(gp); wm.append(float(self.mass[i])); wr.append(float(self.h[i]))
        self._wall_pos = np.asarray(wp, dtype=float) if wp else np.zeros((0, 3))
        self._wall_mass = np.asarray(wm, dtype=float) if wm else np.zeros(0)
        self._wall_radius = np.asarray(wr, dtype=float) if wr else np.zeros(0)
        self._wall_initialized = True

    def _build_ghosts(self):
        if (not self.has_boundary) or self.p.ghost_mode == "off" or self.n == 0 or self.p.mut_bc_error:
            self.gpos = np.zeros((0, 3)); self.gvel = np.zeros((0, 3))
            self.gmass = np.zeros(0); self.gradius = np.zeros(0)
            self.gdensity = np.zeros(0); self.gpressure = np.zeros(0)
            self.gparent = np.zeros(0, dtype=int); self.n_ghosts = 0
            return
        if self.p.ghost_mode == "fixed":
            if not self._wall_initialized:
                self._init_fixed_walls()
            self.gpos = self._wall_pos
            self.gvel = np.zeros_like(self._wall_pos)
            self.gmass = self._wall_mass
            self.gradius = self._wall_radius
            self.gparent = np.zeros(len(self._wall_pos), dtype=int)
            self.n_ghosts = len(self._wall_pos)
            return
        pos = self.pos.astype(float)
        H = self.support
        n = self.n
        planes = self._planes()
        gpos = []; gvel = []; gmass = []; gradius = []; gparent = []
        dist_p = np.full((n, len(planes)), np.inf)
        for pi, (ax, val, nrm, name) in enumerate(planes):
            dist_p[:, pi] = nrm * (pos[:, ax] - val)
        for i in range(n):
            near = [pi for pi in range(len(planes)) if dist_p[i, pi] < H[i] + 1e-9]
            if not near:
                continue
            subsets = [[pi] for pi in near] + [[a, b] for idx, a in enumerate(near) for b in near[idx + 1:]]
            for sub in subsets:
                gp = pos[i].copy(); gv = self.vel[i].astype(float).copy()
                for pi in sub:
                    ax, val, nrm, name = planes[pi]
                    gp[ax] = 2.0 * val - gp[ax]
                    gv[ax] = -gv[ax]
                gpos.append(gp); gvel.append(gv); gmass.append(float(self.mass[i]))
                gradius.append(float(self.h[i])); gparent.append(i)
        if gpos:
            self.gpos = np.asarray(gpos, dtype=float); self.gvel = np.asarray(gvel, dtype=float)
            self.gmass = np.asarray(gmass, dtype=float); self.gradius = np.asarray(gradius, dtype=float)
            self.gparent = np.asarray(gparent, dtype=int); self.n_ghosts = len(gpos)
        else:
            self.gpos = np.zeros((0, 3)); self.gvel = np.zeros((0, 3))
            self.gmass = np.zeros(0); self.gradius = np.zeros(0); self.gparent = np.zeros(0, dtype=int)
            self.n_ghosts = 0

    # --- neighbor pairs -----------------------------------------------------
    def _build_neighbor_pairs(self):
        n = self.n
        pos = self._fold_periodic(self.pos.astype(float))
        shifts = self._copy_shifts()
        if self.p.neighbor_mode == "brute":
            self._build_brute_pairs(pos, shifts)
            return
        fcoords = []; forig = []
        for s in shifts:
            fcoords.append(pos + np.asarray(s, dtype=float)[None, :])
            forig.append(np.arange(n))
        fcoords = np.vstack(fcoords) if fcoords else np.zeros((0, 3))
        forig = np.concatenate(forig) if forig else np.zeros(0, dtype=int)
        nf = len(forig)
        if self.n_ghosts > 0:
            gpos = self._fold_periodic(self.gpos.astype(float))
            gcoords = []; gorig = []
            for s in shifts:
                gcoords.append(gpos + np.asarray(s, dtype=float)[None, :])
                gorig.append(np.arange(self.n_ghosts))
            gcoords = np.vstack(gcoords) if gcoords else np.zeros((0, 3))
            gorig = np.concatenate(gorig) if gorig else np.zeros(0, dtype=int)
        else:
            gcoords = np.zeros((0, 3)); gorig = np.zeros(0, dtype=int)
        ng = len(gorig)
        combined = np.vstack([fcoords, gcoords]) if ng > 0 else fcoords
        tags = np.concatenate([np.zeros(nf, dtype=int), np.ones(ng, dtype=int)]) if ng > 0 else np.zeros(nf, dtype=int)
        rad = float(np.max(self.support)) + 1e-9
        pr = cKDTree(combined).query_pairs(r=rad, output_type="ndarray") if len(combined) > 1 else np.zeros((0, 2), dtype=int)
        if pr.size == 0:
            self._ff_ij = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
            self._fg_ig = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
            self._pairs_ready = True
            return
        a = pr[:, 0]; b = pr[:, 1]
        ta = tags[a]; tb = tags[b]
        diff_all = combined[a] - combined[b]
        mff = (ta == 0) & (tb == 0)
        if np.any(mff):
            aa = a[mff]; bb = b[mff]
            ii = forig[aa]; jj = forig[bb]; dd = diff_all[mff]
            swap = ii > jj
            i2 = np.where(swap, jj, ii); j2 = np.where(swap, ii, jj)
            d2 = np.where(swap[:, None], -dd, dd)
            d2 = np.round(d2, 9)
            rows = np.column_stack([i2.astype(float), j2.astype(float), d2])
            rows = np.unique(rows, axis=0)
            # self-image rows: expanded-copy pairs give one orientation only; add mirror image
            selfm = rows[:, 0] == rows[:, 1]
            if np.any(selfm):
                mir = rows[selfm].copy()
                mir[:, 2:5] = -mir[:, 2:5]
                rows = np.vstack([rows, mir])
                rows = np.unique(rows, axis=0)
            nz = ~((rows[:, 0] == rows[:, 1]) & (np.abs(rows[:, 2:5]).sum(axis=1) < 1e-12))
            rows = rows[nz]
            self._ff_ij = (rows[:, 0].astype(int), rows[:, 1].astype(int), rows[:, 2:5])
        else:
            self._ff_ij = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        mfg = ((ta == 0) & (tb == 1)) | ((ta == 1) & (tb == 0))
        if np.any(mfg):
            aa = a[mfg]; bb = b[mfg]
            f_first = ta[mfg] == 0
            f_idx = np.where(f_first, aa, bb)
            g_idx = np.where(f_first, bb, aa)
            fi = forig[f_idx]
            gi = gorig[g_idx - nf]
            dd = np.where(f_first[:, None], diff_all[mfg], -diff_all[mfg])
            dd = np.round(dd, 9)
            rows = np.column_stack([fi.astype(float), gi.astype(float), dd])
            rows = np.unique(rows, axis=0)
            self._fg_ig = (rows[:, 0].astype(int), rows[:, 1].astype(int), rows[:, 2:5])
        else:
            self._fg_ig = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        self._pairs_ready = True

    def _build_brute_pairs(self, pos, shifts):
        """Dense brute-force unique image pairs (for neighbor completeness audit)."""
        n = self.n
        iu, ju = np.triu_indices(n, k=0)
        rows = []
        # fluid-fluid over image shifts relative to min-image; use copy-shift expanded exact
        # direct enumeration of periodic images m=-2..2 via expanded copies
        csh = self._copy_shifts()
        fcoords = []; forig = []
        for s in csh:
            fcoords.append(pos + np.asarray(s, dtype=float)[None, :]); forig.append(np.arange(n))
        fc = np.vstack(fcoords); fo = np.concatenate(forig)
        rad = float(np.max(self.support)) + 1e-9
        for a in range(len(fc)):
            dd = fc[a] - fc  # (N,3)
            dist = np.sqrt(np.sum(dd * dd, axis=1))
            m = (dist > 0.0) & (dist <= rad)
            if not np.any(m):
                continue
            idx = np.where(m)[0]
            for b in idx:
                if b <= a:
                    continue
                ii = int(fo[a]); jj = int(fo[b]); d = dd[b]
                if ii > jj:
                    ii, jj = jj, ii; d = -d
                if ii == jj and np.abs(d).sum() < 1e-12:
                    continue
                rows.append((ii, jj, round(float(d[0]), 9), round(float(d[1]), 9), round(float(d[2]), 9)))
        if rows:
            r = np.unique(np.asarray(rows, dtype=float), axis=0)
            selfm = r[:, 0] == r[:, 1]
            if np.any(selfm):
                mir = r[selfm].copy(); mir[:, 2:5] = -mir[:, 2:5]
                r = np.unique(np.vstack([r, mir]), axis=0)
            self._ff_ij = (r[:, 0].astype(int), r[:, 1].astype(int), r[:, 2:5])
        else:
            self._ff_ij = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        # fluid-ghost
        if self.n_ghosts > 0:
            gp = self._fold_periodic(self.gpos.astype(float))
            rows = []
            gcoords = []; gorig = []
            for s in csh:
                gcoords.append(gp + np.asarray(s, dtype=float)[None, :]); gorig.append(np.arange(self.n_ghosts))
            gc = np.vstack(gcoords); go = np.concatenate(gorig)
            for i in range(n):
                dd = pos[i] - gc  # (ng,3)
                dist = np.sqrt(np.sum(dd * dd, axis=1))
                for b in np.where((dist > 0.0) & (dist <= rad))[0]:
                    rows.append((i, int(go[b]), round(float(dd[b, 0]), 9), round(float(dd[b, 1]), 9), round(float(dd[b, 2]), 9)))
            if rows:
                r = np.unique(np.asarray(rows, dtype=float), axis=0)
                self._fg_ig = (r[:, 0].astype(int), r[:, 1].astype(int), r[:, 2:5])
            else:
                self._fg_ig = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        else:
            self._fg_ig = (np.zeros(0, dtype=int), np.zeros(0, dtype=int), np.zeros((0, 3)))
        self._pairs_ready = True

    # --- density/pressure ---------------------------------------------------
    def _fixed_wall_density(self, pos, mass, h):
        gpos = self._fold_periodic(self.gpos.astype(float))
        gh = self.gradius.astype(float)
        gm = self.gmass.astype(float)
        rho_g_cm3 = gm * self._kernel_w(np.zeros(self.n_ghosts), gh)
        # periodic image range m=-2..2 via brute matrix over copies (small wall count)
        csh = self._copy_shifts()
        # fluid-fluid-like interactions between wall copies and fluid/wall folded
        pfold = self._fold_periodic(pos.astype(float))
        for s in csh:
            sv = np.asarray(s, dtype=float)[None, None, :]
            ww = np.sqrt(np.sum((gpos[:, None, :] - (gpos[None, :, :] + sv)) ** 2, axis=2))
            # only accept raw shifts that are physical images: fold base differences instead
        # use dense min-image with complete shift range ±2P
        sx = (-2*self.x_periodic, -self.x_periodic, 0.0, self.x_periodic, 2*self.x_periodic) if self.x_periodic > 0 else (0.0,)
        sy = (-2*self.y_periodic, -self.y_periodic, 0.0, self.y_periodic, 2*self.y_periodic) if self.y_periodic > 0 else (0.0,)
        sz = (-2*self.z_periodic, -self.z_periodic, 0.0, self.z_periodic, 2*self.z_periodic) if self.z_periodic > 0 else (0.0,)
        shifts = [(a, b, c) for a in sx for b in sy for c in sz]
        wwbase = self._min_image(gpos[:, None, :] - gpos[None, :, :])
        wfbase = self._min_image(gpos[:, None, :] - pfold[None, :, :])
        rho_g_cm3 = gm * self._kernel_w(np.zeros(self.n_ghosts), gh)
        for sh in shifts:
            sv = np.asarray(sh, dtype=float)[None, None, :]
            dw = np.sqrt(np.sum((wwbase + sv) ** 2, axis=2))
            if sh == (0.0, 0.0, 0.0):
                np.fill_diagonal(dw, np.inf)
            rho_g_cm3 += self._kernel_w(dw, gh[None, :]) @ gm
            df = np.sqrt(np.sum((wfbase + sv) ** 2, axis=2))
            rho_g_cm3 += self._kernel_w(df, h[None, :]) @ mass
        return rho_g_cm3 * 1e6

    def _min_image(self, diff):
        out = diff.copy()
        if self.x_periodic > 0: out[..., 0] -= self.x_periodic * np.round(out[..., 0] / self.x_periodic)
        if self.y_periodic > 0: out[..., 1] -= self.y_periodic * np.round(out[..., 1] / self.y_periodic)
        if self.z_periodic > 0: out[..., 2] -= self.z_periodic * np.round(out[..., 2] / self.z_periodic)
        return out

    def compute_density_pressure(self):
        n = self.n
        if n == 0:
            return
        self._build_ghosts()
        self._build_neighbor_pairs()
        h = self.h.astype(float)
        if n > 1 and float(np.max(h) - np.min(h)) > 1e-12:
            raise ValueError("MIXED_RESOLUTION_UNSUPPORTED")
        mass = self.mass.astype(float)
        rho_cm3 = mass * self._kernel_w(np.zeros(n), h)
        ii, jj, diff = self._ff_ij
        if len(ii):
            r = np.sqrt(np.sum(diff * diff, axis=1))
            sup = 2.0 * np.maximum(h[ii], h[jj])
            m = r < sup + 1e-12
            ii = ii[m]; jj = jj[m]; r = r[m]; diff = diff[m]
            # density uses neighbour h_j (uniform h in candidate; complete mixed-h refused elsewhere)
            if np.any(ii == jj):
                selfm = ii == jj
                np.add.at(rho_cm3, ii[selfm], mass[jj[selfm]] * self._kernel_w(r[selfm], h[jj[selfm]]))
                ni = ~selfm
            else:
                ni = np.ones(len(ii), dtype=bool)
            if np.any(ni):
                i2 = ii[ni]; j2 = jj[ni]; r2 = r[ni]
                np.add.at(rho_cm3, i2, mass[j2] * self._kernel_w(r2, h[j2]))
                np.add.at(rho_cm3, j2, mass[i2] * self._kernel_w(r2, h[i2]))
        if self.n_ghosts > 0:
            fi, gi, fdiff = self._fg_ig
            if len(fi):
                rg = np.sqrt(np.sum(fdiff * fdiff, axis=1))
                gm = self.gmass.astype(float); gh = self.gradius.astype(float)
                mm = rg < 2.0 * np.maximum(h[fi], gh[gi]) + 1e-12
                np.add.at(rho_cm3, fi[mm], gm[gi[mm]] * self._kernel_w(rg[mm], gh[gi[mm]]))
        rho = rho_cm3 * 1e6
        if self.p.precision == "f32":
            rho = rho.astype(np.float32).astype(float)
        self.density = rho.astype(self.dtype)
        P = tait_p(rho, self.p.rho0, self.p.B, self.p.gamma)
        if self.p.no_tension:
            P = np.maximum(P, 0.0)
        if self.p.mut_wrong_pressure_sign:
            P = -P
        self.pressure = P.astype(self.dtype)
        if self.n_ghosts > 0:
            if self.p.ghost_mode == "fixed":
                rho_g = self._fixed_wall_density(self.pos, mass, h)
                self.gdensity = rho_g
                Pg = tait_p(rho_g, self.p.rho0, self.p.B, self.p.gamma)
                if self.p.no_tension:
                    Pg = np.maximum(Pg, 0.0)
                if self.p.mut_wrong_pressure_sign:
                    Pg = -Pg
                self.gpressure = Pg.astype(float)
            else:
                par = self.gparent
                self.gdensity = self.density[par].astype(float)
                Ppar = self.pressure[par].astype(float)
                rhopar = self.density[par].astype(float)
                if self.p.ghost_mode == "hydrostatic":
                    gvec = np.array([0.0, 0.0, -float(self.p.gravity_cm_s2)])
                    dpos = self.gpos - self.pos.astype(float)[par]
                    Pg = Ppar + rhopar * (dpos @ gvec) * 1e-4
                    Pg = np.maximum(Pg, 0.0)
                else:
                    Pg = Ppar.copy()
                if self.p.no_tension:
                    Pg = np.maximum(Pg, 0.0)
                if self.p.mut_wrong_pressure_sign:
                    Pg = -Pg
                self.gpressure = Pg.astype(float)
        self._pairs_ready = True

    # --- acceleration -------------------------------------------------------
    def compute_accel(self):
        n = self.n
        if n == 0:
            return np.zeros((0, 3))
        if not self._pairs_ready:
            self._build_ghosts()
            self._build_neighbor_pairs()
        pos = self.pos.astype(float)
        vel = self.vel.astype(float)
        mass = self.mass.astype(float)
        h = self.h.astype(float)
        rho = self.density.astype(float)
        P = self.pressure.astype(float)
        acc = np.zeros((n, 3))
        acc[:, 2] = -float(self.p.gravity_cm_s2)
        visc_diss = 0.0
        self.pair_count = 0
        self.ghost_pair_count = 0
        c0 = math.sqrt(self.p.gamma * self.p.B / self.p.rho0) * 100.0 if self.p.B > 0 else 0.0
        ii, jj, diff = self._ff_ij
        if len(ii):
            r = np.sqrt(np.sum(diff * diff, axis=1))
            sup = 2.0 * np.maximum(h[ii], h[jj])
            mask = (ii != jj) & (r > KINDA) & (r < sup)
            if self.p.mut_skip_pair:
                mask = mask & ((ii % 2) == 1)
            if np.any(mask):
                ii = ii[mask]; jj = jj[mask]; sd = diff[mask]
                sdist = r[mask]; sph = np.maximum(h[ii], h[jj])
                self.pair_count += int(len(ii))
                grad = self._kernel_grad(sd, sph)
                if self.p.force_form == "standard":
                    POverRho = (P[ii] / rho[ii] ** 2 + P[jj] / rho[jj] ** 2) * M5_TO_CM5
                else:
                    POverRho = (P[ii] + P[jj]) / (rho[ii] * rho[jj]) * M5_TO_CM5
                Pvisc = np.zeros(len(ii))
                if self.p.viscosity_mode == "monaghan" and self.p.alpha > 0:
                    ci = c0 * (rho[ii] / self.p.rho0) ** 3
                    cj = c0 * (rho[jj] / self.p.rho0) ** 3
                    cbar = 0.5 * (ci + cj); rhobar = 0.5 * (rho[ii] + rho[jj])
                    vs = vel[ii] - vel[jj]
                    vdotr = np.sum(vs * sd, axis=1)
                    eps2 = (self.p.eps_visc ** 2) * (sph ** 2)
                    # cm-unit Monaghan term to cm5/(kg s2) scale: factor 1e6
                    Pi = np.where(vdotr < 0.0,
                                  -self.p.alpha * cbar * sph * vdotr / (rhobar * (sdist * sdist + eps2)) * 1.0e6,
                                  0.0)
                    POverRho = POverRho + Pi
                    Pvisc = Pi
                    pi_vec = -(mass[ii] * mass[jj] * Pi)[:, None] * grad
                    power = np.sum(pi_vec * vs, axis=1) * 1e-4  # J/s
                    visc_diss += float(-np.sum(np.minimum(power, 0.0)))
                ci_vec = -mass[jj] * POverRho
                cj_vec = +mass[ii] * POverRho
                contrib_i = ci_vec[:, None] * grad
                contrib_j = cj_vec[:, None] * grad
                if self.p.mut_wrong_pressure_sign:
                    contrib_i = -contrib_i; contrib_j = -contrib_j
                for ax in range(3):
                    acc[:, ax] += np.bincount(ii, weights=contrib_i[:, ax], minlength=n)
                    acc[:, ax] += np.bincount(jj, weights=contrib_j[:, ax], minlength=n)
                if self.p.viscosity_mode == "lump" and self.p.lump_mu > 0:
                    w = self._kernel_w(sdist, sph)
                    rel = vel[jj] - vel[ii]
                    damp = (self.p.lump_mu * 10.0 * w)[:, None] * rel
                    for ax in range(3):
                        acc[:, ax] += np.bincount(ii, weights=damp[:, ax] / np.maximum(mass[ii], KINDA), minlength=n)
                        acc[:, ax] -= np.bincount(jj, weights=damp[:, ax] / np.maximum(mass[jj], KINDA), minlength=n)
        ghost_acc = np.zeros((n, 3))
        if self.n_ghosts > 0:
            fi, gi, fdiff = self._fg_ig
            if len(fi):
                rg = np.sqrt(np.sum(fdiff * fdiff, axis=1))
                gh = self.gradius.astype(float); gm = self.gmass.astype(float)
                mask = (rg > KINDA) & (rg < 2.0 * np.maximum(h[fi], gh[gi]))
                if self.p.mut_skip_pair:
                    mask = mask & ((fi % 2) == 1)
                if np.any(mask):
                    fi = fi[mask]; gi = gi[mask]; sd = fdiff[mask]; sdist = rg[mask]
                    sph = np.maximum(h[fi], gh[gi])
                    grad = self._kernel_grad(sd, sph)
                    rho_i = rho[fi]; rho_g = self.gdensity[gi]
                    P_i = P[fi]; P_g = self.gpressure[gi]
                    if self.p.force_form == "standard":
                        PO = (P_i / rho_i ** 2 + P_g / rho_g ** 2) * M5_TO_CM5
                    else:
                        PO = (P_i + P_g) / (rho_i * rho_g) * M5_TO_CM5
                    if self.p.viscosity_mode == "monaghan" and self.p.alpha > 0:
                        ci = c0 * (rho_i / self.p.rho0) ** 3
                        cg = c0 * (rho_g / self.p.rho0) ** 3
                        cbar = 0.5 * (ci + cg); rhobar = 0.5 * (rho_i + rho_g)
                        vij = vel[fi] - self.gvel[gi].astype(float)
                        vdotr = np.sum(vij * sd, axis=1)
                        eps2 = (self.p.eps_visc ** 2) * (sph ** 2)
                        Pi = np.where(vdotr < 0.0,
                                      -self.p.alpha * cbar * sph * vdotr / (rhobar * (sdist * sdist + eps2)) * 1.0e6,
                                      0.0)
                        PO = PO + Pi
                        # wall viscous dissipation
                        pi_vec = -(mass[fi] * gm[gi] * Pi)[:, None] * grad
                        power = np.sum(pi_vec * vij, axis=1) * 1e-4  # J/s
                        visc_diss += float(-np.sum(np.minimum(power, 0.0)))
                    contrib = (-gm[gi] * PO)[:, None] * grad
                    if self.p.mut_wrong_pressure_sign:
                        contrib = -contrib
                    self.ghost_pair_count += int(len(fi))
                    for ax in range(3):
                        gp = np.bincount(fi, weights=contrib[:, ax], minlength=n)
                        ghost_acc[:, ax] += gp
                        acc[:, ax] += gp
        self._ghost_acc = ghost_acc
        if self.p.mut_hidden_clamp:
            speed = np.sqrt(np.sum(vel * vel, axis=1))
            lim = 50.0
            scale = np.where(speed > lim, lim / np.maximum(speed, 1e-30), 1.0)
            acc = acc * scale[:, None]
        self.last_accel = acc
        self._visc_diss_power = visc_diss
        return acc

    def _after_integrate(self, dt: float):
        self.dissipation_j += float(self._visc_diss_power) * dt
        if self._ghost_acc.shape[0] == self.n and self.n > 0:
            self.wall_impulse += -np.sum(self.mass[:, None].astype(float) * self._ghost_acc, axis=0) * dt
        self._pairs_ready = False

    def forces(self, dt_s: float):
        if self.n == 0:
            return
        dt = dt_s * (1.0 if not self.p.mut_cfl_broken else 2.0)
        acc = self.compute_accel()
        self.vel = (self.vel.astype(float) + acc * dt).astype(self.dtype)
        self.pos = (self.pos.astype(float) + self.vel.astype(float) * dt).astype(self.dtype)
        self._after_integrate(dt)
        self._wrap_periodic()

    def _wrap_periodic(self):
        if self.x_periodic > 0: self.pos[:, 0] = np.mod(self.pos[:, 0], self.x_periodic)
        if self.y_periodic > 0: self.pos[:, 1] = np.mod(self.pos[:, 1], self.y_periodic)
        if self.z_periodic > 0: self.pos[:, 2] = np.mod(self.pos[:, 2], self.z_periodic)

    def resolve_boundary(self):
        if not self.has_boundary or self.n == 0:
            return np.zeros(3)
        dp = np.zeros(3)
        if self.p.ghost_mode != "off" and not self.p.mut_bc_error:
            if self.p.wall_safety:
                for face in self.faces:
                    if face == "xlo":
                        m = self.pos[:, 0] < self.lo[0]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 0] = self.lo[0]
                            vneg = self.vel[m, 0] < 0
                            if np.any(vneg):
                                dp[0] += -float(np.sum(self.mass[m][vneg] * self.vel[m][vneg, 0]))
                                idx = np.where(m)[0][vneg]; self.vel[idx, 0] = 0.0
                    elif face == "xhi":
                        m = self.pos[:, 0] > self.hi[0]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 0] = self.hi[0]
                            vpos = self.vel[m, 0] > 0
                            if np.any(vpos):
                                dp[0] += -float(np.sum(self.mass[m][vpos] * self.vel[m][vpos, 0]))
                                idx = np.where(m)[0][vpos]; self.vel[idx, 0] = 0.0
                    elif face == "ylo":
                        m = self.pos[:, 1] < self.lo[1]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 1] = self.lo[1]
                            vneg = self.vel[m, 1] < 0
                            if np.any(vneg):
                                dp[1] += -float(np.sum(self.mass[m][vneg] * self.vel[m][vneg, 1]))
                                idx = np.where(m)[0][vneg]; self.vel[idx, 1] = 0.0
                    elif face == "yhi":
                        m = self.pos[:, 1] > self.hi[1]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 1] = self.hi[1]
                            vpos = self.vel[m, 1] > 0
                            if np.any(vpos):
                                dp[1] += -float(np.sum(self.mass[m][vpos] * self.vel[m][vpos, 1]))
                                idx = np.where(m)[0][vpos]; self.vel[idx, 1] = 0.0
                    elif face == "zlo":
                        m = self.pos[:, 2] < self.lo[2]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 2] = self.lo[2]
                            vneg = self.vel[m, 2] < 0
                            if np.any(vneg):
                                dp[2] += -float(np.sum(self.mass[m][vneg] * self.vel[m][vneg, 2]))
                                idx = np.where(m)[0][vneg]; self.vel[idx, 2] = 0.0
                    elif face == "zhi":
                        m = self.pos[:, 2] > self.hi[2]
                        if np.any(m):
                            self.wall_safety_corrections += int(np.sum(m))
                            self.pos[m, 2] = self.hi[2]
                            vpos = self.vel[m, 2] > 0
                            if np.any(vpos):
                                dp[2] += -float(np.sum(self.mass[m][vpos] * self.vel[m][vpos, 2]))
                                idx = np.where(m)[0][vpos]; self.vel[idx, 2] = 0.0
                self.wall_impulse += dp
                self.wall_hits += int(np.any(dp != 0.0))
                if np.any(dp != 0.0):
                    self._pairs_ready = False
            return dp
        # clamp fallback / mutated BC
        rest = 0.2; impact = 100.0
        for i in range(self.n):
            r = float(self.radius[i]) * 0.5
            for ax in range(3):
                if self.p.mut_bc_error and ax == 2:
                    continue
                if self.pos[i, ax] < self.lo[ax] + r:
                    self.pos[i, ax] = self.lo[ax] + r
                    if self.vel[i, ax] < 0:
                        self.wall_hits += 1; inc = -self.vel[i, ax]; v_old = self.vel[i, ax]
                        self.vel[i, ax] = inc * rest if inc >= impact else 0.0
                        dp[ax] += self.mass[i] * (v_old - self.vel[i, ax])
                if self.pos[i, ax] > self.hi[ax] - r:
                    self.pos[i, ax] = self.hi[ax] - r
                    if self.vel[i, ax] > 0:
                        self.wall_hits += 1; inc = self.vel[i, ax]; v_old = self.vel[i, ax]
                        self.vel[i, ax] = -inc * rest if inc >= impact else 0.0
                        dp[ax] += self.mass[i] * (v_old - self.vel[i, ax])
        self.wall_impulse += dp
        self._pairs_ready = False
        return dp

    # --- CFL ----------------------------------------------------------------
    def _local_cfl_limit(self) -> float:
        n = self.n
        if n == 0:
            return 0.01
        H = self.h.astype(float)
        if self.p.mut_wrong_hdx:
            H = H * 2.0
        rho = self.density.astype(float)
        c0 = math.sqrt(self.p.gamma * self.p.B / self.p.rho0) * 100.0 if self.p.B > 0 else 0.0
        c = c0 * (np.maximum(rho, self.p.rho0) / self.p.rho0) ** 3
        v = np.sqrt(np.sum(self.vel.astype(float) ** 2, axis=1))
        a = np.sqrt(np.sum(self.last_accel.astype(float) ** 2, axis=1)) if self.last_accel.shape[0] == n else np.zeros(n)
        dt_c = np.where(c > KINDA, self.p.cfl_coeff * H / np.maximum(c, KINDA), np.inf)
        dt_v = np.where(v > KINDA, self.p.cfl_coeff * H / np.maximum(v, KINDA), np.inf)
        dt_a = np.where(a > KINDA, np.sqrt(0.25 * H / np.maximum(a, KINDA)), np.inf)
        dt_i = np.minimum(np.minimum(dt_c, dt_v), dt_a)
        return float(np.min(dt_i)) if np.any(np.isfinite(dt_i)) else 0.01

    def _global_cfl_limit(self) -> float:
        if self.n == 0:
            return 0.01
        Hmax = float(np.max(self.h))
        rho_max = max(self.p.rho0, float(np.max(self.density)))
        c0 = math.sqrt(self.p.gamma * self.p.B / self.p.rho0) * 100.0 if self.p.B > 0 else 0.0
        c = c0 * (rho_max / self.p.rho0) ** 3
        vmax = float(np.max(np.sqrt(np.sum(self.vel.astype(float) ** 2, axis=1))))
        lim = 0.4 * Hmax / max(c, KINDA)
        if vmax > KINDA:
            lim = min(lim, 0.4 * Hmax / vmax)
        return max(lim, 1e-5)

    def compute_cfl_ratios(self, dt: float) -> dict:
        H = self.h.astype(float)
        rho = self.density.astype(float)
        c0 = math.sqrt(self.p.gamma * self.p.B / self.p.rho0) * 100.0 if self.p.B > 0 else 0.0
        c = c0 * (np.maximum(rho, self.p.rho0) / self.p.rho0) ** 3
        v = np.sqrt(np.sum(self.vel.astype(float) ** 2, axis=1))
        a = np.sqrt(np.sum(self.last_accel.astype(float) ** 2, axis=1)) if self.last_accel.shape[0] == self.n else np.zeros(self.n)
        rc = float(np.max(dt * c / (self.p.cfl_coeff * H))) if self.n else 0.0
        rv = float(np.max(dt * v / (self.p.cfl_coeff * H))) if self.n else 0.0
        ra = float(np.max(dt * a / (0.25 * H))) if self.n else 0.0
        return dict(acoustic=rc, convective=rv, accel=ra)

    def cfl_substeps(self, dt_s: float) -> int:
        if self.n == 0 or dt_s <= 0:
            return 1
        if self.density.shape[0] != self.n:
            self.compute_density_pressure()
        if not self._pairs_ready:
            self._build_ghosts(); self._build_neighbor_pairs()
        if self.last_accel.shape[0] != self.n:
            self.compute_accel()
        lim = self._local_cfl_limit() if self.p.cfl_mode == "local" else self._global_cfl_limit()
        return max(1, int(math.ceil(dt_s / max(lim, KINDA))))

    def step(self, dt_s: float, compute_cfl: bool = True):
        if self.n == 0:
            return
        remaining = float(dt_s)
        self.last_substeps = 0
        if self.last_accel.shape[0] != self.n:
            self.compute_density_pressure(); self.compute_accel(); self.last_accel = self.last_accel.copy()
        steps = 0
        while remaining > 1e-15:
            self.compute_density_pressure()
            if compute_cfl:
                lim = self._local_cfl_limit() if self.p.cfl_mode == "local" else self._global_cfl_limit()
                if self.p.mut_cfl_broken:
                    lim *= 3.0
                dt = min(remaining, lim)
            else:
                dt = remaining
            ratios = self.compute_cfl_ratios(dt)
            if ratios["acoustic"] > self.cfl_max_ratio:
                self.cfl_max_ratio = ratios["acoustic"]
            self.cfl_ratios.append((dt, ratios["acoustic"], ratios["convective"], ratios["accel"]))
            if self.p.integrator == "verlet":
                acc0 = self.compute_accel().copy()
                vel_half = self.vel.astype(float) + 0.5 * acc0 * dt
                self.pos = (self.pos.astype(float) + vel_half * dt).astype(self.dtype)
                self._pairs_ready = False
                self._wrap_periodic()
                self.compute_density_pressure()
                acc1 = self.compute_accel()
                self.vel = (vel_half + 0.5 * acc1 * dt).astype(self.dtype)
                self._after_integrate(dt)
                self._pairs_ready = False
            else:
                acc = self.compute_accel()
                self.vel = (self.vel.astype(float) + acc * dt).astype(self.dtype)
                self.pos = (self.pos.astype(float) + self.vel.astype(float) * dt).astype(self.dtype)
                self._after_integrate(dt)
                self._wrap_periodic()
            if self.has_boundary:
                self.resolve_boundary()
            if self.p.mut_mass_loss and steps == 0 and self.n > 5:
                keep = np.arange(self.n) != 0
                self.pos = self.pos[keep]; self.vel = self.vel[keep]
                self.mass = self.mass[keep]; self.radius = self.radius[keep]; self.ids = self.ids[keep]
                self._pairs_ready = False
            remaining -= dt
            steps += 1
            if steps > 300000:
                break
        self.last_substeps = steps

    # --- diagnostics --------------------------------------------------------
    def metrics(self) -> dict:
        n = self.n
        if n == 0:
            return dict(n=0, mass=0.0, com=[0, 0, 0], momentum=[0, 0, 0],
                        angular_momentum=[0, 0, 0], ke_j=0.0, pe_j=0.0, uc_j=0.0,
                        energy_j=0.0, vmax_cm_s=0.0, pressure_min=0.0, pressure_max=0.0,
                        density_min=0.0, density_max=0.0, dissipation_j=self.dissipation_j,
                        wall_impulse=self.wall_impulse.tolist(), substeps=self.last_substeps,
                        cfl_max_ratio=self.cfl_max_ratio, ghost_count=self.n_ghosts)
        mass = self.mass.astype(float); vel = self.vel.astype(float); pos = self.pos.astype(float)
        M = float(np.sum(mass))
        com_cm = np.sum(mass[:, None] * pos, axis=0) / M
        mom = np.sum(mass[:, None] * vel, axis=0) * 0.01
        r = pos - com_cm[None, :]
        L = np.sum(mass[:, None] * np.cross(r, vel), axis=0) * 1e-4
        ke = 0.5 * float(np.sum(mass * np.sum(vel * vel, axis=1))) * 1e-4
        pe = float(np.sum(mass * self.p.gravity_cm_s2 * pos[:, 2])) * 1e-4
        uc = float(np.sum(mass * tait_u_specific(self.density.astype(float), self.p.rho0,
                                                 self.p.B, self.p.gamma, self.p.no_tension)))
        return dict(n=n, mass=M, com=(com_cm * 0.01).tolist(), momentum=mom.tolist(),
                    angular_momentum=L.tolist(), ke_j=ke, pe_j=pe, uc_j=uc,
                    energy_j=ke + pe + uc, vmax_cm_s=float(np.max(np.sqrt(np.sum(vel * vel, axis=1)))),
                    pressure_min=float(np.min(self.pressure)), pressure_max=float(np.max(self.pressure)),
                    density_min=float(np.min(self.density)), density_max=float(np.max(self.density)),
                    dissipation_j=self.dissipation_j, wall_impulse=self.wall_impulse.tolist(),
                    wall_hits=self.wall_hits, wall_safety_corrections=self.wall_safety_corrections,
                    substeps=self.last_substeps, cfl_max_ratio=float(self.cfl_max_ratio),
                    ghost_count=self.n_ghosts)

    def neighbor_counts(self) -> dict:
        n = self.n
        if n == 0:
            return dict(avg=0.0, max=0, p95=0.0, pairs=0)
        if not self._pairs_ready:
            self._build_ghosts(); self._build_neighbor_pairs()
        ii, jj, diff = self._ff_ij
        if len(ii) == 0:
            return dict(avg=0.0, max=0, p95=0.0, pairs=0)
        r = np.sqrt(np.sum(diff * diff, axis=1))
        h = self.h.astype(float)
        m = (ii != jj) & (r > KINDA) & (r < 2.0 * np.maximum(h[ii], h[jj]))
        counts = np.zeros(n, dtype=int)
        np.add.at(counts, ii[m], 1)
        np.add.at(counts, jj[m], 1)
        return dict(avg=float(np.mean(counts)), max=int(np.max(counts)),
                    p95=float(np.percentile(counts, 95)), pairs=int(np.sum(m)) // 2)

    def serialized_bytes_estimate(self) -> int:
        total = sum(a.nbytes for a in (self.pos, self.vel, self.mass, self.radius,
                                       self.density, self.pressure, self.ids))
        return total + 64
