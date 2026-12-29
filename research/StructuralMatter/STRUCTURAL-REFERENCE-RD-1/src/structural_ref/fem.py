"""2D Q4 plane-stress FEM with energy-consistent crack-band damage."""
from __future__ import annotations

import math
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from .oracles import plane_stress_C, exact_one_element_dissipation


def _shape_q4(xi: float, eta: float):
    N = 0.25 * np.array([(1 - xi) * (1 - eta), (1 + xi) * (1 - eta), (1 + xi) * (1 + eta), (1 - xi) * (1 + eta)])
    dN_dxi = 0.25 * np.array([-(1 - eta), (1 - eta), (1 + eta), -(1 + eta)])
    dN_deta = 0.25 * np.array([-(1 - xi), -(1 + xi), (1 + xi), (1 - xi)])
    return N, dN_dxi, dN_deta


class Q4Mesh:
    def __init__(self, nodes: np.ndarray, elems: np.ndarray, E: float, nu: float, t: float = 1.0):
        self.nodes = np.asarray(nodes, dtype=float)
        self.elems = np.asarray(elems, dtype=int)
        self.n = len(self.nodes)
        self.ne = len(self.elems)
        self.E = float(E)
        self.nu = float(nu)
        self.t = float(t)
        self.D0 = plane_stress_C(E, nu)
        self.elem_dofs = np.zeros((self.ne, 8), dtype=int)
        for k in range(4):
            self.elem_dofs[:, 2 * k] = 2 * self.elems[:, k]
            self.elem_dofs[:, 2 * k + 1] = 2 * self.elems[:, k] + 1
        # Gauss points 2x2
        g = 1.0 / math.sqrt(3.0)
        self.gps = [(-g, -g), (g, -g), (g, g), (-g, g)]
        self.B = np.zeros((self.ne, 4, 3, 8))
        self.detJ = np.zeros((self.ne, 4))
        self.K_gp = np.zeros((self.ne, 4, 8, 8))
        self.gp_volume = np.zeros((self.ne, 4))
        self._precompute()

    def _precompute(self) -> None:
        for e in range(self.ne):
            xe = self.nodes[self.elems[e]]
            for gp, (xi, eta) in enumerate(self.gps):
                N, dN_dxi, dN_deta = _shape_q4(xi, eta)
                J = np.zeros((2, 2))
                J[0, 0] = np.sum(dN_dxi * xe[:, 0]); J[0, 1] = np.sum(dN_dxi * xe[:, 1])
                J[1, 0] = np.sum(dN_deta * xe[:, 0]); J[1, 1] = np.sum(dN_deta * xe[:, 1])
                detJ = float(np.linalg.det(J))
                if detJ <= 0:
                    raise ValueError("Q4 element with non-positive Jacobian")
                Jinv = np.linalg.inv(J)
                dN_dx = Jinv[0, 0] * dN_dxi + Jinv[0, 1] * dN_deta
                dN_dy = Jinv[1, 0] * dN_dxi + Jinv[1, 1] * dN_deta
                B = np.zeros((3, 8))
                for a in range(4):
                    B[0, 2 * a] = dN_dx[a]
                    B[1, 2 * a + 1] = dN_dy[a]
                    B[2, 2 * a] = dN_dy[a]
                    B[2, 2 * a + 1] = dN_dx[a]
                self.B[e, gp] = B
                self.detJ[e, gp] = detJ
                self.K_gp[e, gp] = (B.T @ self.D0 @ B) * detJ * self.t
                self.gp_volume[e, gp] = detJ * self.t
        self.elem_area = np.sum(self.gp_volume, axis=1)
        self.elem_h = np.sqrt(self.elem_area)

    def assemble_K(self, D: np.ndarray) -> sp.csr_matrix:
        """D shape (ne,4); returns sparse stiffness."""
        # Ke = sum_gp (1-D) * K_gp
        Ke = np.einsum("eg,egij->eij", 1.0 - D, self.K_gp)  # (ne,8,8)
        rows = np.repeat(self.elem_dofs, 8, axis=1).ravel()
        cols = np.tile(self.elem_dofs, (1, 8)).ravel()
        vals = Ke.reshape(self.ne, 64).ravel()
        K = sp.coo_matrix((vals, (rows, cols)), shape=(2 * self.n, 2 * self.n)).tocsr()
        return K

    def solve(self, D: np.ndarray, fixed_dofs: np.ndarray, fixed_vals: np.ndarray) -> np.ndarray:
        K = self.assemble_K(D)
        f = np.zeros(2 * self.n)
        free = np.ones(2 * self.n, dtype=bool)
        free[fixed_dofs] = False
        u = np.zeros(2 * self.n)
        u[fixed_dofs] = fixed_vals
        if np.any(free):
            rhs = f[free] - K[free][:, fixed_dofs] @ fixed_vals
            Kff = K[free][:, free].tocsc()
            u[free] = spla.spsolve(Kff, rhs)
        return u

    def assemble_from_Ke(self, Ke: np.ndarray) -> sp.csr_matrix:
        rows = np.repeat(self.elem_dofs, 8, axis=1).ravel()
        cols = np.tile(self.elem_dofs, (1, 8)).ravel()
        vals = Ke.reshape(self.ne, 64).ravel()
        return sp.coo_matrix((vals, (rows, cols)), shape=(2 * self.n, 2 * self.n)).tocsr()

    def tangent_stiffness(self, eps: np.ndarray, kappa_hist: np.ndarray, eps0: float,
                          epsc_e: np.ndarray, D: np.ndarray) -> Tuple[sp.csr_matrix, np.ndarray, np.ndarray]:
        """Non-symmetric consistent tangent for sigma=(1-D)C:eps with D law from max principal strain."""
        ne, ngp, _ = eps.shape
        exx = eps[..., 0]; eyy = eps[..., 1]; gxy = eps[..., 2]
        exy = 0.5 * gxy
        a = 0.5 * (exx - eyy)
        b = exy
        rad = np.sqrt(a * a + b * b)
        rad_safe = np.where(rad > 1e-30, rad, 1.0)
        pr = 0.5 * (exx + eyy) + rad
        damaging = (pr > kappa_hist) & (pr > eps0) & (pr < epsc_e[:, None]) & (rad > 1e-30)
        dDdk = np.where(damaging, 1.0 / np.maximum(epsc_e[:, None] - eps0, 1e-30), 0.0)
        mvec = np.zeros((ne, ngp, 3), dtype=float)
        mvec[..., 0] = 0.5 + 0.5 * a / rad_safe
        mvec[..., 1] = 0.5 - 0.5 * a / rad_safe
        mvec[..., 2] = 0.5 * b / rad_safe
        mvec = np.where(damaging[..., None], mvec, 0.0)
        C0eps = np.einsum("ij,egj->egi", self.D0, eps)
        Ctan = (1.0 - D)[..., None, None] * self.D0[None, None, :, :] - (
            dDdk[..., None, None] * C0eps[..., :, None] * mvec[..., None, :]
        )
        Ke = np.einsum("egai,egab,egbj,eg->egij", self.B, Ctan, self.B, self.gp_volume)
        Ke = np.sum(Ke, axis=1)
        return self.assemble_from_Ke(Ke), dDdk, damaging

    def gp_strain(self, u: np.ndarray) -> np.ndarray:
        """Return strain (ne,4,3) in Voigt engineering shear."""
        ue = u[self.elem_dofs]  # (ne,8)
        eps = np.einsum("egij,ej->egi", self.B, ue)
        return eps

    def gp_principal_max(self, eps: np.ndarray) -> np.ndarray:
        """Max principal tensile strain from [exx,eyy,gxy] (engineering shear)."""
        exx = eps[..., 0]
        eyy = eps[..., 1]
        gxy = eps[..., 2]
        exy = 0.5 * gxy
        avg = 0.5 * (exx + eyy)
        rad = np.sqrt((0.5 * (exx - eyy)) ** 2 + exy * exy)
        return avg + rad

    def gp_stress(self, eps: np.ndarray, D: np.ndarray) -> np.ndarray:
        sig0 = np.einsum("ij,egj->egi", self.D0, eps)
        return sig0 * (1.0 - D)[..., None]

    def internal_force(self, u: np.ndarray, D: np.ndarray) -> np.ndarray:
        eps = self.gp_strain(u)
        sig = self.gp_stress(eps, D)
        # f_e = sum_gp B^T sig * detJ * t
        fe = np.einsum("egij,egi,eg->ej", self.B, sig, self.gp_volume)
        f = np.zeros(2 * self.n)
        np.add.at(f, self.elem_dofs.ravel(), fe.ravel())
        return f

    def strain_energy(self, eps: np.ndarray, D: np.ndarray) -> float:
        # 0.5*(1-D) eps^T D0 eps * V_gp
        d0e = np.einsum("ij,egj->egi", self.D0, eps)
        dens = 0.5 * np.einsum("egi,egi->eg", eps, d0e) * (1.0 - D)
        return float(np.sum(dens * self.gp_volume))


