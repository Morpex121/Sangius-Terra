"""Independent linear-elastic FEM compliance reference for LEFM peak load:
zero-width slit geometry (duplicated nodes), plane stress, affine grip BC.
G = dU/dy_tip (displacement control, unit thickness) at fixed remote strain;
critical remote strain eps_c = sqrt(Gc / (G/eps^2)); sigma_c = E * eps_c.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from . import damage_fem


def _solve_elastic_mesh(mesh, E, nu, eps=1e-3, thickness=1.0):
    X = mesh["X"]; tris = mesh["tris"]; B = mesh["B"]; area = mesh["area"]
    f = E / (1.0 - nu * nu)
    D = f * np.array([[1.0, nu, 0.0], [nu, 1.0, 0.0], [0.0, 0.0, (1.0 - nu) / 2.0]])
    ne = len(tris)
    Ke = (area * thickness)[:, None, None] * np.einsum("epk,pq,eqm->ekm", B, D, B)
    dofs = np.zeros((ne, 6), dtype=np.int64)
    for k in range(3):
        dofs[:, 2 * k] = 2 * tris[:, k]
        dofs[:, 2 * k + 1] = 2 * tris[:, k] + 1
    rows, cols, vals = [], [], []
    for a in range(6):
        for b in range(6):
            rows.append(dofs[:, a]); cols.append(dofs[:, b]); vals.append(Ke[:, a, b])
    K = sp.coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))),
                      shape=(2 * len(X), 2 * len(X))).tocsr()
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    xc, yc = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    left = X[:, 0] <= x0 + 1e-9
    right = X[:, 0] >= x1 - 1e-9
    u = np.zeros((len(X), 2))
    u[:, 0] = eps * (X[:, 0] - xc)
    u[:, 1] = -nu * eps * (X[:, 1] - yc)
    fixed = []
    for n in np.where(left | right)[0]:
        fixed += [2 * int(n), 2 * int(n) + 1]
    fixed = sorted(set(fixed))
    free = np.array([d for d in range(2 * len(X)) if d not in set(fixed)], dtype=int)
    u_flat = u.ravel()
    rhs = -(K[free][:, fixed] @ u_flat[fixed])
    u_new = u_flat.copy()
    if len(free):
        u_new[free] = spla.spsolve(K[free][:, free].tocsc(), rhs)
    U = 0.5 * float(u_new @ (K @ u_new))
    f_int = (K @ u_new).reshape(-1, 2)
    area_force = (y1 - y0) * thickness
    sig = 0.5 * (float(np.sum(f_int[right, 0])) - float(np.sum(f_int[left, 0]))) / area_force
    return {"U": U, "sigma": sig, "u": u_new.reshape(-1, 2), "n_dof": 2 * len(X),
            "n_nodes": len(X), "n_elem": ne}


def lefm_sen_tension(Lx=0.6, Ly=0.3, y_tip=0.15, h=0.005, E=30e9, nu=1 / 3,
                     Gc=300e3, eps=1e-3, thickness=1.0, side="top"):
    """Compliance derivative G = dU/dy_tip (top-edge slit) for SEN."""
    # central difference by one mesh step
    def U_at(yt):
        m0 = damage_fem.mesh_rect(Lx, Ly, h, diag="/")
        m = damage_fem.apply_vertical_slit(m0, Lx / 2.0, yt, side)
        r = _solve_elastic_mesh(m, E, nu, eps=eps, thickness=thickness)
        return r
    r0 = U_at(y_tip)
    rp = U_at(y_tip + h)
    rm = U_at(y_tip - h)
    dU_dytip = (rp["U"] - rm["U"]) / (2.0 * h)
    # for top-side slit: a = Ly - y_tip; G = -dU/da = +dU/dy_tip
    G_per_eps2 = dU_dytip / (eps * eps)
    eps_c = float(np.sqrt(Gc / max(G_per_eps2, 1e-30)))
    sigma_c = E * eps_c
    # also compliance of unit tension check sigma/(E eps)
    E_eff_ratio = r0["sigma"] / (E * eps)
    sigma_nom_c = (r0["sigma"] / eps) * eps_c  # nominal grip stress at critical strain
    return {"G_per_eps2_J_m2": G_per_eps2, "eps_c": eps_c,
            "sigma_c_LEFM_Pa": sigma_c, "sigma_c_nominal_LEFM_Pa": sigma_nom_c,
            "E_eff_over_E": E_eff_ratio,
            "U_center": r0["U"], "U_plus": rp["U"], "U_minus": rm["U"],
            "h": h, "n_dof": r0["n_dof"], "n_elem": r0["n_elem"]}
