"""Quasi-static triangular axial-bond lattice (LAT) and geometry helpers."""
from __future__ import annotations

import math
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla
from scipy.spatial import cKDTree

from .oracles import lattice_elastic_constants, triangular_cell_bonds, plane_stress_C


def triangular_geometry(W: float, H: float, a: float, y_min: float = 0.0) -> Tuple[np.ndarray, np.ndarray]:
    """Rectangular clipped triangular lattice with nearest-neighbor bonds length a."""
    dy = math.sqrt(3.0) * a / 2.0
    pts = []
    ny = int(math.floor(H / dy + 1e-9)) + 1
    for j in range(ny):
        y = j * dy
        off = 0.5 * a if (j % 2) else 0.0
        xs = np.arange(0.0, W + 1e-9, a) + off
        xs = xs[xs <= W + 1e-9]
        for x in xs:
            pts.append([float(x), float(y)])
    nodes = np.asarray(pts, dtype=float)
    tree = cKDTree(nodes)
    pairs = tree.query_pairs(r=a * 1.05, output_type="ndarray")
    if len(pairs) == 0:
        return nodes, np.zeros((0, 2), dtype=int)
    d = np.linalg.norm(nodes[pairs[:, 0]] - nodes[pairs[:, 1]], axis=1)
    mask = (d > a * 0.95) & (d < a * 1.05)
    bonds = pairs[mask]
    bonds = np.sort(bonds, axis=1)
    return nodes, bonds.astype(int)


def bond_stiffness_from_E(E: float, t: float = 1.0) -> Tuple[float, Dict[str, float]]:
    """Choose axial bond stiffness k so the lattice effective E equals E; oracle-derived."""
    vecs, area = triangular_cell_bonds(1.0)
    # Use unit spacing cell for constants; k is independent of spacing.
    c1 = lattice_elastic_constants(vecs, area, 1.0)
    k = E * t / c1["E"]
    ck = lattice_elastic_constants(vecs, area, k)
    return float(k), ck


def node_mass(rho: float, a: float, t: float = 1.0) -> float:
    return float(rho * (math.sqrt(3.0) / 2.0) * a * a * t)


def assemble_axial_stiffness(nodes: np.ndarray, bonds: np.ndarray, k: float, active: Optional[np.ndarray] = None) -> sp.csr_matrix:
    n = len(nodes)
    if active is None:
        active = np.ones(len(bonds), dtype=bool)
    b = bonds[active]
    if len(b) == 0:
        return sp.csr_matrix((2 * n, 2 * n))
    d = nodes[b[:, 1]] - nodes[b[:, 0]]
    L = np.linalg.norm(d, axis=1)
    nvec = d / L[:, None]
    nx, ny = nvec[:, 0], nvec[:, 1]
    # element 4x4 stiffness k * [n n^T, -n n^T; -n n^T, n n^T]
    rows = []
    cols = []
    vals = []
    dofs = np.stack([2 * b[:, 0], 2 * b[:, 0] + 1, 2 * b[:, 1], 2 * b[:, 1] + 1], axis=1)
    comp = [nx * nx, nx * ny, ny * ny, nx * ny]
    # entries: block (a,b) sign (+ for 0/1 vs 2/3; - cross); top-left = [nxnx nxny; nxny nyny]
    blocks = {
        (0, 0): (nx * nx, nx * ny, nx * ny, ny * ny),
        (1, 1): (nx * nx, nx * ny, nx * ny, ny * ny),
        (0, 1): (-nx * nx, -nx * ny, -nx * ny, -ny * ny),
        (1, 0): (-nx * nx, -nx * ny, -nx * ny, -ny * ny),
    }
    for (ba, bb), (v00, v01, v10, v11) in blocks.items():
        r0 = dofs[:, 2 * ba + 0]
        c0 = dofs[:, 2 * bb + 0]
        r1 = dofs[:, 2 * ba + 1]
        c1 = dofs[:, 2 * bb + 1]
        rows.extend([r0, r0, r1, r1])
        cols.extend([c0, c1, c0, c1])
        vals.extend([v00 * k, v01 * k, v10 * k, v11 * k])
    rows = np.concatenate(rows)
    cols = np.concatenate(cols)
    vals = np.concatenate(vals)
    K = sp.coo_matrix((vals, (rows, cols)), shape=(2 * n, 2 * n)).tocsr()
    return K