def q4_rect_mesh(W: float, H: float, nx: int, ny: int, E: float, nu: float, t: float = 1.0) -> Q4Mesh:
    xs = np.linspace(0.0, W, nx + 1)
    ys = np.linspace(0.0, H, ny + 1)
    nodes = np.array([[x, y] for y in ys for x in xs], dtype=float)
    def nid(ix: int, iy: int) -> int:
        return iy * (nx + 1) + ix
    elems = np.zeros((nx * ny, 4), dtype=int)
    e = 0
    for iy in range(ny):
        for ix in range(nx):
            elems[e] = [nid(ix, iy), nid(ix + 1, iy), nid(ix + 1, iy + 1), nid(ix, iy + 1)]
            e += 1
    return Q4Mesh(nodes, elems, E, nu, t)


def epsc_from_energy_consistency(E: float, eps0: float, Gc: float, h: float) -> float:
    """Solve E/6*(epsc-eps0)*(epsc+2*eps0) = Gc/h for the implemented linear-D law."""
    R = Gc / (E * eps0 * eps0 * h)
    r = (-1.0 + math.sqrt(9.0 + 24.0 * R)) / 2.0
    return float(r * eps0)


def fem_affine_patch_test(E: float = 30e9, nu: float = 1.0 / 3.0, eps: Optional[np.ndarray] = None) -> Dict[str, object]:
    if eps is None:
        eps = np.array([[1.0e-3, 0.4e-3], [0.4e-3, 0.5e-3]])
    mesh = q4_rect_mesh(1.0, 0.6, 4, 3, E, nu)
    x, y = mesh.nodes[:, 0], mesh.nodes[:, 1]
    u_aff = np.zeros((mesh.n, 2))
    u_aff[:, 0] = eps[0, 0] * x + eps[0, 1] * y
    u_aff[:, 1] = eps[1, 0] * x + eps[1, 1] * y
    bnd = (x <= 1e-12) | (x >= 1.0 - 1e-12) | (y <= 1e-12) | (y >= 0.6 - 1e-12)
    fixed_nodes = np.nonzero(bnd)[0]
    fixed_dofs = np.sort(np.concatenate([2 * fixed_nodes, 2 * fixed_nodes + 1]))
    D = np.zeros((mesh.ne, 4))
    u = mesh.solve(D, fixed_dofs, u_aff.reshape(-1)[fixed_dofs])
    rel_disp = float(np.linalg.norm(u - u_aff.reshape(-1)) / max(np.linalg.norm(u_aff.reshape(-1)), 1e-300))
    eps_gp = mesh.gp_strain(u)
    sig_gp = mesh.gp_stress(eps_gp, D)
    sig_avg = np.mean(sig_gp.reshape(-1, 3), axis=0)
    voigt = np.array([eps[0, 0], eps[1, 1], 2.0 * eps[0, 1]])
    sig_analytic = plane_stress_C(E, nu) @ voigt
    rel_stress = float(np.linalg.norm(sig_avg - sig_analytic) / max(np.linalg.norm(sig_analytic), 1e-300))
    # rigid motion: infinitesimal rotation + translation field gives zero strain/stress
    ur = np.zeros_like(mesh.nodes)
    theta = 0.1
    ur[:, 0] = 3.0 - theta * mesh.nodes[:, 1]
    ur[:, 1] = -2.0 + theta * mesh.nodes[:, 0]
    eps_r = mesh.gp_strain(ur.reshape(-1))
    sig_r = mesh.gp_stress(eps_r, D)
    rel_rigid = float(np.linalg.norm(np.mean(sig_r.reshape(-1, 3), axis=0)) / max(np.linalg.norm(sig_analytic), 1e-300))
    return {
        "model": "fem_crack_band", "n_nodes": mesh.n, "n_elems": mesh.ne,
        "E_Pa": E, "nu": nu, "eps": eps.tolist(),
        "displacement_rel_error": rel_disp,
        "stress_gp_avg_Pa": sig_avg.tolist(),
        "stress_analytic_Pa": sig_analytic.tolist(),
        "stress_rel_error": rel_stress,
        "rigid_motion_stress_rel": rel_rigid,
    }


