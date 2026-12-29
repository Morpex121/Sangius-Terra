"""Independent remediation oracles (CPU offline, SI)."""
from __future__ import annotations
import numpy as np


def lattice_crossing_oracle(dx, delta, E_target, G_c, thickness=1.0,
                            angles=(0.0, 45.0, 90.0), n_shift=24, length_m=8.0):
    """Enumerate undirected bonds crossing a finite line segment; count each once.

    Lattice points are generated only in a strip around the line; undirected bonds
    are built once per strip with KD-tree; segment intersections are enumerated per
    shift/angle.  This is independent of the analytic moment sum.
    """
    from scipy.spatial import cKDTree
    from . import pd2
    calf = pd2.calibration_fracture(dx, delta, E_target, G_c, thickness=thickness)
    c = calf["c"]; s_c = calf["s_c"]; Acell = calf["A_cell"]; V = calf["V"]
    a = dx * np.sqrt(3.0) / 2.0
    Lseg = float(length_m)
    res = []
    for ang in angles:
        th = np.radians(ang)
        n = np.array([np.cos(th), np.sin(th)])
        tvec = np.array([-np.sin(th), np.cos(th)])
        wmax = delta * 1.15 + 2.0 * dx + 1e-9  # covers shifts [-2dx,2dx]
        Lhalf = 0.5 * Lseg + delta + 1e-9
        # bounding y range of strip
        ymax = wmax + Lhalf + delta
        nyl = int(np.floor(ymax / a)) + 2
        pts = []
        for j in range(-nyl, nyl + 1):
            y = j * a
            off = 0.5 * dx if (j % 2) else 0.0
            lo = -1e30; hi = 1e30
            if abs(n[0]) > 1e-14:
                v0 = (-wmax - n[1] * y) / n[0]; v1 = (wmax - n[1] * y) / n[0]
                lo = max(lo, min(v0, v1)); hi = min(hi, max(v0, v1))
            elif abs(n[1] * y) > wmax:
                continue
            if abs(tvec[0]) > 1e-14:
                v0 = (-Lhalf - tvec[1] * y) / tvec[0]
                v1 = (Lhalf - tvec[1] * y) / tvec[0]
                lo = max(lo, min(v0, v1)); hi = min(hi, max(v0, v1))
            elif abs(tvec[1] * y) > Lhalf:
                continue
            if lo > hi:
                continue
            i0 = int(np.floor((lo - off) / dx)); i1 = int(np.ceil((hi - off) / dx))
            for i in range(i0, i1 + 1):
                x = i * dx + off
                pts.append((x, y))
        X = np.asarray(pts, float)
        if len(X) < 2:
            continue
        tree = cKDTree(X)
        pair_set = tree.query_pairs(delta * (1.0 + 1e-9), output_type="ndarray")
        pairs = np.asarray(pair_set, dtype=np.int64)
        if pairs.size == 0:
            pairs = np.zeros((0, 2), dtype=np.int64)
        if len(pairs) == 0:
            continue
        bi = pairs[:, 0]; bj = pairs[:, 1]
        p0 = X[bi]; p1 = X[bj]
        r = p1 - p0
        L0 = np.linalg.norm(r, axis=1)
        U_b = 0.5 * c * s_c * s_c * L0 * V * V
        vals = []
        # golden-ratio low-discrepancy shifts avoid measure-zero endpoint hits
        uu_s = ((np.arange(int(n_shift)) + 0.314159265) * 0.6180339887498949) % 1.0
        shifts = dx * (4.0 * uu_s - 2.0)
        sseg = Lseg * tvec
        nseg = np.linalg.norm(sseg)
        for sh in shifts:
            seg0 = (sh * n) - 0.5 * Lseg * tvec
            qp = seg0[None, :] - p0
            cross_rs = r[:, 0] * sseg[1] - r[:, 1] * sseg[0]
            rn = np.maximum(L0, 1e-30)
            good = np.abs(cross_rs) > 1e-15 * rn * nseg
            den = np.where(good, cross_rs, 1.0)
            tt = (qp[:, 0] * sseg[1] - qp[:, 1] * sseg[0]) / den
            uu = (qp[:, 0] * r[:, 1] - qp[:, 1] * r[:, 0]) / den
            hit = good & (tt >= 0.0) & (tt <= 1.0) & (uu >= 0.0) & (uu <= 1.0)
            vals.append(float(np.sum(U_b[hit])) / (Lseg * thickness))
        nbr, LL, nn = pd2.neighbor_table_for_lattice(dx, delta)
        G_formula = (V * V * s_c * s_c / (4.0 * Acell)) * \
            float(np.sum(c * LL * LL * np.abs(nn @ n)))
        G_dir = float(np.mean(vals))
        res.append({"angle_deg": float(ang), "G_direct_enum_kJ_m2": G_dir / 1e3,
                    "G_formula_same_inputs_kJ_m2": G_formula / 1e3,
                    "rel_diff": float(abs(G_dir - G_formula) / max(abs(G_formula), 1e-30)),
                    "n_shift": int(n_shift), "Lseg_m": Lseg,
                    "n_lattice_points": int(len(X)), "n_undirected_bonds": int(len(bi)),
                    "count_once": True})
    Gmean_direct = float(np.mean([r["G_direct_enum_kJ_m2"] for r in res]))
    return {"dx": dx, "delta": delta, "Acell": Acell, "V": V, "s_c": s_c,
            "angles": res, "G_direct_mean_kJ_m2": Gmean_direct,
            "G_formula_mean_kJ_m2": calf["G_theory_mean"] / 1e3, "count_once": True}