def solve_dirichlet(K: sp.csr_matrix, f: np.ndarray, fixed_dofs: np.ndarray, fixed_vals: np.ndarray,
                    reg_diag: float = 0.0) -> np.ndarray:
    ndof = len(f)
    free = np.ones(ndof, dtype=bool)
    free[fixed_dofs] = False
    u = np.zeros(ndof, dtype=float)
    u[fixed_dofs] = fixed_vals
    if np.any(free):
        rhs = f[free] - K[free][:, fixed_dofs] @ fixed_vals
        Kff = K[free][:, free].tocsc()
        if reg_diag > 0.0:
            Kff = Kff + reg_diag * sp.eye(Kff.shape[0], format="csc")
        u[free] = spla.spsolve(Kff, rhs)
    return u


def affine_stress_virial(nodes: np.ndarray, bonds: np.ndarray, u: np.ndarray, k: float, area_region: float, t: float = 1.0,
                         bond_mask: Optional[np.ndarray] = None) -> np.ndarray:
    """Volume-averaged virial stress [xx, yy, xy] from axial bond forces (sum over bonds once)."""
    if bond_mask is None:
        bond_mask = np.ones(len(bonds), dtype=bool)
    b = bonds[bond_mask]
    r = nodes[b[:, 1]] - nodes[b[:, 0]]
    L = np.linalg.norm(r, axis=1)
    n = r / L[:, None]
    uu = np.asarray(u, dtype=float).reshape(-1, 2)
    du = uu[b[:, 1]] - uu[b[:, 0]]
    ext = np.sum(du * n, axis=1)
    fmag = k * ext  # force on i toward j if positive
    fvec = fmag[:, None] * n  # force on i from j
    # virial per bond = f_i outer r_ij with r_ij = x_j - x_i; tension positive -> positive stress
    rvec = r
    sxx = np.sum(fvec[:, 0] * rvec[:, 0])
    syy = np.sum(fvec[:, 1] * rvec[:, 1])
    sxy = 0.5 * np.sum(fvec[:, 0] * rvec[:, 1] + fvec[:, 1] * rvec[:, 0])
    V = area_region * t
    return np.array([sxx, syy, sxy]) / V


def per_node_virial_stress(nodes: np.ndarray, bonds: np.ndarray, u: np.ndarray, k: float,
                           selected_nodes: np.ndarray, cell_area: float, t: float = 1.0) -> np.ndarray:
    """Average per-node virial stress over selected full-neighborhood nodes.

    For a node with full coordination, sigma = (1/(2*A_cell*t)) * sum_incident (f_i outer r_ij).
    Each bond contributes f_i outer r_ij = k*ext*n outer r to BOTH endpoints, so incident sum works.
    """
    uu = np.asarray(u, dtype=float).reshape(-1, 2)
    sig = np.zeros(3, dtype=float)
    cnt = 0
    b0 = bonds[:, 0]
    b1 = bonds[:, 1]
    for node in selected_nodes:
        inc = np.nonzero((b0 == node) | (b1 == node))[0]
        if len(inc) == 0:
            continue
        i = b0[inc]
        j = b1[inc]
        r = nodes[j] - nodes[i]
        L = np.linalg.norm(r, axis=1)
        n = r / L[:, None]
        du = uu[j] - uu[i]
        ext = np.sum(du * n, axis=1)
        fvec = (k * ext)[:, None] * n
        sxx = np.sum(fvec[:, 0] * r[:, 0])
        syy = np.sum(fvec[:, 1] * r[:, 1])
        sxy = 0.5 * np.sum(fvec[:, 0] * r[:, 1] + fvec[:, 1] * r[:, 0])
        sig += np.array([sxx, syy, sxy])
        cnt += 1
    if cnt == 0:
        return np.full(3, np.nan)
    sig /= (2.0 * cell_area * t * cnt)
    return sig