def fem_cantilever_test(spacings: Sequence[float], L: float = 0.5, H: float = 0.05, P: float = 1000.0,
                        E: float = 30e9, nu: float = 1.0 / 3.0, t: float = 1.0) -> List[Dict[str, object]]:
    rows = []
    for h in spacings:
        nx = int(round(L / h))
        ny = int(round(H / h))
        mesh = q4_rect_mesh(L, H, nx, ny, E, nu, t)
        x, y = mesh.nodes[:, 0], mesh.nodes[:, 1]
        clamp = np.nonzero(x <= 1e-12)[0]
        fixed_dofs = np.sort(np.concatenate([2 * clamp, 2 * clamp + 1]))
        load = np.nonzero(x >= L - 1e-12)[0]
        # solve with load via RHS: custom solve allowing nonzero f
        D = np.zeros((mesh.ne, 4))
        K = mesh.assemble_K(D)
        f = np.zeros(2 * mesh.n)
        f[2 * load + 1] = -P / len(load)
        free = np.ones(2 * mesh.n, dtype=bool)
        free[fixed_dofs] = False
        u = np.zeros(2 * mesh.n)
        u[free] = spla.spsolve(K[free][:, free].tocsc(), f[free])
        uy = u.reshape(-1, 2)[:, 1]
        tip = float(np.mean(uy[load]))
        rows.append({
            "model": "fem_crack_band", "spacing_m": float(h), "n_nodes": mesh.n, "n_elems": mesh.ne,
            "tip_deflection_m": tip, "nx": nx, "ny": ny,
        })
    return rows