def state_based_virial_stress(X, bi, bj, V, E, nu, u):
    """Per-particle virial stress from the state-based pair forces (own force law)."""
    N = len(X)
    L0 = np.linalg.norm(X[bj] - X[bi], axis=1)
    nvec = (X[bj] - X[bi]) / L0[:, None]
    w = L0 * L0
    mi = np.zeros(N); np.add.at(mi, bi, w * V[bj]); np.add.at(mi, bj, w * V[bi])
    mi = np.maximum(mi, 1e-30)
    du = u[bj] - u[bi]
    s = np.sum(nvec * du, axis=1) / L0
    theta = np.zeros(N)
    np.add.at(theta, bi, 2.0 * w * s * V[bj] / mi[bi])
    np.add.at(theta, bj, 2.0 * w * s * V[bi] / mi[bj])
    A_ij = 2.0 * w * V[bj] / mi[bi]; A_ji = 2.0 * w * V[bi] / mi[bj]
    B_ij = V[bi] * 4.0 * (E / (2.0 * (1.0 + nu))) * w * V[bj] / mi[bi]
    B_ji = V[bj] * 4.0 * (E / (2.0 * (1.0 + nu))) * w * V[bi] / mi[bj]
    Cij = B_ij + B_ji
    e = s - 0.25 * (theta[bi] + theta[bj])
    K2 = E / (2.0 * (1.0 - nu))
    R = V * K2 * theta
    np.add.at(R, bi, -0.5 * Cij * e); np.add.at(R, bj, -0.5 * Cij * e)
    P = 2.0 * Cij * e + R[bi] * A_ij + R[bj] * A_ji
    Gg = nvec / L0[:, None]
    fpair = P[:, None] * Gg
    xi = X[bj] - X[bi]
    prof = fpair[:, :, None] * xi[:, None, :]
    sig = np.zeros((N, 2, 2))
    np.add.at(sig, bi, prof); np.add.at(sig, bj, prof)
    sig /= (2.0 * V[:, None, None])
    return np.stack([sig[:, 0, 0], sig[:, 1, 1], sig[:, 0, 1]], axis=1)


def thermo_shock_c4e_fixed(L=0.1, n=100, t_end=2.0, dt=0.005, T0=293.15,
                           Ts=393.15, E=70e9, nu=0.33, alpha=2.3e-5):
    """Independent FEM thermoelastic solve for the 1D thermal-shock profile.

    BC: y,z displacements fixed to 0 on all nodes (plane-strain-like in-plane
    constraint), ux free except one node fixed to remove translation.  Element dT
    comes from the same 1D implicit FV temperature solution; stresses are read from
    the FEM solver, never set equal to the analytic oracle.
    """
    from . import fem
    from .experiments import _heat_1d_implicit
    x, T, a = _heat_1d_implicit(L=L, n=n, t_end=t_end, dt=dt, T0=T0, Ts=Ts)
    hy = 0.002
    nodes, tets = fem.box_mesh(L, hy, hy, n, 1, 1)
    # node temperature from x grid (unique x nodes correspond to x grid index)
    xkey = np.round(nodes[:, 0] / (L / n)).astype(int)
    Tn = T[np.clip(xkey, 0, n)]
    dT_el = np.mean(Tn[tets] - T0, axis=1)
    fixed = []
    # fix y,z at every node; fix x translation at node closest to x=0,y=0,z=0
    origin = int(np.argmin(np.sum(nodes ** 2, axis=1)))
    for i in range(len(nodes)):
        fixed.extend([3 * i + 1, 3 * i + 2])
    fixed.append(3 * origin)
    r = fem.solve_thermoelastic(nodes, tets, E, nu, alpha, dT_el, sorted(set(fixed)))
    xc = np.mean(nodes[tets][:, :, 0], axis=1)
    syy_el = r["stress"][:, 1]
    T_surf = float(T[0])
    oracle = -E * alpha * (T_surf - T0) / (1.0 - nu)
    # element-constant stress at first element centroid vs centroid dT (same FEM solve)
    ux = np.unique(np.round(xc, 12))
    col = []
    for xv in ux:
        ids = np.nonzero(np.isclose(xc, xv, atol=1e-12))[0]
        col.append(ids[0])
    first = np.asarray(col[:2], dtype=int)
    syy0 = float(syy_el[first[0]])
    T_cent0 = float(dT_el[first[0]] + T0)
    oracle_cent0 = -E * alpha * (T_cent0 - T0) / (1.0 - nu)
    # extrapolate element stress to x=0 using first two distinct x centroids
    x1, x2 = float(xc[first[0]]), float(xc[first[1]])
    s1, s2 = float(syy_el[first[0]]), float(syy_el[first[1]])
    syy_extrap = s1 + (s2 - s1) * (0.0 - x1) / (x2 - x1)
    rel_err_first = abs(syy0 - oracle_cent0) / abs(oracle_cent0)
    rel_err_extrap = abs(syy_extrap - oracle) / abs(oracle)
    return {"T_surface_K": T_surf, "first_element_T_centroid_K": T_cent0,
            "first_element_syy_fem_Pa": syy0,
            "first_element_oracle_at_centroid_Pa": oracle_cent0,
            "first_element_rel_err": rel_err_first,
            "surface_syy_extrap_fem_Pa": float(syy_extrap),
            "surface_szz_fem_Pa": float(float(r["stress"][first[0], 2])),
            "surface_sxx_fem_Pa": float(float(r["stress"][first[0], 0])),
            "oracle_plane_strain_at_surface_Pa": oracle,
            "surface_extrap_rel_err": rel_err_extrap,
            "boundary_conditions": "uy=uz=0 all nodes, ux free except origin; "
                                   "sigma_xx free (surface normal); plane-strain-like",
            "n_nodes": int(len(nodes)), "n_tets": int(len(tets)),
            "T_back_K": float(T[-1]), "diffusivity_m2s": float(a)}