def affine_patch_test(a: float = 0.02, nx: int = 12, ny: int = 8, E: float = 30e9, nu: float = 1.0 / 3.0,
                      t: float = 1.0, eps: Optional[np.ndarray] = None) -> Dict[str, object]:
    """Dirichlet ring affine patch for a triangular lattice; independent analytic reference."""
    if eps is None:
        eps = np.array([[1.0e-3, 0.4e-3], [0.4e-3, 0.5e-3]])
    W, H = (nx - 1) * a, (ny - 1) * (math.sqrt(3.0) / 2.0) * a
    nodes, bonds = triangular_geometry(W, H, a)
    # remove clipped extra points? rectangular bounds
    k, ck = bond_stiffness_from_E(E, t)
    # boundary ring: nodes within a*1.01 of rectangle boundary
    x, y = nodes[:, 0], nodes[:, 1]
    margin = 1.01 * a
    bnd = (x <= margin) | (x >= x.max() - margin) | (y <= margin) | (y >= y.max() - margin)
    free_nodes = np.nonzero(~bnd)[0]
    C = plane_stress_C(E, nu)
    # affine displacement u_i = eps * x_i (rotate/translate test separately)
    u_aff = np.zeros((len(nodes), 2))
    u_aff[:, 0] = eps[0, 0] * x + eps[0, 1] * y
    u_aff[:, 1] = eps[1, 0] * x + eps[1, 1] * y
    K = assemble_axial_stiffness(nodes, bonds, k)
    fixed_dofs = np.where(np.repeat(bnd, 2))[0]
    # fixed values at boundary, zero force at free nodes
    u_bc = u_aff.reshape(-1)
    f = np.zeros(2 * len(nodes))
    sol = solve_dirichlet(K, f, fixed_dofs, u_bc[fixed_dofs])
    u = sol.reshape(-1, 2)
    rel_disp = float(np.linalg.norm(sol - u_aff.reshape(-1)) / max(np.linalg.norm(u_aff.reshape(-1)), 1e-300))
    # residual force at free nodes under affine state (should be ~0)
    if len(free_nodes) > 0:
        res = K @ u_aff.reshape(-1)
        frel = float(np.linalg.norm(res[free_nodes_to_dofs(free_nodes)]) / max(np.linalg.norm(K @ u_aff.reshape(-1)), 1e-300))
    else:
        frel = 0.0
    # stress: average per-node virial over free interior nodes (full neighborhood).
    cell_area = math.sqrt(3.0) / 2.0 * a * a
    if len(free_nodes) > 0:
        selected = free_nodes
    else:
        selected = np.arange(len(nodes))
    sig_virial = per_node_virial_stress(nodes, bonds, u_aff, k, selected, cell_area, t)
    voigt = np.array([eps[0, 0], eps[1, 1], 2.0 * eps[0, 1]])
    sig_analytic = C @ voigt
    rel_stress = float(np.linalg.norm(sig_virial - sig_analytic) / max(np.linalg.norm(sig_analytic), 1e-300))
    # rigid motion: translation + infinitesimal rotation u = t + theta*(-y, x): exact zero strain
    theta = 0.1
    ur = np.zeros_like(nodes)
    ur[:, 0] = 3.0 - theta * nodes[:, 1]
    ur[:, 1] = -2.0 + theta * nodes[:, 0]
    sig_rigid = per_node_virial_stress(nodes, bonds, ur, k, selected, cell_area, t)
    rel_rigid = float(np.linalg.norm(sig_rigid) / max(np.linalg.norm(sig_analytic), 1e-300))
    return {
        "model": "lattice",
        "n_nodes": int(len(nodes)), "n_bonds": int(len(bonds)),
        "k_N_m": float(k), "oracle_constants": ck,
        "eps": eps.tolist(),
        "displacement_rel_error": rel_disp,
        "free_force_residual_rel": frel,
        "stress_virial_Pa": sig_virial.tolist(),
        "stress_analytic_Pa": sig_analytic.tolist(),
        "stress_rel_error": rel_stress,
        "rigid_motion_stress_rel": rel_rigid,
        "n_free_nodes": int(len(free_nodes)),
    }