def _sent_q4_mesh(h: float, W: float = 0.6, H: float = 0.3, x_tip: float = 0.3, y_tip: float = 0.15,
                  E: float = 30e9, nu: float = 1.0 / 3.0, t: float = 1.0) -> Tuple[Q4Mesh, Dict[str, object]]:
    nx = int(round(W / h))
    if abs(H / h - round(H / h)) < 1e-9 and abs(y_tip / h - round(y_tip / h)) < 1e-9:
        ny = int(round(H / h))
        ys = np.linspace(0.0, H, ny + 1)
    else:
        # h=0.02: H/h=15 but y_tip/h=7.5; add node row exactly at y_tip (element h near 0.02)
        below = list(np.arange(0.0, y_tip, h)) + [y_tip]  # 0..0.14 + 0.15
        above = list(np.arange(y_tip + h, H - 1e-12, h)) + [H]
        ys = np.asarray(sorted(set([round(float(v), 12) for v in below + above])), dtype=float)
    assert abs(ys[-1] - H) < 1e-9 and abs(ys[0]) < 1e-12
    xs = np.linspace(0.0, W, nx + 1)
    ix_slit = int(np.argmin(np.abs(xs - x_tip)))
    iy_tip = int(np.argmin(np.abs(ys - y_tip)))
    if abs(xs[ix_slit] - x_tip) > 1e-9 or abs(ys[iy_tip] - y_tip) > 1e-9:
        raise ValueError("slit not aligned to mesh nodes")
    # base nodes
    nodes = [[float(x), float(y)] for y in ys for x in xs]
    def base(ix: int, iy: int) -> int:
        return iy * (nx + 1) + ix
    # duplicate nodes on slit for iy > iy_tip
    dup: Dict[Tuple[int, int], int] = {}
    for iy in range(iy_tip + 1, len(ys)):
        dup[(ix_slit, iy)] = len(nodes)
        nodes.append([float(xs[ix_slit]), float(ys[iy])])
    def node_for(ix: int, iy: int, side_right: bool) -> int:
        if ix == ix_slit and iy > iy_tip and side_right:
            return dup[(ix_slit, iy)]
        return base(ix, iy)
    elems = []
    nye = len(ys) - 1
    for ey in range(nye):
        for ex in range(nx):
            side_right = ex >= ix_slit
            # corners bl, br, tr, tl
            n0 = node_for(ex, ey, side_right)
            n1 = node_for(ex + 1, ey, side_right)
            n2 = node_for(ex + 1, ey + 1, side_right)
            n3 = node_for(ex, ey + 1, side_right)
            elems.append([n0, n1, n2, n3])
    mesh = Q4Mesh(np.asarray(nodes, dtype=float), np.asarray(elems, dtype=int), E, nu, t)
    left_nodes = np.nonzero(np.abs(mesh.nodes[:, 0]) < 1e-9)[0]
    right_nodes = np.nonzero(np.abs(mesh.nodes[:, 0] - W) < 1e-9)[0]
    info = {
        "nx": nx, "ny_elems": nye, "xs": xs.tolist(), "ys": ys.tolist(),
        "ix_slit": ix_slit, "iy_tip": iy_tip, "x_tip": float(xs[ix_slit]), "y_tip": float(ys[iy_tip]),
        "n_nodes": mesh.n, "n_elems": mesh.ne, "left_nodes": left_nodes, "right_nodes": right_nodes,
        "elem_grid": (nx, nye),
    }
    return mesh, info


