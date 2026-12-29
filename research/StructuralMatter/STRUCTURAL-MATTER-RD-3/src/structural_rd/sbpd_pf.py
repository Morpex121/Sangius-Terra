"""RD-3 Candidate 2: ordinary state-based 2D PD mechanics with degraded
particle stiffness g_i=(1-d_i)^2 and nonlocal AT2 phase-field damage on the
same particle graph with explicit physical internal length ell_pd. Static
staggered solution. SI units, plane stress, thickness=1 m.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from . import pd2
from .pd2 import _cg_dirichlet


class StateBasedPDPhaseField:
    def __init__(self, mesh, E=30e9, nu=1/3, Gc=300e3, ell=0.02, thickness=1.0):
        self.mesh = mesh
        self.X = mesh["X"]
        self.bi = mesh["bonds_i"]
        self.bj = mesh["bonds_j"]
        self.V = mesh["V"]
        self.N = len(self.X)
        self.E = E
        self.nu = nu
        self.Gc = Gc
        self.ell = ell
        self.thickness = thickness
        self.K2 = E / (2.0 * (1.0 - nu))
        self.mu = E / (2.0 * (1.0 + nu))
        X = self.X
        self.L0 = np.linalg.norm(X[self.bj] - X[self.bi], axis=1)
        self.nvec = (X[self.bj] - X[self.bi]) / self.L0[:, None]
        self.w = self.L0 * self.L0
        self.mi = np.zeros(self.N)
        np.add.at(self.mi, self.bi, self.w * self.V[self.bj])
        np.add.at(self.mi, self.bj, self.w * self.V[self.bi])
        self.mi = np.maximum(self.mi, 1e-30)
        self.A_ij = 2.0 * self.w * self.V[self.bj] / self.mi[self.bi]
        self.A_ji = 2.0 * self.w * self.V[self.bi] / self.mi[self.bj]
        self.B_ij = self.V[self.bi] * 4.0 * self.mu * self.w * self.V[self.bj] / self.mi[self.bi]
        self.B_ji = self.V[self.bj] * 4.0 * self.mu * self.w * self.V[self.bi] / self.mi[self.bj]
        self.g = np.ones(self.N)
        # phase-field graph Laplacian coefficient c_ij = Gc*ell*V_i*V_j*(1/mi_i+1/mi_j)
        self.c_ij = Gc * ell * self.V[self.bi] * self.V[self.bj] * (
            1.0 / self.mi[self.bi] + 1.0 / self.mi[self.bj])
        # boundary grips: left/right actual bounds with staggered edge layer 0.6dx
        x0, x1 = X[:, 0].min(), X[:, 0].max()
        y0, y1 = X[:, 1].min(), X[:, 1].max()
        bw = 0.6 * mesh["dx"]
        self.left = X[:, 0] <= x0 + bw
        self.right = X[:, 0] >= x1 - bw
        self.grip = self.left | self.right
        self.x0, self.x1, self.y0, self.y1 = x0, x1, y0, y1
        self.xc, self.yc = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
        # d init
        self.d = mesh.get("d0", np.zeros(self.N)).copy()
        self.d_fixed = np.zeros(self.N, dtype=bool)
        if mesh.get("notch_nodes") is not None:
            self.d_fixed = mesh["notch_nodes"].copy()
            self.d[self.d_fixed] = 1.0
        self.H = np.zeros(self.N)
        self._initialized = False
        self._last_free_x = None

    def set_affine_u(self, eps):
        u = np.zeros((self.N, 2))
        u[:, 0] = eps * (self.X[:, 0] - self.xc)
        u[:, 1] = -self.nu * eps * (self.X[:, 1] - self.yc)
        return u

    def _state_vars(self, u, g):
        du = u[self.bj] - u[self.bi]
        s = np.sum(self.nvec * du, axis=1) / self.L0
        theta = np.zeros(self.N)
        np.add.at(theta, self.bi, self.A_ij * s)
        np.add.at(theta, self.bj, self.A_ji * s)
        e = s - 0.25 * (theta[self.bi] + theta[self.bj])
        # W0 per particle (undegraded)
        W = 0.5 * self.K2 * theta * theta
        dev_acc = np.zeros(self.N)
        np.add.at(dev_acc, self.bi, self.w * e * e * self.V[self.bj])
        np.add.at(dev_acc, self.bj, self.w * e * e * self.V[self.bi])
        W += 4.0 * self.mu * dev_acc / self.mi
        return s, theta, e, W

    def _force_damaged(self, u, g=None):
        if g is None:
            g = self.g
        s, theta, e, W = self._state_vars(u, g)
        Cij = self.B_ij * g[self.bi] + self.B_ji * g[self.bj]
        R = self.V * g * self.K2 * theta
        np.add.at(R, self.bi, -0.5 * Cij * e)
        np.add.at(R, self.bj, -0.5 * Cij * e)
        P = 2.0 * Cij * e + R[self.bi] * self.A_ij + R[self.bj] * self.A_ji
        Gvec = self.nvec / self.L0[:, None]
        fpair = P[:, None] * Gvec
        f = np.zeros(2 * self.N)
        np.add.at(f, 2 * self.bi, fpair[:, 0])
        np.add.at(f, 2 * self.bi + 1, fpair[:, 1])
        np.add.at(f, 2 * self.bj, -fpair[:, 0])
        np.add.at(f, 2 * self.bj + 1, -fpair[:, 1])
        return f

    def local_W0(self, u):
        _, _, _, W = self._state_vars(u, self.g)
        return W

    def update_H(self, u):
        W = self.local_W0(u)
        self.H = np.maximum(self.H, W)

    def solve_d(self, relax=1.0):
        """Solve AT2 damage on particle graph with Dirichlet d=1 on notch nodes."""
        N = self.N
        diag = self.V * (self.Gc / self.ell + 2.0 * self.H)
        # gradient: diagonal += 2*sum c_ij ; offdiag -= 2c_ij
        np.add.at(diag, self.bi, 2.0 * self.c_ij)
        np.add.at(diag, self.bj, 2.0 * self.c_ij)
        rows = np.concatenate([np.arange(N), self.bi, self.bj])
        cols = np.concatenate([np.arange(N), self.bj, self.bi])
        vals = np.concatenate([diag, -2.0 * self.c_ij, -2.0 * self.c_ij])
        A = sp.coo_matrix((vals, (rows, cols)), shape=(N, N)).tocsr()
        b = 2.0 * self.V * self.H
        fixed_idx = np.where(self.d_fixed)[0]
        fixed_val = np.ones(len(fixed_idx))
        free_mask = np.ones(N, dtype=bool)
        free_mask[fixed_idx] = False
        free = np.nonzero(free_mask)[0]
        d_new = self.d.copy()
        d_new[fixed_idx] = 1.0
        rhs = b[free] - A[free][:, fixed_idx] @ fixed_val
        if len(free):
            d_new[free] = spla.spsolve(A[free][:, free].tocsc(), rhs)
        d_new = np.clip(d_new, 0.0, 1.0)
        if relax < 1.0:
            d_new = relax * d_new + (1.0 - relax) * self.d
            d_new[fixed_idx] = 1.0
        clipped = int(np.sum(d_new < self.d - 1e-12))
        d_new = np.maximum(d_new, self.d)
        change = float(np.max(np.abs(d_new - self.d)))
        self.d = d_new
        return change, clipped

    def solve_u(self, eps, tol=1e-7, max_iter=300):
        g = (1.0 - self.d) ** 2
        g = np.where(self.d_fixed, 0.0, g) if False else g
        self.g = g
        u_bc = self.set_affine_u(eps)
        ndof = 2 * self.N
        fixed = np.zeros(ndof, dtype=bool)
        for n in np.where(self.grip)[0]:
            fixed[2 * int(n)] = True
            fixed[2 * int(n) + 1] = True
        free = np.nonzero(~fixed)[0]
        # stiffness operator A u = -force_damaged(u) (physical force = -K u)
        u_bc_flat = u_bc.ravel()
        # Dirichlet vector must have affine values ONLY on fixed grip dofs
        u_fixed = np.zeros(ndof)
        u_fixed[fixed] = u_bc_flat[fixed]

        def Aop(u_flat):
            uu = u_flat.reshape(-1, 2)
            return -self._force_damaged(uu, g)

        b_free = -Aop(u_fixed)[free]

        def apply_free(x):
            uf = np.zeros(ndof)
            uf[free] = x
            return Aop(uf)[free]

        u_flat_free = None
        if self._last_free_x is not None and len(self._last_free_x) == len(free):
            u_flat_free = self._last_free_x
        x, iters, relres = _cg_dirichlet(apply_free, b_free, len(free), tol=tol,
                                         max_iter=max_iter, x0=u_flat_free)
        if relres <= max(tol * 10, 1e-5):
            self._last_free_x = x.copy()
        u_flat = u_fixed.copy()
        u_flat[free] = x
        u = u_flat.reshape(-1, 2)
        f_int = self._force_damaged(u, g)
        # external grip force = -f_int ; nominal stress
        f_int2 = f_int.reshape(-1, 2)
        ext_right = -np.sum(f_int2[self.right, 0])
        ext_left = -np.sum(f_int2[self.left, 0])
        area_force = (self.y1 - self.y0) * self.thickness
        sig_nom = 0.5 * (ext_right - ext_left) / area_force
        U_el = self.elastic_energy(u, g)
        return u, {"iters": iters, "relres": relres, "U_el_J": U_el,
                   "nominal_stress_Pa": sig_nom, "f_int": f_int, "u_flat": u_flat,
                   "free": free, "fixed": fixed}

    def elastic_energy(self, u, g=None):
        if g is None:
            g = self.g
        _, _, _, W = self._state_vars(u, g)
        return float(np.sum(self.V * g * W * self.thickness))

    def fracture_energy(self):
        d = self.d
        local = 0.5 * self.Gc / self.ell * self.V * d * d * self.thickness
        diff = d[self.bj] - d[self.bi]
        grad = self.c_ij * diff * diff
        return float(np.sum(local) + np.sum(grad))

    def run_load(self, eps_max=0.008, deps=2e-4, max_iter=15, stag_tol=1e-4,
                 relax=0.5, cg_tol=1e-7, cg_max_iter=300, log_every=1):
        if not self._initialized:
            self.solve_d(relax=1.0)
            self.d = np.maximum(self.d, 0.0)
            self.d_fixed_save = self.d_fixed.copy()
            self._initialized = True
        E_frac0 = self.fracture_energy()
        u, info = self.solve_u(0.0)
        self.update_H(u)
        W_ext = 0.0
        F_prev = info["f_int"].copy()
        u_prev = info["u_flat"].copy()
        peak_sig = 0.0
        n_steps = int(round(eps_max / deps))
        total_it = 0
        clipped_total = 0
        hist = []
        first_dmg_step = None
        # grip dofs list
        gdofs = []
        for n in np.where(self.grip)[0]:
            gdofs += [2 * int(n), 2 * int(n) + 1]
        gdofs = np.array(gdofs, dtype=int)
        for step in range(1, n_steps + 1):
            eps = step * deps
            converged = False
            it = 0
            u_cur = u; info_cur = info
            for it in range(1, max_iter + 1):
                total_it += 1
                u_cur, info_cur = self.solve_u(eps, tol=cg_tol, max_iter=cg_max_iter)
                self.update_H(u_cur)
                ch, clipped = self.solve_d(relax=relax)
                clipped_total += clipped
                if ch <= stag_tol:
                    converged = True
                    break
            u, info = u_cur, info_cur
            u, info = self.solve_u(eps, tol=cg_tol, max_iter=cg_max_iter)
            du = info["u_flat"] - u_prev
            F_new = info["f_int"].ravel()
            # external force = -F_int on grips -> work increment = -trapezoid(F_int)*du
            W_ext += float(np.sum(-0.5 * (F_prev[gdofs] + F_new[gdofs]) * du[gdofs]))
            u_prev = info["u_flat"].copy()
            F_prev = info["f_int"].copy()
            sig = info["nominal_stress_Pa"]
            peak_sig = max(peak_sig, sig)
            if first_dmg_step is None and np.any((self.d > 0.9) & ~self.d_fixed):
                first_dmg_step = step
            if step % log_every == 0 or step == n_steps:
                hist.append({"step": step, "eps": eps, "iters": it,
                             "converged": converged, "cg_iters": info["iters"],
                             "cg_relres": info["relres"],
                             "sigma_Pa": sig, "E_el_J": info["U_el_J"],
                             "E_frac_J": self.fracture_energy(),
                             "W_ext_J": W_ext, "d_max": float(np.max(self.d)),
                             "n_d_gt0.5": int(np.sum(self.d > 0.5)),
                             "n_d_near1": int(np.sum(self.d > 0.9))})
        u, info = self.solve_u(n_steps * deps, tol=cg_tol, max_iter=cg_max_iter)
        E_el = info["U_el_J"]
        E_fr = self.fracture_energy()
        return {"history": hist, "steps": n_steps, "deps": deps,
                "N": self.N, "bonds": int(len(self.bi)),
                "E_frac0_J": E_frac0, "E_frac_final_J": E_fr,
                "E_el_final_J": E_el, "W_ext_J": W_ext,
                "peak_nominal_stress_Pa": peak_sig,
                "d": self.d.copy(), "H": self.H.copy(),
                "total_stagger_iters": total_it,
                "avg_iters_per_step": total_it / max(n_steps, 1),
                "clipped_irreversibility": clipped_total,
                "first_damage_step": first_dmg_step,
                "converged_all": all(h["converged"] for h in hist),
                "wall_s": None}


def build_sbpd_mesh(Lx, Ly, dx, delta_factor=3.0, notch=None, hole=None):
    """Triangular particle mesh with optional initial notch nodes d=1."""
    delta = delta_factor * dx
    mesh = pd2.build_strip2(Lx, Ly, dx, delta, hole=hole)
    X = mesh["X"]
    d0 = np.zeros(len(X))
    notch_nodes = np.zeros(len(X), dtype=bool)
    if notch is not None:
        if notch.get("vertical_x") is not None:
            xline = float(notch["vertical_x"]); ytip = float(notch["y_tip"])
            side = notch.get("side", "top")
            band = np.abs(X[:, 0] - xline) <= 0.55 * dx
            if side == "top":
                idx = band & (X[:, 1] >= ytip - 1e-9)
            else:
                idx = band & (X[:, 1] <= ytip + 1e-9)
            notch_nodes[idx] = True
        else:
            p0 = np.asarray(notch["p0"], float); p1 = np.asarray(notch["p1"], float)
            ab = p1 - p0; den = float(np.dot(ab, ab))
            for i, p in enumerate(X):
                t = np.clip(float(np.dot(p - p0, ab) / den), 0.0, 1.0)
                if np.linalg.norm(p - (p0 + t * ab)) <= 0.55 * dx:
                    notch_nodes[i] = True
        d0[notch_nodes] = 1.0
    mesh["d0"] = d0
    mesh["notch_nodes"] = notch_nodes
    return mesh