def free_nodes_to_dofs(nodes_idx: np.ndarray) -> np.ndarray:
    return np.sort(np.concatenate([2 * nodes_idx, 2 * nodes_idx + 1]))


def cantilever_test(model: str, L: float, H: float, P: float, E: float, nu: float, spacings: Sequence[float], t: float = 1.0,
                    horizon_factor: float = 0.0) -> List[Dict[str, object]]:
    """Cantilever static solve for lattice (horizon_factor=0) or bond-based PD (horizon>0).

    The beam is clamped at the left edge and loaded vertically at the right edge.
    For PD, all nodes within horizon_factor*a of left clamp are fixed and bonds use all
    neighbors within horizon; for lattice, horizon=nearest-neighbor only.
    """
    rows_out = []
    for a in spacings:
        nodes, bonds = triangular_geometry(L, H, a)
        k, ck = bond_stiffness_from_E(E, t)
        x, y = nodes[:, 0], nodes[:, 1]
        if horizon_factor > 0.0:
            # rebuild bonds with horizon and calibrate k for PD bond set
            tree = cKDTree(nodes)
            pairs = tree.query_pairs(r=horizon_factor * a * (1.0 + 1e-9), output_type="ndarray")
            d = np.linalg.norm(nodes[pairs[:, 0]] - nodes[pairs[:, 1]], axis=1)
            pairs = pairs[d > 1e-12]
            bonds = np.sort(pairs, axis=1)
            from .oracles import pd_cell_bonds, lattice_elastic_constants
            vecs, area = pd_cell_bonds(a, horizon_factor * a * (1.0 + 1e-9))
            c1 = lattice_elastic_constants(vecs, area, 1.0)
            k = E * t / c1["E"]
            ck = lattice_elastic_constants(vecs, area, k)
        clamp = x <= 0.6 * a
        load_nodes = np.nonzero(x >= x.max() - 0.6 * a)[0]
        K = assemble_axial_stiffness(nodes, bonds, k)
        fixed_nodes = np.nonzero(clamp)[0]
        fixed_dofs = free_nodes_to_dofs(fixed_nodes)
        f = np.zeros(2 * len(nodes))
        fy_each = -P / len(load_nodes)
        f[2 * load_nodes + 1] = fy_each
        u = solve_dirichlet(K, f, fixed_dofs, np.zeros(len(fixed_dofs)))
        uy = u.reshape(-1, 2)[:, 1]
        tip_nodes = load_nodes
        tip = float(np.mean(uy[tip_nodes]))
        rows_out.append({
            "model": model, "spacing_m": float(a), "n_nodes": int(len(nodes)), "n_bonds": int(len(bonds)),
            "k_N_m": float(k), "oracle_constants": ck, "n_fixed": int(len(fixed_nodes)),
            "n_loaded": int(len(load_nodes)), "tip_deflection_m": tip,
            "x_max_m": float(x.max()), "y_max_m": float(y.max()),
        })
    return rows_out