def _damaged_through_crack(mesh: Q4Mesh, D: np.ndarray, info: Dict[str, object], threshold: float = 0.9) -> bool:
    d_elem = np.mean(D, axis=1)
    damaged = d_elem > threshold
    nx, nye = info["elem_grid"]
    ix_slit = info["ix_slit"]
    iy_tip = info["iy_tip"]
    # element index = ey*nx + ex; tip-touching elements: elements around node (ix_slit, iy_tip)
    starts = []
    for ey in (iy_tip - 1, iy_tip):
        for ex in (ix_slit - 1, ix_slit):
            if 0 <= ey < nye and 0 <= ex < nx:
                idx = ey * nx + ex
                if damaged[idx]:
                    starts.append(idx)
    if not starts:
        return False
    seen = set(starts)
    stack = list(starts)
    while stack:
        idx = stack.pop()
        ey, ex = divmod(idx, nx)
        if ey == 0:
            return True
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            xx, yy = ex + dx, ey + dy
            if 0 <= xx < nx and 0 <= yy < nye:
                j = yy * nx + xx
                if damaged[j] and j not in seen:
                    seen.add(j); stack.append(j)
    return False


def fem_fracture(h: float, E: float = 30e9, nu: float = 1.0 / 3.0, Gc: float = 300e3, sigma0: float = 30e6,
                 t: float = 1.0, W: float = 0.6, H: float = 0.3, x_tip: float = 0.3, y_tip: float = 0.15,
                 max_steps: int = 3000, max_delta: float = 0.08, tol_D: float = 2e-4,
                 max_dD_per_step: float = 0.05, max_sweeps: int = 25, verbose: bool = False) -> Dict[str, object]:
    """Quasi-static displacement-controlled Q4 crack-band fracture, fixed A_nominal=0.15 m^2.

    Staggered fixed-point damage solver at each displacement increment:
      solve equilibrium K(D) u = f (Dirichlet BC), update kappa=max(kappa, eps_principal_max),
      D_law = clip((kappa-eps0)/(epsc-eps0),0,0.9999), iterate D with under-relaxation until
      law residual < tol_D. If fixed point fails to converge (limit point / snap instability),
      the displacement increment is halved; if the limit cannot be passed at step < 1e-9 m,
      the run stops honestly as NOT_REACHED (solver_limit) without post-hoc metrics.
    Ledger: W_ext (boundary reaction trapezoid work) = psi_el + E_diss + residual.
    """
    mesh, info = _sent_q4_mesh(h, W, H, x_tip, y_tip, E, nu, t)
    eps0 = sigma0 / E
    epsc_e = np.array([epsc_from_energy_consistency(E, eps0, Gc, float(he)) for he in mesh.elem_h])
    A_nom = (H - y_tip) * t
    left = info["left_nodes"]; right = info["right_nodes"]
    pin = int(np.argmin((mesh.nodes[:, 0] - 0.0) ** 2 + (mesh.nodes[:, 1] - 0.0) ** 2))
    fd_list = [2 * int(n) for n in left] + [2 * int(n) for n in right] + [2 * pin + 1]
    fixed_dofs = np.sort(np.asarray(fd_list, dtype=int))

    def bc_vals(delta: float) -> np.ndarray:
        vals = np.zeros(len(fixed_dofs))
        for k, d in enumerate(fixed_dofs):
            node = int(d // 2)
            comp = int(d % 2)
            if comp == 0:
                if np.abs(mesh.nodes[node, 0]) < 1e-9:
                    vals[k] = -0.5 * delta
                elif np.abs(mesh.nodes[node, 0] - W) < 1e-9:
                    vals[k] = 0.5 * delta
        return vals

    D = np.zeros((mesh.ne, 4))
    kappa_hist = np.zeros((mesh.ne, 4))
    u = np.zeros(2 * mesh.n)
    eps_prev = mesh.gp_strain(u)
    delta = 0.0
    E_diss = 0.0
    W_ext = 0.0
    psi = 0.0
    fint_prev = np.zeros(2 * mesh.n)
    u_prev = u.copy()
    steps = 0
    through = False
    peak_reaction = 0.0
    retries = 0
    max_resid = 0.0
    limit_reached = False
    total_sweeps = 0
    u_unit = mesh.solve(D, fixed_dofs, bc_vals(1.0))
    max_pr_unit = float(np.max(mesh.gp_principal_max(mesh.gp_strain(u_unit))))
    delta_onset = (0.8 * eps0 / max_pr_unit) if max_pr_unit > 0 else 1e-3
    step = max(0.2 * delta_onset, 1e-6)
    while steps < max_steps and delta < max_delta - 1e-15:
        delta_trial = min(delta + step, max_delta)
        bc = bc_vals(delta_trial)
        D_cur = D.copy()
        converged = False
        u_new = u.copy(); eps_new = eps_prev.copy(); kappa_new = kappa_hist.copy(); D_law = D.copy()
        last_resid = 1.0
        for sweep in range(1, max_sweeps + 1):
            total_sweeps += 1
            u_new = mesh.solve(D_cur, fixed_dofs, bc)
            eps_new = mesh.gp_strain(u_new)
            pr = mesh.gp_principal_max(eps_new)
            kappa_new = np.maximum(kappa_hist, pr)
            D_law = np.clip((kappa_new - eps0) / np.maximum(epsc_e[:, None] - eps0, 1e-30), 0.0, 0.9999)
            D_law = np.maximum(D_law, D)
            last_resid = float(np.max(np.abs(D_law - D_cur)))
            if last_resid < tol_D:
                D_cur = D_law
                converged = True
                break
            D_cur = D_cur + 0.5 * (D_law - D_cur)
        if not converged:
            retries += 1
            step *= 0.5
            if step < 1e-9:
                limit_reached = True
                break
            continue
        max_dD = float(np.max(D_law - D))
        if max_dD > max_dD_per_step and step > 1e-9:
            retries += 1
            step *= 0.5
            continue
        # accept committed state
        steps += 1
        delta = delta_trial
        max_resid = max(max_resid, last_resid)
        dD = D_law - D
        eps_mid = 0.5 * (eps_prev + eps_new)
        s_mid = np.einsum("egi,ij,egj->eg", eps_mid, mesh.D0, eps_mid)
        E_diss += float(np.sum(0.5 * dD * s_mid * mesh.gp_volume))
        psi = mesh.strain_energy(eps_new, D_law)
        fint_new = mesh.internal_force(u_new, D_law)
        du_fixed = (u_new - u_prev)[fixed_dofs]
        f_avg_fixed = 0.5 * (fint_prev[fixed_dofs] + fint_new[fixed_dofs])
        W_ext += float(np.dot(f_avg_fixed, du_fixed))
        fint_prev = fint_new
        u_prev = u_new.copy()
        D = D_law
        kappa_hist = kappa_new
        u = u_new
        eps_prev = eps_new
        reaction = float(abs(np.sum(fint_new[2 * right])))
        peak_reaction = max(peak_reaction, reaction)
        if _damaged_through_crack(mesh, D, info, threshold=0.9):
            through = True
        if verbose and (steps % 100 == 0 or through):
            print(f"fem h={h} step={steps} delta={delta:.6g} Dmax={np.max(D):.3f} through={through} Ediss={E_diss:.4g} psi={psi:.4g} W={W_ext:.4g} step_now={step:.3g} sweeps={sweep}")
        if through:
            break
        if max_dD < 0.01:
            step = min(step * 1.25, max_delta * 0.02)
        elif max_dD > 0.04:
            step *= 0.8
        if delta + step > max_delta:
            step = max_delta - delta
    G_f_nom = E_diss / A_nom
    elem_damaged = float(np.mean(np.mean(D, axis=1) > 0.9))
    dmg_area = float(np.sum((np.mean(D, axis=1) > 0.5) * mesh.elem_area))
    return {
        "model": "fem_crack_band", "h_nominal_m": float(h), "elem_h_min_m": float(mesh.elem_h.min()),
        "elem_h_max_m": float(mesh.elem_h.max()), "E_Pa": E, "nu": nu, "Gc_target_J_m2": Gc,
        "sigma0_Pa": sigma0, "eps0": eps0, "epsc_by_elem_min": float(epsc_e.min()),
        "epsc_by_elem_max": float(epsc_e.max()),
        "A_nominal_m2": float(A_nom), "n_nodes": mesh.n, "n_elems": mesh.ne,
        "nx": info["nx"], "ny_elems": info["ny_elems"], "y_tip_actual": info["y_tip"],
        "through_crack": bool(through), "solver_limit_reached": bool(limit_reached),
        "steps": steps, "retries": retries, "total_sweeps": int(total_sweeps),
        "max_law_residual_at_accept": float(max_resid),
        "final_delta_m": float(delta),
        "E_diss_J": float(E_diss), "psi_el_final_J": float(psi), "W_ext_J": float(W_ext),
        "ledger_residual_J": float(W_ext - (E_diss + psi)),
        "ledger_residual_rel": float(abs(W_ext - (E_diss + psi)) / max(abs(W_ext), 1e-300)),
        "G_f_nom_J_m2": float(G_f_nom), "G_f_over_Gc": float(G_f_nom / Gc),
        "peak_reaction_N": float(peak_reaction),
        "damaged_elem_fraction_gt_0.9": elem_damaged,
        "damaged_area_D_gt_0.5_m2": dmg_area,
        "D_final_max": float(np.max(D)),
    }
