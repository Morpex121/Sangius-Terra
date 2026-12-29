"""RD-3 Candidate 1: 2D plane-stress phase-field FEM (AT2 hybrid, staggered).
SI units, thickness=1 m. g(d)=(1-d)^2; H=max history of undegraded psi0.
Fracture energy density Gc/(2 ell) (d^2 + ell^2 |grad d|^2).
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from . import damage_fem


def _D_plane(E, nu):
    f = E / (1.0 - nu * nu)
    return f * np.array([[1.0, nu, 0.0], [nu, 1.0, 0.0], [0.0, 0.0, (1.0 - nu) / 2.0]])


def _phase_mesh(Lx, Ly, h, diag="/", notch=None, hole=None):
    """Structured triangle mesh; optional notch nodes/segment and hole removal.
    Returns dict with X, tris, B, area, centroid, gradN, Nshape matrices."""
    mesh = damage_fem.mesh_rect(Lx, Ly, h, diag=diag)
    X = mesh["X"]; tris = mesh["tris"].copy(); B = mesh["B"].copy(); area = mesh["area"].copy()
    ne = len(tris)
    cen = np.mean(mesh["coords"], axis=1)
    # remove elements inside hole (if given)
    active = np.ones(ne, dtype=bool)
    if hole is not None:
        inside = np.hypot(cen[:, 0] - hole["cx"], cen[:, 1] - hole["cy"]) < hole["r"]
        active = ~inside
    # initial notch nodes d=1 (top-down vertical or arbitrary segment)
    d = np.zeros(len(X))
    notch_nodes = np.zeros(len(X), dtype=bool)
    if notch is not None:
        if notch.get("vertical_x") is not None:
            xline = float(notch["vertical_x"]); ytip = float(notch["y_tip"])
            side = notch.get("side", "top")
            on = np.abs(X[:, 0] - xline) < 1e-9 * max(1.0, xline)
            if side == "top":
                idx = on & (X[:, 1] >= ytip - 1e-9)
            else:
                idx = on & (X[:, 1] <= ytip + 1e-9)
            notch_nodes[idx] = True
        else:
            p0 = np.asarray(notch["p0"], float); p1 = np.asarray(notch["p1"], float)
            ab = p1 - p0; den = float(np.dot(ab, ab))
            for i, p in enumerate(X):
                t = np.clip(float(np.dot(p - p0, ab) / den), 0.0, 1.0)
                if np.linalg.norm(p - (p0 + t * ab)) <= 0.55 * h:
                    notch_nodes[i] = True
        d[notch_nodes] = 1.0
    # gradient of shape functions per element from B
    gradN = np.zeros((ne, 3, 2))
    gradN[:, :, 0] = B[:, 0, 0::2]
    gradN[:, :, 1] = B[:, 2, 0::2]
    return {"X": X, "tris": tris, "B": B, "area": area, "centroid": cen,
            "gradN": gradN, "active": active, "d0": d,
            "notch_nodes": notch_nodes, "ne": ne, "N": len(X),
            "h": h, "Lx": Lx, "Ly": Ly}


class PhaseFieldFEM:
    def __init__(self, mesh, E=30e9, nu=0.5, Gc=300e3, ell=0.02, thickness=1.0):
        self.m = mesh
        self.E = E
        self.nu = nu
        self.Gc = Gc
        self.ell = ell
        self.thickness = thickness
        self.D = _D_plane(E, nu)
        self.X = mesh["X"]
        self.tris = mesh["tris"]
        self.B = mesh["B"]
        self.area = mesh["area"]
        self.gradN = mesh["gradN"]
        self.centroid = mesh["centroid"]
        self.active = mesh["active"]
        self.ne = mesh["ne"]
        self.N = mesh["N"]
        self.d = mesh["d0"].copy()
        self.d_fixed = mesh["notch_nodes"].copy()
        self.H = np.zeros(self.ne)
        # consistent mass matrix M (element) and gradient stiffness K (element)
        Me = (self.area[:, None, None] / 12.0) * np.array([[2.0, 1.0, 1.0],
                                                           [1.0, 2.0, 1.0],
                                                           [1.0, 1.0, 2.0]])
        self.Me = Me
        Kg = self.area[:, None, None] * np.einsum("eia,eja->eij", self.gradN, self.gradN)
        self.Kg = Kg
        self._assemble_MK()
        self._initialized = False

    def _scatter_elem(self, vals33):
        rows, cols, vals = [], [], []
        idx = self.active
        dofs = self.tris[idx]
        ve = vals33[idx]
        for a in range(3):
            for b in range(3):
                rows.append(dofs[:, a]); cols.append(dofs[:, b]); vals.append(ve[:, a, b])
        return sp.coo_matrix((np.concatenate(vals),
                              (np.concatenate(rows), np.concatenate(cols))),
                             shape=(self.N, self.N)).tocsr()

    def _assemble_MK(self):
        self.M = self._scatter_elem(self.Me)
        self.Kg = self._scatter_elem(self.Kg)

    def solve_u(self, eps_strain, u_prev=None):
        """Affine displacement BC on left/right faces; returns u, K, reaction."""
        X = self.X
        x0, x1 = X[:, 0].min(), X[:, 0].max()
        y0, y1 = X[:, 1].min(), X[:, 1].max()
        xc, yc = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
        u = np.zeros((self.N, 2))
        # affine displacement field on grip faces (left/right)
        left = X[:, 0] <= x0 + 1e-9
        right = X[:, 0] >= x1 - 1e-9
        u[:, 0] = eps_strain * (X[:, 0] - xc)
        u[:, 1] = -self.nu * eps_strain * (X[:, 1] - yc)
        # fixed dofs: both components on left/right grip faces; unused nodes (hole) both
        used = np.zeros(self.N, dtype=bool)
        for k in range(3):
            used[self.tris[self.active, k]] = True
        fixed = []
        for n in np.where(left | right)[0]:
            fixed += [2 * int(n), 2 * int(n) + 1]
        for n in np.where(~used)[0]:
            fixed += [2 * int(n), 2 * int(n) + 1]
        fixed = sorted(set(fixed))
        # element degradation from centroid d
        d_c = np.mean(self.d[self.tris], axis=1)
        g = (1.0 - d_c) ** 2
        g = np.where(self.active, g, 0.0)
        # assemble K
        idx = self.active
        dofs_e = np.zeros((self.ne, 6), dtype=np.int64)
        for k in range(3):
            dofs_e[:, 2 * k] = 2 * self.tris[:, k]
            dofs_e[:, 2 * k + 1] = 2 * self.tris[:, k] + 1
        Ke = (g * self.area * self.thickness)[:, None, None] * np.einsum(
            "epk,pq,eqm->ekm", self.B, self.D, self.B)
        rows, cols, vals = [], [], []
        de = dofs_e[idx]; ke = Ke[idx]
        for a in range(6):
            for b in range(6):
                rows.append(de[:, a]); cols.append(de[:, b]); vals.append(ke[:, a, b])
        K = sp.coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))),
                          shape=(2 * self.N, 2 * self.N)).tocsr()
        free = np.array([d for d in range(2 * self.N) if d not in set(fixed)], dtype=int)
        u_flat = u.ravel()
        rhs = -(K[free][:, fixed] @ u_flat[fixed])
        u_new = u_flat.copy()
        if len(free):
            u_new[free] = spla.spsolve(K[free][:, free].tocsc(), rhs)
        u = u_new.reshape(-1, 2)
        f_int = (K @ u_new).reshape(-1, 2)
        # reaction on grips = f_int; nominal stress average both grips x
        R_grip = []
        for n in np.where(left | right)[0]:
            for d in range(2):
                R_grip.append((2 * int(n) + d, float(f_int[int(n), d])))
        # nominal stress from x reactions
        react_x = 0.0
        for n in np.where(right)[0]:
            react_x += f_int[int(n), 0]
        for n in np.where(left)[0]:
            react_x -= f_int[int(n), 0]
        sig_nom = 0.5 * react_x / ((y1 - y0) * self.thickness)
        U_el = 0.5 * float(u_new @ (K @ u_new))
        return u, K, {"nominal_stress_Pa": sig_nom, "U_el_J": U_el,
                      "u_flat": u_new, "fixed": fixed, "f_int": f_int,
                      "left": left, "right": right}

    def update_H(self, u):
        ue = u[self.tris].reshape(self.ne, 6)
        eps = np.einsum("eij,ej->ei", self.B, ue)
        # psi0 = 0.5 eps^T D eps (undegraded)
        psi0 = 0.5 * np.einsum("ei,ij,ej->e", eps, self.D, eps)
        psi0 = np.where(self.active, psi0, 0.0)
        self.H = np.maximum(self.H, psi0)

    def solve_d(self, tol=1e-10, relax=1.0):
        """Solve AT2 phase-field equation given history H and current d (Dirichlet notch)."""
        A0 = (self.Gc / self.ell) * self.M + self.Gc * self.ell * self.Kg
        # 2 H M on active elements
        He_mat = np.zeros((self.ne, 3, 3))
        rhs_e = np.zeros((self.ne, 3))
        for e in range(self.ne):
            if not self.active[e]:
                continue
            He_mat[e] = 2.0 * self.H[e] * self.Me[e]
            rhs_e[e] = 2.0 * self.H[e] * (self.area[e] / 3.0)
        Hmat = self._scatter_elem(He_mat)
        A = (A0 + Hmat).tocsr()
        b = np.zeros(self.N)
        de = self.tris
        for a in range(3):
            np.add.at(b, de[:, a], rhs_e[:, a])
        fixed = self.d_fixed.copy()
        # unused nodes fixed d=0
        used = np.zeros(self.N, dtype=bool)
        for k in range(3):
            used[self.tris[self.active, k]] = True
        fixed_idx = np.where(fixed)[0]
        fixed_val = np.ones(len(fixed_idx))
        # solve with Dirichlet on notch nodes
        free_mask = np.ones(self.N, dtype=bool)
        free_mask[fixed_idx] = False
        free = np.nonzero(free_mask)[0]
        d_new = self.d.copy()
        d_new[fixed_idx] = 1.0
        # inactive/unused nodes d=0 (if not notch)
        if np.any(~used):
            unused = np.where(~used & ~fixed)[0]
            # treat as fixed 0 by leaving them out: add strong Dirichlet via free exclude
            for n in unused:
                free = free[free != n]
                d_new[n] = 0.0
        # For fixed values at notch: rhs_free -= A[free,fixed] d_fixed
        rhs = b[free] - A[free][:, fixed_idx] @ fixed_val
        if len(free):
            d_free = spla.spsolve(A[free][:, free].tocsc(), rhs)
            d_new[free] = d_free
        d_new = np.clip(d_new, 0.0, 1.0)
        if relax < 1.0:
            d_new = relax * d_new + (1.0 - relax) * self.d
        # enforce irreversibility (should be monotone by H; record if not)
        clipped = int(np.sum(d_new < self.d - 1e-12))
        d_new = np.maximum(d_new, self.d)
        change = float(np.max(np.abs(d_new - self.d)))
        self.d = d_new
        return change, clipped

    def fracture_energy(self):
        """E_frac = sum over active elements Gc/(2 ell) (d^2 + ell^2 |grad d|^2) dA."""
        d_e = self.d[self.tris]
        d_c = np.mean(d_e, axis=1)
        grad_d = np.einsum("eia,ei->ea", self.gradN, d_e)
        g2 = np.sum(grad_d * grad_d, axis=1)
        dens = (self.Gc / (2.0 * self.ell)) * (d_c ** 2 + self.ell ** 2 * g2)
        E = float(np.sum(np.where(self.active, dens * self.area * self.thickness, 0.0)))
        return E

    def run_load(self, eps_max=0.012, deps=2e-4, max_iter=20, stag_tol=1e-4,
                 log_every=1, relax=1.0):
        if not self._initialized:
            # regularise initial notch: solve H=0 phase equation to get equilibrium
            # AT2 profile of the prescribed d=1 notch nodes before accounting E_frac0
            self.d_fixed_save = self.d_fixed.copy()
            self.solve_d(relax=1.0)
            self._initialized = True
        E_frac0 = self.fracture_energy()
        u, K, info = self.solve_u(0.0)
        self.update_H(u)
        hist_step = []
        W_ext = 0.0
        R_prev = info["f_int"].copy()
        u_prev_grip = info["u_flat"].copy()
        peak_sig = 0.0
        n_steps = int(round(eps_max / deps))
        total_iters = 0
        clipped_total = 0
        first_dmg_step = None
        for step in range(1, n_steps + 1):
            eps = step * deps
            d_prev_step = self.d.copy()
            converged = False
            it = 0
            u_cur = u
            info_cur = info
            for it in range(1, max_iter + 1):
                total_iters += 1
                u_cur, K, info_cur = self.solve_u(eps)
                self.update_H(u_cur)
                ch, clipped = self.solve_d(relax=relax)
                clipped_total += clipped
                if ch <= stag_tol:
                    converged = True
                    break
                if it == max_iter:
                    break
            u, info = u_cur, info_cur
            # re-solve u with final d after last stagger update for consistency
            u, K, info = self.solve_u(eps)
            # external work increment: trapezoid on grip reactions and grip displacements
            du_grip = info["u_flat"] - u_prev_grip
            R_new = info["f_int"].ravel()
            # only grip dofs do external work; but summing all dofs R·du has zero
            # contribution from free dofs (R=0 there), fixed dofs have reactions
            # Compute over fixed grip dofs (left/right both components)
            grip_mask = info["left"] | info["right"]
            gdofs = []
            for n in np.where(grip_mask)[0]:
                gdofs += [2 * int(n), 2 * int(n) + 1]
            gdofs = np.array(gdofs, dtype=int)
            W_ext += float(np.sum(0.5 * (R_prev.ravel()[gdofs] + R_new[gdofs]) *
                                  du_grip[gdofs]))
            u_prev_grip = info["u_flat"].copy()
            R_prev = info["f_int"].copy()
            E_el = info["U_el_J"]
            E_fr = self.fracture_energy()
            sig = info["nominal_stress_Pa"]
            peak_sig = max(peak_sig, sig)
            if first_dmg_step is None and np.any((self.d > 0.9) & ~self.d_fixed):
                first_dmg_step = step
            if step % log_every == 0 or step == n_steps:
                d_new_nodes = np.where((self.d > 0.9) & ~self.d_fixed)[0]
                hist_step.append({
                    "step": step, "eps": eps, "iters": it, "converged": converged,
                    "sigma_Pa": sig, "E_el_J": E_el, "E_frac_J": E_fr,
                    "W_ext_J": W_ext, "d_max": float(np.max(self.d)),
                    "n_d_near1": int(np.sum(self.d > 0.9)),
                    "n_d_gt0.5": int(np.sum(self.d > 0.5))})
        u, K, info = self.solve_u(n_steps * deps)
        E_el = info["U_el_J"]
        E_fr = self.fracture_energy()
        drift = W_ext - (E_el - hist_step[0]["E_el_J"] if False else 0.0) - (E_fr - E_frac0) - 0.0
        # Need E_el at initial state; recompute at eps=0 with initial d? store separately
        # caller can compare W_ext vs ΔE_el+ΔE_frac using returned initial values
        return {"history": hist_step, "steps": n_steps, "deps": deps,
                "E_frac0_J": E_frac0, "E_frac_final_J": E_fr,
                "E_el_final_J": E_el, "W_ext_J": W_ext,
                "peak_nominal_stress_Pa": peak_sig,
                "d": self.d.copy(), "H": self.H.copy(),
                "total_stagger_iters": total_iters,
                "avg_iters_per_step": total_iters / max(n_steps, 1),
                "clipped_irreversibility": clipped_total,
                "first_damage_step": first_dmg_step,
                "converged_all": all(h["converged"] for h in hist_step),
                "wall_s": None}
