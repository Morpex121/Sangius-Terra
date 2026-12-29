"""2D bond-based peridynamics (PD) on triangular lattice: affine patch and cantilever."""
from __future__ import annotations

import math
from typing import Dict, Optional

import numpy as np
from scipy.spatial import cKDTree

from .lattice import triangular_geometry, assemble_axial_stiffness, solve_dirichlet, per_node_virial_stress, free_nodes_to_dofs, cantilever_test
from .oracles import pd_cell_bonds, lattice_elastic_constants, plane_stress_C


def pd_stiffness_from_E(E: float, a: float, horizon_factor: float = 3.0, t: float = 1.0):
    vecs, area = pd_cell_bonds(a, horizon_factor * a * (1.0 + 1e-9))
    c1 = lattice_elastic_constants(vecs, area, 1.0)
    k = E * t / c1["E"]
    ck = lattice_elastic_constants(vecs, area, k)
    return float(k), ck, len(vecs)


def pd_horizon_bonds(nodes: np.ndarray, a: float, horizon_factor: float = 3.0) -> np.ndarray:
    tree = cKDTree(nodes)
    pairs = tree.query_pairs(r=horizon_factor * a * (1.0 + 1e-9), output_type="ndarray")
    if len(pairs) == 0:
        return pairs.astype(int)
    d = np.linalg.norm(nodes[pairs[:, 0]] - nodes[pairs[:, 1]], axis=1)
    pairs = pairs[d > 1e-12]
    return np.sort(pairs, axis=1).astype(int)


def pd_affine_patch_test(a: float = 0.02, nx: int = 14, ny: int = 12, E: float = 30e9,
                         horizon_factor: float = 3.0, t: float = 1.0,
                         eps: Optional[np.ndarray] = None) -> Dict[str, object]:
    if eps is None:
        eps = np.array([[1.0e-3, 0.4e-3], [0.4e-3, 0.5e-3]])
    W = (nx - 1) * a
    H = (ny - 1) * (math.sqrt(3.0) / 2.0) * a
    nodes, _ = triangular_geometry(W, H, a)
    bonds = pd_horizon_bonds(nodes, a, horizon_factor)
    k, ck, nb_cell = pd_stiffness_from_E(E, a, horizon_factor, t)
    delta = horizon_factor * a
    x, y = nodes[:, 0], nodes[:, 1]
    margin = delta + 0.05 * a
    bnd = (x <= x.min() + margin) | (x >= x.max() - margin) | (y <= y.min() + margin) | (y >= y.max() - margin)
    free_nodes = np.nonzero(~bnd)[0]
    if len(free_nodes) == 0:
        raise ValueError("PD patch too small for horizon ring")
    u_aff = np.zeros((len(nodes), 2))
    u_aff[:, 0] = eps[0, 0] * x + eps[0, 1] * y
    u_aff[:, 1] = eps[1, 0] * x + eps[1, 1] * y
    K = assemble_axial_stiffness(nodes, bonds, k)
    fixed_dofs = np.where(np.repeat(bnd, 2))[0]
    u_bc = u_aff.reshape(-1)
    sol = solve_dirichlet(K, np.zeros(2 * len(nodes)), fixed_dofs, u_bc[fixed_dofs])
    rel_disp = float(np.linalg.norm(sol - u_bc) / max(np.linalg.norm(u_bc), 1e-300))
    res = K @ u_bc
    free_dofs = free_nodes_to_dofs(free_nodes)
    frel = float(np.linalg.norm(res[free_dofs]) / max(np.linalg.norm(K @ u_bc), 1e-300))
    cell_area = math.sqrt(3.0) / 2.0 * a * a
    sig_v = per_node_virial_stress(nodes, bonds, u_aff, k, free_nodes, cell_area, t)
    C = plane_stress_C(E, 1.0 / 3.0)
    voigt = np.array([eps[0, 0], eps[1, 1], 2.0 * eps[0, 1]])
    sig_a = C @ voigt
    rel_stress = float(np.linalg.norm(sig_v - sig_a) / max(np.linalg.norm(sig_a), 1e-300))
    theta = 0.1
    ur = np.zeros_like(nodes)
    ur[:, 0] = 3.0 - theta * nodes[:, 1]
    ur[:, 1] = -2.0 + theta * nodes[:, 0]
    sig_r = per_node_virial_stress(nodes, bonds, ur, k, free_nodes, cell_area, t)
    rel_rigid = float(np.linalg.norm(sig_r) / max(np.linalg.norm(sig_a), 1e-300))
    return {
        "model": "peridynamics", "a_m": a, "horizon_m": delta, "horizon_factor": horizon_factor,
        "n_nodes": int(len(nodes)), "n_bonds": int(len(bonds)), "bonds_per_cell": int(nb_cell),
        "k_N_m": float(k), "oracle_constants": ck, "eps": eps.tolist(),
        "n_free_nodes": int(len(free_nodes)),
        "displacement_rel_error": rel_disp, "free_force_residual_rel": frel,
        "stress_virial_Pa": sig_v.tolist(), "stress_analytic_Pa": sig_a.tolist(),
        "stress_rel_error": rel_stress, "rigid_motion_stress_rel": rel_rigid,
    }


def pd_cantilever_test(spacings, L: float = 0.5, H: float = 0.05, P: float = 1000.0,
                       E: float = 30e9, horizon_factor: float = 3.0, t: float = 1.0):
    return cantilever_test("peridynamics", L, H, P, E, 1.0 / 3.0, spacings, t=t, horizon_factor=horizon_factor)