def sent_geometry(a: float, W: float = 0.6, H: float = 0.3, x_notch: float = 0.3, y_tip: float = 0.15) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Triangular lattice SENT geometry with a true zero-width vertical slit at x_notch from y_tip to top.

    Nodes lying on the slit line above y_tip are duplicated (left/right copies) so the crack
    faces share no nodes; bonds attached to such a node are routed to the copy on the side of
    the other endpoint. Bonds strictly crossing x_notch above y_tip are removed.
    """
    base_nodes, base_bonds = triangular_geometry(W, H, a)
    nodes = [list(map(float, p)) for p in base_nodes]
    n_base = len(nodes)
    tol = 1e-7 * a
    slit_node: Dict[int, int] = {}
    dup_id: Dict[int, int] = {}
    for i in range(n_base):
        if abs(base_nodes[i, 0] - x_notch) <= tol and base_nodes[i, 1] > y_tip + tol:
            slit_node[i] = i
            dup = len(nodes)
            nodes.append(list(map(float, base_nodes[i])))
            dup_id[i] = dup
    def side_of(x: float) -> int:
        if x < x_notch - tol:
            return -1
        if x > x_notch + tol:
            return 1
        return 0
    new_bonds = []
    for (i, j) in base_bonds:
        i = int(i); j = int(j)
        xi, yi = base_nodes[i]
        xj, yj = base_nodes[j]
        si, sj = side_of(xi), side_of(xj)
        # slit node above tip: route endpoint to the side of the other endpoint
        ni, nj = i, j
        if i in slit_node and sj != 0:
            if sj > 0:
                nj = j if j not in slit_node else dup_id[j]
                ni = dup_id[i]
            else:
                ni = i; nj = j
        elif j in slit_node and si != 0:
            if si > 0:
                ni = i; nj = dup_id[j]
            else:
                ni = i; nj = j
        # get effective sides after routing
        def eff_side(node_id: int, orig_side: int) -> int:
            if orig_side != 0:
                return orig_side
            return 0
        # determine coordinates of routed endpoints
        p_i = np.asarray(nodes[ni]); p_j = np.asarray(nodes[nj])
        s_i = side_of(p_i[0]); s_j = side_of(p_j[0])
        if s_i == 0 and s_j == 0:
            # both on slit line (not expected for nearest-neighbor triangular lattice) -> keep left copy
            new_bonds.append((ni, nj)); continue
        if s_i * s_j < 0:
            # bond crosses the slit line; remove if intersection is above y_tip
            span = p_j[0] - p_i[0]
            if abs(span) > 1e-15:
                frac = (x_notch - p_i[0]) / span
                y_int = p_i[1] + frac * (p_j[1] - p_i[1])
            else:
                y_int = 0.5 * (p_i[1] + p_j[1])
            if y_int > y_tip + tol:
                continue
            new_bonds.append((ni, nj))
        else:
            # same side (or one endpoint on slit routed to same side)
            new_bonds.append((ni, nj))
    nodes_arr = np.asarray(nodes, dtype=float)
    # canonicalize bond orientation i<j
    b2 = []
    for (i, j) in new_bonds:
        if i == j:
            continue
        if i > j:
            i, j = j, i
        b2.append((i, j))
    bonds2 = np.asarray(sorted(set(b2)), dtype=int).reshape(-1, 2) if b2 else np.zeros((0, 2), dtype=int)
    xmin, xmax = nodes_arr[:, 0].min(), nodes_arr[:, 0].max()
    left = np.nonzero(nodes_arr[:, 0] <= xmin + 0.6 * a)[0]
    right = np.nonzero(nodes_arr[:, 0] >= xmax - 0.6 * a)[0]
    return nodes_arr, bonds2, left, right


def connected_groups(n_nodes: int, bonds: np.ndarray, active: np.ndarray, group_a: np.ndarray, group_b: np.ndarray) -> bool:
    """Return True if any node of group_a is connected to any node of group_b through active bonds."""
    adj: List[List[int]] = [[] for _ in range(n_nodes)]
    for (i, j) in bonds[active]:
        adj[int(i)].append(int(j))
        adj[int(j)].append(int(i))
    seen = np.zeros(n_nodes, dtype=bool)
    target = set(int(x) for x in group_b)
    stack = [int(i) for i in group_a]
    for s in stack:
        seen[s] = True
    while stack:
        u = stack.pop()
        if u in target:
            return True
        for v in adj[u]:
            if not seen[v]:
                seen[v] = True
                stack.append(v)
    return False


def fracture_lattice(a: float, E: float, Gc: float, t: float = 1.0, W: float = 0.6, H: float = 0.3,
                     x_notch: float = 0.3, y_tip: float = 0.15, n_c_per_m: float = 0.0,
                     max_breaks: int = 4000, verbose: bool = False) -> Dict[str, object]:
    """Quasi-static displacement-controlled SENT fracture for LAT with fixed A_nominal=0.15 m^2.

    Bond failure strain s_c is calibrated from Gc and pre-declared nominal vertical plane crossing
    density n_c (independent oracle): e_b = Gc * t / n_c; s_c = sqrt(2 e_b/(k L0^2)).
    Loading: left boundary ux=-delta/2, right boundary ux=+delta/2; displacement is advanced to
    the next bond-failure threshold using linear scaling of the current tangent solution; all
    bonds above threshold break (brittle, no healing), system re-equilibrates at the same delta.
    """
    nodes, bonds, left, right = sent_geometry(a, W, H, x_notch, y_tip)
    k, ck = bond_stiffness_from_E(E, t)
    L0_arr = np.linalg.norm(nodes[bonds[:, 0]] - nodes[bonds[:, 1]], axis=1)
    L0 = float(L0_arr.mean())
    if n_c_per_m <= 0.0:
        raise ValueError("n_c_per_m must be provided by independent crossing oracle")
    e_b = Gc * t / n_c_per_m
    s_c = math.sqrt(2.0 * e_b / (k * L0 * L0))
    A_nom = (H - y_tip) * t
    active = np.ones(len(bonds), dtype=bool)
    pin_node = int(left[0]) if len(left) > 0 else 0
    n_left = len(left)

    def solve_at(delta: float, active_mask: np.ndarray) -> Tuple[np.ndarray, sp.csr_matrix]:
        K = assemble_axial_stiffness(nodes, bonds, k, active_mask)
        fixed_dofs = []
        fixed_vals = []
        for n in left:
            fixed_dofs.append(2 * int(n)); fixed_vals.append(-0.5 * delta)
        for n in right:
            fixed_dofs.append(2 * int(n)); fixed_vals.append(0.5 * delta)
        fixed_dofs.append(2 * pin_node + 1); fixed_vals.append(0.0)
        u = solve_dirichlet(K, np.zeros(2 * len(nodes)), np.asarray(fixed_dofs, dtype=int), np.asarray(fixed_vals, dtype=float),
                            reg_diag=1e-7 * k)
        return u, K

    def bond_strains(u: np.ndarray, active_mask: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
        b = np.nonzero(active_mask)[0]
        r = nodes[bonds[b, 1]] - nodes[bonds[b, 0]]
        L = np.linalg.norm(r, axis=1)
        n = r / L[:, None]
        du = u.reshape(-1, 2)[bonds[b, 1]] - u.reshape(-1, 2)[bonds[b, 0]]
        ext = np.sum(du * n, axis=1)
        return b, ext / L, ext

    def reaction(u: np.ndarray, active_mask: np.ndarray) -> float:
        K = assemble_axial_stiffness(nodes, bonds, k, active_mask)
        f = K @ u
        rx = sum(f[2 * int(n)] for n in right)
        return float(abs(rx))

    delta = 0.0
    u, K = solve_at(0.0, active)
    E_frac = 0.0
    W_ext = 0.0
    R_prev = 0.0
    broke_total = 0
    events = 0
    through = False
    solver_limit = False
    crack_bonds: List[int] = []
    # linear response per unit delta for first advance
    u_unit, _ = solve_at(1.0, active)
    b_all, s_unit, _ = bond_strains(u_unit, active)
    max_unit = float(np.max(s_unit)) if len(s_unit) else 0.0
    if max_unit <= 0:
        raise RuntimeError("no tensile strain response in lattice specimen")
    delta = (s_c / max_unit) * (1.0 + 1e-9)
    while events < max_breaks:
        u, K = solve_at(delta, active)
        # break all bonds over threshold at this delta (cascade at fixed delta; zero work)
        any_break = False
        while True:
            b, strains, exts = bond_strains(u, active)
            over = strains > s_c * (1.0 - 1e-12)
            if not np.any(over):
                break
            idx = b[over]
            for kk, bi in enumerate(idx):
                ext = float(exts[over][kk])
                E_frac += 0.5 * k * ext * ext
                active[bi] = False
                broke_total += 1
                crack_bonds.append(int(bi))
                if verbose:
                    mid = 0.5 * (nodes[bonds[bi, 0]] + nodes[bonds[bi, 1]])
                    print("   break bond", int(bi), "mid", mid.tolist(), "ext", ext, "strain", float(ext / L0_arr[bi]))
            any_break = True
            u, K = solve_at(delta, active)
            if not connected_groups(len(nodes), bonds, active, left, right):
                through = True
                break
        if through:
            events += 1
            break
        if any_break:
            events += 1
            R_after = reaction(u, active)
            R_prev = R_after
        if verbose:
            print("lat event", events, "delta", delta, "broken", broke_total, "through", through, "active", int(active.sum()))
        # advance to next threshold
        b, strains, exts = bond_strains(u, active)
        if len(b) == 0:
            break
        finite = np.all(np.isfinite(strains))
        if not finite:
            solver_limit = True
            break
        max_s = float(np.max(strains))
        if max_s <= 0:
            delta *= 1.01
            delta += 1e-9
            continue
        delta_next = delta * (s_c / max_s) * (1.0 + 1e-8)
        if (not math.isfinite(delta_next)) or delta_next > delta * 10.0:
            # zero/near-zero tangent response: central-force truss formed a mechanism after bond
            # removal (no increasing strain with boundary displacement). Stop honestly.
            solver_limit = True
            break
        # work over this linear delta advance: R scales linearly with delta at fixed stiffness
        u_next, _ = solve_at(delta_next, active)
        if not np.all(np.isfinite(u_next)):
            solver_limit = True
            break
        R_next = reaction(u_next, active)
        W_ext += 0.5 * (R_prev + R_next) * (delta_next - delta)
        R_prev = R_next
        delta = delta_next
    # final state energies
    b, strains_f, exts_f = bond_strains(u, active)
    U_el = float(0.5 * k * np.sum(exts_f * exts_f))
    G_f_nom = E_frac / A_nom
    br = np.asarray(crack_bonds, dtype=int)
    actual_len = 0.0
    bbox = None
    if len(br) > 0:
        rb = nodes[bonds[br, 1]] - nodes[bonds[br, 0]]
        actual_len = float(np.sum(np.linalg.norm(rb, axis=1)))
        mids = 0.5 * (nodes[bonds[br, 0]] + nodes[bonds[br, 1]])
        bbox = [float(mids[:, 0].min()), float(mids[:, 0].max()), float(mids[:, 1].min()), float(mids[:, 1].max())]
    return {
        "model": "lattice", "dx_m": float(a), "E_Pa": float(E), "Gc_target_J_m2": float(Gc),
        "A_nominal_m2": float(A_nom), "k_N_m": float(k), "L0_m": float(L0),
        "n_c_per_m_nominal_vertical": float(n_c_per_m),
        "e_bond_J": float(e_b), "s_c": float(s_c),
        "n_nodes": int(len(nodes)), "n_bonds_initial": int(len(bonds)), "n_bonds_broken": int(broke_total),
        "events": int(events), "through_crack": bool(through), "solver_limit_reached": bool(solver_limit),
        "final_delta_m": float(delta),
        "E_frac_J": float(E_frac), "U_el_J": float(U_el), "W_ext_J": float(W_ext),
        "ledger_residual_J": float(W_ext - (U_el + E_frac)),
        "ledger_residual_rel": float(abs(W_ext - (U_el + E_frac)) / max(abs(W_ext), 1e-300)),
        "G_f_nom_J_m2": float(G_f_nom), "G_f_over_Gc": float(G_f_nom / Gc),
        "actual_broken_bond_length_sum_m": actual_len,
        "actual_broken_midpoint_bbox_m": bbox,
        "max_remaining_strain": float(np.max(strains_f)) if len(strains_f) else 0.0,
    }
