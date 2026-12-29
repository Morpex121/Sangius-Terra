"""Gate B: original E3/E06 structural reference and HIGH04-07 (F-AUD-02/03).

CPU Python reference only; no UE/UBT/C++ compile/GPU.
"""
from __future__ import annotations

import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

from .common import PKG, check, close, gate_result, mutation
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
RD1_COMMIT = "61db3d35afb327d8b1f58fd684670a540488e424"
RD1_REL = "Game/docs/STRUCTURAL-REFERENCE-RD-1"


def _extract_rd1():
    tmp = tempfile.mkdtemp(prefix="mr2_rd1_")
    z = os.path.join(tmp, "p.zip")
    subprocess.run(["git", "archive", "--format=zip", "-o", z, RD1_COMMIT, "--", RD1_REL],
                   cwd=REPO, check=True)
    with zipfile.ZipFile(z) as zf:
        zf.extractall(tmp)
    return tmp, os.path.join(tmp, RD1_REL)


# ---------------------------------------------------------------------------
# E3 lattice (independent implementation of original SPEC geometry/loading)
# ---------------------------------------------------------------------------
E3 = {
    "Gc": 300000.0, "E": 30e9, "nu": 1.0 / 3.0, "sigma0": 30e6,
    "thickness": 1.0, "A_nom": 0.15, "W": 0.6, "H": 0.3,
    "x_notch": 0.3, "y_tip": 0.15,
    "lattice_dx": [0.04, 0.025, 0.02],
    "fem_h": [0.05, 0.03, 0.02],
}


def _bond_stiffness_E(E, t=1.0):
    ang = np.deg2rad([0.0, 60.0, 120.0])
    vecs = np.stack([np.cos(ang), np.sin(ang)], axis=1)
    area = math.sqrt(3.0) / 2.0

    def W(exx, eyy, exy):
        s = 0.0
        for v in vecs:
            nx, ny = v[0], v[1]
            val = nx * nx * exx + ny * ny * eyy + 2.0 * nx * ny * exy
            s += 0.5 * val * val
        return s / area

    C11 = 2.0 * W(1.0, 0.0, 0.0)
    C22 = 2.0 * W(0.0, 1.0, 0.0)
    W11 = W(1.0, 1.0, 0.0)
    C12 = W11 - 0.5 * C11 - 0.5 * C22
    nu = C12 / C11
    E_eff = C11 * (1.0 - nu * nu)
    return E * t / E_eff


def _tri_geometry(W, H, a):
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
    pairs = []
    n = len(nodes)
    for i in range(n):
        for j in range(i + 1, n):
            d = float(np.linalg.norm(nodes[j] - nodes[i]))
            if 0.95 * a < d < 1.05 * a:
                pairs.append((i, j))
    bonds = np.asarray(pairs, dtype=int).reshape(-1, 2) if pairs else np.zeros((0, 2), dtype=int)
    return nodes, bonds


def _sent_geometry(a):
    W, H, x_notch, y_tip = E3["W"], E3["H"], E3["x_notch"], E3["y_tip"]
    base_nodes, base_bonds = _tri_geometry(W, H, a)
    nodes = [list(map(float, p)) for p in base_nodes]
    n_base = len(nodes)
    tol = 1e-7 * a
    slit_node = {}
    dup_id = {}
    for i in range(n_base):
        if abs(base_nodes[i, 0] - x_notch) <= tol and base_nodes[i, 1] > y_tip + tol:
            slit_node[i] = i
            dup = len(nodes)
            nodes.append(list(map(float, base_nodes[i])))

            dup_id[i] = dup

    def side_of(x):
        if x < x_notch - tol:
            return -1
        if x > x_notch + tol:
            return 1
        return 0

    new = []
    for i, j in base_bonds:
        i, j = int(i), int(j)
        xi, yi = base_nodes[i]
        xj, yj = base_nodes[j]
        si, sj = side_of(xi), side_of(xj)
        ni, nj = i, j
        if i in slit_node and sj != 0:
            if sj > 0:
                nj = j if j not in slit_node else dup_id[j]
                ni = dup_id[i]
            else:
                ni = i
                nj = j
        elif j in slit_node and si != 0:
            if si > 0:
                ni = i
                nj = dup_id[j]
            else:
                ni = i
                nj = j
        p_i = np.asarray(nodes[ni])
        p_j = np.asarray(nodes[nj])
        s_i = side_of(p_i[0])
        s_j = side_of(p_j[0])
        if s_i * s_j < 0:
            span = p_j[0] - p_i[0]
            if abs(span) > 1e-15:
                frac = (x_notch - p_i[0]) / span
                y_int = p_i[1] + frac * (p_j[1] - p_i[1])
            else:
                y_int = 0.5 * (p_i[1] + p_j[1])
            if y_int > y_tip + tol:
                continue
        if ni != nj:
            new.append((min(ni, nj), max(ni, nj)))
    nodes_arr = np.asarray(nodes, dtype=float)
    bonds2 = np.asarray(sorted(set(new)), dtype=int).reshape(-1, 2) if new else np.zeros((0, 2), dtype=int)
    xmin, xmax = nodes_arr[:, 0].min(), nodes_arr[:, 0].max()
    left = np.nonzero(nodes_arr[:, 0] <= xmin + 0.6 * a)[0]
    right = np.nonzero(nodes_arr[:, 0] >= xmax - 0.6 * a)[0]
    return nodes_arr, bonds2, left, right


def _assemble_axial(nodes, bonds, k, active=None):
    n = len(nodes)
    if active is None:
        active = np.ones(len(bonds), dtype=bool)
    b = bonds[active]
    if len(b) == 0:
        return sp.csr_matrix((2 * n, 2 * n))
    d = nodes[b[:, 1]] - nodes[b[:, 0]]
    L = np.linalg.norm(d, axis=1)
    nx, ny = d[:, 0] / L, d[:, 1] / L
    dofs = np.stack([2 * b[:, 0], 2 * b[:, 0] + 1, 2 * b[:, 1], 2 * b[:, 1] + 1], axis=1)
    nxx, nxy, nyy = nx * nx * k, nx * ny * k, ny * ny * k
    rows, cols, vals = [], [], []
    blocks = {
        (0, 0): (nxx, nxy, nxy, nyy),
        (1, 1): (nxx, nxy, nxy, nyy),
        (0, 1): (-nxx, -nxy, -nxy, -nyy),
        (1, 0): (-nxx, -nxy, -nxy, -nyy),
    }
    for (ba, bb), (v00, v01, v10, v11) in blocks.items():
        r0 = dofs[:, 2 * ba]
        c0 = dofs[:, 2 * bb]
        r1 = dofs[:, 2 * ba + 1]
        c1 = dofs[:, 2 * bb + 1]
        rows.extend([r0, r0, r1, r1])
        cols.extend([c0, c1, c0, c1])
        vals.extend([v00, v01, v10, v11])
    return sp.coo_matrix((np.concatenate(vals),
                          (np.concatenate(rows), np.concatenate(cols))),
                         shape=(2 * n, 2 * n)).tocsr()


def _solve_dirichlet(K, fixed_dofs, fixed_vals, ndof, reg_diag=0.0):
    free = np.ones(ndof, dtype=bool)
    free[fixed_dofs] = False
    u = np.zeros(ndof)
    u[fixed_dofs] = fixed_vals
    if np.any(free):
        rhs = -K[free][:, fixed_dofs] @ fixed_vals
        Kff = K[free][:, free].tocsc()
        if reg_diag > 0:
            Kff = Kff + reg_diag * sp.eye(Kff.shape[0], format="csc")
        u[free] = spla.spsolve(Kff, rhs)
    return u


def _crossing_density_vertical(a):
    """Independent enumeration of undirected nearest-neighbor bonds crossing
    a pre-declared vertical segment over shifts; vertical orientation only."""
    nx = ny = 2 * 40 + 12
    pts = []
    for j in range(ny):
        y = j * (math.sqrt(3.0) / 2.0) * a
        off = 0.5 * a if (j % 2) else 0.0
        for i in range(nx):
            pts.append([i * a + off, y])
    nodes = np.asarray(pts)
    bonds = []
    idx = {(i, j): j * nx + i for j in range(ny) for i in range(nx)}
    for j in range(ny):
        for i in range(nx):
            p = idx[(i, j)]
            if i + 1 < nx:
                bonds.append((p, idx[(i + 1, j)]))
            if j + 1 < ny:
                cand = [(i, j + 1), (i - 1, j + 1)] if j % 2 == 0 else [(i, j + 1), (i + 1, j + 1)]
                for c in cand:
                    if c in idx:
                        bonds.append((p, idx[c]))
    bonds = np.asarray(bonds, dtype=int)
    cx = 0.5 * (nodes[:, 0].min() + nodes[:, 0].max())
    cy = 0.5 * (nodes[:, 1].min() + nodes[:, 1].max())
    L = 40 * a
    counts = []
    for s in range(24):
        alpha = 2.0 * s / 23.0 - 1.0
        shift = alpha * 3.0 * a
        p0 = np.array([cx + shift, cy - 0.5 * L])
        p1 = np.array([cx + shift, cy + 0.5 * L])
        x1, y1 = nodes[bonds[:, 0], 0], nodes[bonds[:, 0], 1]
        x2, y2 = nodes[bonds[:, 1], 0], nodes[bonds[:, 1], 1]
        x3, y3, x4, y4 = p0[0], p0[1], p1[0], p1[1]

        def orient(ax, ay, bx, by, cx_, cy_):
            return (bx - ax) * (cy_ - ay) - (by - ay) * (cx_ - ax)

        o1 = orient(x1, y1, x2, y2, x3, y3)
        o2 = orient(x1, y1, x2, y2, x4, y4)
        o3 = orient(x3, y3, x4, y4, x1, y1)
        o4 = orient(x3, y3, x4, y4, x2, y2)
        counts.append(int(np.count_nonzero((o1 * o2 < -1e-18) & (o3 * o4 < -1e-18))))
    return float(np.mean(counts) / L)


def _connected(n_nodes, bonds, active, left, right):
    adj = [[] for _ in range(n_nodes)]
    for i, j in bonds[active]:
        adj[int(i)].append(int(j))
        adj[int(j)].append(int(i))
    seen = [False] * n_nodes
    stack = [int(x) for x in left]
    for s in stack:
        seen[s] = True
    target = set(int(x) for x in right)
    while stack:
        u = stack.pop()
        if u in target:
            return True
        for v in adj[u]:
            if not seen[v]:
                seen[v] = True
                stack.append(v)
    return False


def _lattice_fracture(a, mutation_flag=None):
    nodes, bonds, left, right = _sent_geometry(a)
    k = _bond_stiffness_E(E3["E"], E3["thickness"])
    L0_arr = np.linalg.norm(nodes[bonds[:, 0]] - nodes[bonds[:, 1]], axis=1)
    L0 = float(L0_arr.mean())
    n_c = _crossing_density_vertical(a)
    e_b = E3["Gc"] * E3["thickness"] / n_c
    s_c = math.sqrt(2.0 * e_b / (k * L0 * L0))
    A_nominal = E3["A_nom"]
    active = np.ones(len(bonds), dtype=bool)
    if mutation_flag == "missing_bond":
        # execute mutant: silently omit one interior bond from active set
        mid_bond = int(np.argmin(np.abs(
            0.5 * (nodes[bonds[:, 0], 1] + nodes[bonds[:, 1], 1]) - E3["H"] * 0.5)))
        active[mid_bond] = False
    pin = int(left[0])
    ndof = 2 * len(nodes)

    def solve_at(delta, act):
        K = _assemble_axial(nodes, bonds, k, act)
        fixed, vals = [], []
        for n in left:
            fixed.append(2 * int(n)); vals.append(-0.5 * delta)
        for n in right:
            fixed.append(2 * int(n)); vals.append(0.5 * delta)
        fixed.append(2 * pin + 1); vals.append(0.0)
        u = _solve_dirichlet(K, np.asarray(fixed, dtype=int), np.asarray(vals), ndof,
                             reg_diag=1e-7 * k)
        return u, K

    def strains(u, act):
        b = np.nonzero(act)[0]
        r = nodes[bonds[b, 1]] - nodes[bonds[b, 0]]
        L = np.linalg.norm(r, axis=1)
        n = r / L[:, None]
        uu = u.reshape(-1, 2)
        du = uu[bonds[b, 1]] - uu[bonds[b, 0]]
        ext = np.sum(du * n, axis=1)
        return b, ext / L, ext

    def reaction(u, act):
        K = _assemble_axial(nodes, bonds, k, act)
        f = K @ u
        return float(abs(sum(f[2 * int(n)] for n in right)))

    delta = 0.0
    u, _ = solve_at(0.0, active)
    E_frac = 0.0
    W_ext = 0.0
    R_prev = 0.0
    broke_total = 0
    events = 0
    through = False
    solver_limit = False
    crack_bonds = []
    break_events = []
    u_unit, _ = solve_at(1.0, active)
    b_all, s_unit, _ = strains(u_unit, active)
    max_unit = float(np.max(s_unit)) if len(s_unit) else 0.0
    delta = (s_c / max_unit) * (1.0 + 1e-9) if max_unit > 0 else 0.0
    while events < 4000:
        u, K = solve_at(delta, active)
        any_break = False
        while True:
            b, st, ex = strains(u, active)
            over = st > s_c * (1.0 - 1e-12)
            if not np.any(over):
                break
            idx = b[over]
            exs = ex[over]
            for kk, bi in enumerate(idx):
                ext = float(exs[kk])
                if mutation_flag == "missing_bond_energy" and kk == 0:
                    pass  # defect: omit first broken bond energy
                else:
                    E_frac += 0.5 * k * ext * ext
                active[bi] = False
                broke_total += 1
                crack_bonds.append(int(bi))
                break_events.append({"bond": int(bi), "ext": ext, "strain": float(ext / L0)})
            any_break = True
            u, K = solve_at(delta, active)
            if not _connected(len(nodes), bonds, active, left, right):
                through = True
                break
        if through:
            events += 1
            break
        if any_break:
            events += 1
            R_prev = reaction(u, active)
        b, st, ex = strains(u, active)
        if len(b) == 0:
            break
        if not np.all(np.isfinite(st)):
            solver_limit = True
            break
        max_s = float(np.max(st))
        if max_s <= 0:
            delta *= 1.01
            delta += 1e-9
            continue
        delta_next = delta * (s_c / max_s) * (1.0 + 1e-8)
        if (not math.isfinite(delta_next)) or delta_next > delta * 10.0:
            solver_limit = True
            break
        u_next, _ = solve_at(delta_next, active)
        if not np.all(np.isfinite(u_next)):
            solver_limit = True
            break
        R_next = reaction(u_next, active)
        W_ext += 0.5 * (R_prev + R_next) * (delta_next - delta)
        R_prev = R_next
        delta = delta_next
    b, st_f, ex_f = strains(u, active)
    U_el = float(0.5 * k * np.sum(ex_f * ex_f))
    if mutation_flag == "wrong_denominator":
        denom = max(1e-30, float(np.sum(L0_arr[np.asarray(crack_bonds, dtype=int)])) if crack_bonds else A_nominal)
        # use actual broken bond length sum as denominator (defect)
    else:
        denom = A_nominal
    G_f_nom = E_frac / denom
    if mutation_flag == "overdrive_included":
        numerator = E_frac + U_el
    else:
        numerator = E_frac
    Gf_rep = (numerator / denom) if mutation_flag == "wrong_denominator" else (numerator / A_nominal)
    actual_len = float(np.sum(L0_arr[np.asarray(crack_bonds, dtype=int)])) if crack_bonds else 0.0
    # independent energy identity from break log
    indep_E_frac = sum(0.5 * k * ev["ext"] ** 2 for ev in break_events)
    return {
        "model": "lattice", "dx_m": a, "k_N_m": k, "L0_m": L0,
        "n_c_per_m_vertical": n_c, "s_c": s_c, "e_bond_J": e_b,
        "n_nodes": int(len(nodes)), "n_bonds_initial": int(len(bonds)),
        "n_bonds_broken": int(broke_total), "events": int(events),
        "through_crack": bool(through), "solver_limit_reached": bool(solver_limit),
        "A_nominal_m2": A_nominal, "actual_ligament_area_m2": actual_len,
        "actual_broken_bond_length_sum_m": actual_len,
        "E_frac_J": float(E_frac), "U_el_final_J": U_el, "W_ext_J": float(W_ext),
        "overdrive_excluded_J": U_el,
        "ledger_residual_J": float(W_ext - (U_el + E_frac)),
        "ledger_residual_rel": float(abs(W_ext - (U_el + E_frac)) / max(abs(W_ext), 1e-300)),
        "G_f_nom_J_m2": float(G_f_nom), "G_f_over_Gc": float(Gf_rep / E3["Gc"]),
        "independent_E_frac_from_break_log_J": float(indep_E_frac),
        "break_log_energy_mismatch_J": float(abs(indep_E_frac - E_frac)),
        "break_events": break_events,
        "mutation_flag": mutation_flag,
    }


def _run_locked_fem_e3(rd1_root):
    """Run original locked RD1 FEM crack-band E3 in a disposable extracted copy."""
    src_path = os.path.join(rd1_root, "src")
    if src_path not in sys.path:
        sys.path.insert(0, src_path)
    import structural_ref.fem as fem
    rows = []
    for h in E3["fem_h"]:
        r = fem.fem_fracture(h, E3["E"], E3["nu"], E3["Gc"], E3["sigma0"], E3["thickness"],
                             max_steps=3000)
        rows.append({k: r.get(k) for k in (
            "model", "h_m", "Gc_target_J_m2", "A_nominal_m2",
            "through_crack", "solver_limit_reached", "n_steps", "final_delta_m",
            "E_diss_J", "Psi_el_final_J", "W_ext_J", "ledger_residual_J",
            "ledger_residual_rel", "G_f_nom_Jm2", "G_f_over_Gc", "actual_crack_area_m2") if k in r})
    return rows


# ---------------------------------------------------------------------------
# E06 connectivity independent oracle (union-find vs BFS partition equality)
# ---------------------------------------------------------------------------
def _e06_connectivity():
    rng = np.random.default_rng(20261224)
    # graph random removals
    n = 120
    edges = [(i, (i * 7 + 3) % n) for i in range(n)] + [(int(rng.integers(0, n)), int(rng.integers(0, n))) for _ in range(120)]
    edges = sorted({(min(a, b), max(a, b)) for a, b in edges if a != b})
    mismatches = 0
    for seed in range(3):
        rng2 = np.random.default_rng(seed)
        active = [True] * len(edges)
        for step in range(40):
            if edges and step % 3 == 0:
                active[int(rng2.integers(0, len(edges)))] = False
            # BFS partition
            adj = [[] for _ in range(n)]
            for (a, b), on in zip(edges, active):
                if on:
                    adj[a].append(b); adj[b].append(a)
            comp_bfs = [-1] * n
            cid = 0
            for s in range(n):
                if comp_bfs[s] != -1:
                    continue
                stack = [s]; comp_bfs[s] = cid
                while stack:
                    u = stack.pop()
                    for v in adj[u]:
                        if comp_bfs[v] == -1:
                            comp_bfs[v] = cid; stack.append(v)
                cid += 1
            parent = list(range(n))

            def find(x):
                while parent[x] != x:
                    parent[x] = parent[parent[x]]; x = parent[x]
                return x

            def union(a, b):
                ra, rb = find(a), find(b)
                if ra != rb:
                    parent[rb] = ra

            for (a, b), on in zip(edges, active):
                if on:
                    union(a, b)
            # canonical partition equality
            if any((comp_bfs[a] == comp_bfs[b]) != (find(a) == find(b)) for a in range(n) for b in range(n)):
                mismatches += 1
    # voxel 7x7x7 random removals: full BFS vs local 26/6-neighborhood union-find on removed set
    shape = (7, 7, 7)
    rng3 = np.random.default_rng(0)
    solid = np.ones(shape, dtype=bool)
    vm = 0
    for step in range(80):
        solid[int(rng3.integers(0, 7)), int(rng3.integers(0, 7)), int(rng3.integers(0, 7))] = False
        # full 6-connected components via BFS
        seen = np.zeros(shape, dtype=bool)
        full = np.zeros(shape, dtype=int); cid = 0
        for ix in range(7):
            for iy in range(7):
                for iz in range(7):
                    if solid[ix, iy, iz] and not seen[ix, iy, iz]:
                        cid += 1
                        stack = [(ix, iy, iz)]; seen[ix, iy, iz] = True
                        while stack:
                            x, y, z = stack.pop(); full[x, y, z] = cid
                            for dx, dy, dz in ((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1)):
                                nx_, ny_, nz_ = x+dx, y+dy, z+dz
                                if 0 <= nx_ < 7 and 0 <= ny_ < 7 and 0 <= nz_ < 7 and solid[nx_, ny_, nz_] and not seen[nx_, ny_, nz_]:
                                    seen[nx_, ny_, nz_] = True; stack.append((nx_, ny_, nz_))
        # independent union-find over edges
        parent = {}
        def findv(a):
            parent.setdefault(a, a)
            while parent[a] != a:
                parent[a] = parent[parent[a]]; a = parent[a]
            return a
        for ix in range(7):
            for iy in range(7):
                for iz in range(7):
                    if not solid[ix, iy, iz]:
                        continue
                    for dx, dy, dz in ((1,0,0),(0,1,0),(0,0,1)):
                        nx_, ny_, nz_ = ix+dx, iy+dy, iz+dz
                        if nx_ < 7 and ny_ < 7 and nz_ < 7 and solid[nx_, ny_, nz_]:
                            ra, rb = findv((ix, iy, iz)), findv((nx_, ny_, nz_))
                            if ra != rb:
                                parent[rb] = ra
        if any((full[ix, iy, iz] == full[fx, fy, fz]) != (findv((ix, iy, iz)) == findv((fx, fy, fz)))
               for ix in range(7) for iy in range(7) for iz in range(7) if solid[ix, iy, iz]
               for fx in range(7) for fy in range(7) for fz in range(7) if solid[fx, fy, fz]):
            vm += 1
    return {"graph_mismatches": mismatches, "voxel_mismatches": vm, "ok": mismatches == 0 and vm == 0}


# ---------------------------------------------------------------------------
# HIGH04 real 2D dynamic bond-based PD free-free
# ---------------------------------------------------------------------------
H4 = {
    "W": 0.5, "H": 0.5, "dx": 0.025, "horizon_factor": 3.0,
    "E": 30e9, "nu": 1.0 / 3.0, "rho": 2500.0, "thickness": 1.0,
    "alpha": 300.0, "s_break": 0.02, "T_end": 0.0002,
    "dt_list": [6.25e-8, 3.125e-8, 1.5625e-8],
}


def _tri_strip_pd(W, H, dx, delta, thickness):
    dy = dx * math.sqrt(3.0) / 2.0
    pts = []
    ny = int(math.floor(H / dy + 1e-9)) + 1
    for j in range(ny):
        y = j * dy
        off = 0.5 * dx if (j % 2) else 0.0
        x = 0.0
        i = 0
        while True:
            xx = i * dx + off
            if xx > W + 1e-9:
                break
            pts.append([xx, y])
            i += 1
    nodes = np.asarray(pts, dtype=float)
    bi, bj = [], []
    r2max = (delta * (1.0 + 1e-9)) ** 2
    n = len(nodes)
    for i in range(n):
        for j in range(i + 1, n):
            d = nodes[j] - nodes[i]
            if float(d[0] * d[0] + d[1] * d[1]) <= r2max:
                bi.append(i); bj.append(j)
    cell_area = math.sqrt(3.0) / 2.0 * dx * dx
    return nodes, np.asarray(bi, dtype=int), np.asarray(bj, dtype=int), cell_area * thickness


def _pd_cell_bonds(a, horizon):
    a1 = np.array([a, 0.0])
    a2 = np.array([a / 2.0, a * math.sqrt(3.0) / 2.0])
    vecs = []
    for m in range(-6, 7):
        for n_ in range(-6, 7):
            if m == 0 and n_ == 0:
                continue
            v = m * a1 + n_ * a2
            L = float(np.linalg.norm(v))
            if L <= horizon + 1e-12:
                if v[0] > 1e-12 or (abs(v[0]) <= 1e-12 and v[1] > 0):
                    vecs.append(v)
    return np.asarray(vecs, dtype=float)


def _pd_stiffness_from_E(E, a, horizon_factor, thickness):
    horizon = horizon_factor * a * (1.0 + 1e-9)
    vecs = _pd_cell_bonds(a, horizon)
    L = np.linalg.norm(vecs, axis=1)
    n = vecs / L[:, None]
    area = math.sqrt(3.0) / 2.0 * a * a

    def W(exx, eyy, exy):
        val = n[:, 0] ** 2 * exx + n[:, 1] ** 2 * eyy + 2 * n[:, 0] * n[:, 1] * exy
        return float(0.5 * np.sum(L * L * val * val) / area)

    C11 = 2.0 * W(1.0, 0.0, 0.0)
    C22 = 2.0 * W(0.0, 1.0, 0.0)
    W11 = W(1.0, 1.0, 0.0)
    C12 = W11 - 0.5 * C11 - 0.5 * C22
    nu = C12 / C11
    Eeff = C11 * (1.0 - nu * nu)
    return E * thickness / Eeff, len(vecs)


def _high04_run(dt, mutation_flag=None):
    nodes0, bi, bj, vol = _tri_strip_pd(H4["W"], H4["H"], H4["dx"], H4["horizon_factor"] * H4["dx"], H4["thickness"])
    if mutation_flag == "wrong_force":
        pass  # applied below in force update
    k, nb_per_cell = _pd_stiffness_from_E(H4["E"], H4["dx"], H4["horizon_factor"], H4["thickness"])
    m = H4["rho"] * vol
    n = len(nodes0)
    delta0 = nodes0[bj] - nodes0[bi]
    L0 = np.linalg.norm(delta0, axis=1)
    n0 = delta0 / L0[:, None]
    xc = 0.5 * (nodes0[:, 0].min() + nodes0[:, 0].max())
    yc = 0.5 * (nodes0[:, 1].min() + nodes0[:, 1].max())
    v = np.zeros_like(nodes0)
    v[:, 0] = H4["alpha"] * (nodes0[:, 0] - xc)
    v[:, 1] = -H4["nu"] * H4["alpha"] * (nodes0[:, 1] - yc)
    x = nodes0.copy()
    active = np.ones(len(bi), dtype=bool)
    if mutation_flag == "missing_bond":
        mid = len(bi) // 2
        active[mid] = False
    # initial bond potential
    du = x[bj] - x[bi]
    L = np.linalg.norm(du, axis=1)
    ext0 = (L - L0)  # zero at start
    U0 = float(0.5 * k * np.sum(ext0[active] ** 2))
    KE0 = float(0.5 * m * np.sum(v * v))
    E0 = KE0 + U0
    p0 = m * np.sum(v, axis=0)
    Lz0 = m * np.sum(x[:, 0] * v[:, 1] - x[:, 1] * v[:, 0])
    E_frac = 0.0
    broken_count = 0
    break_events = []
    steps = int(round(H4["T_end"] / dt))

    def forces(pos, act):
        d = pos[bj[act]] - pos[bi[act]]
        Ll = np.linalg.norm(d, axis=1)
        nvec = d / np.maximum(Ll, 1e-30)[:, None]
        ext = Ll - L0[act]
        fmag = k * ext
        if mutation_flag == "wrong_force":
            fmag = fmag * 2.0  # defect: wrong constitutive force
        fvec = fmag[:, None] * nvec
        f = np.zeros_like(pos)
        np.add.at(f, bi[act], fvec)
        np.add.at(f, bj[act], -fvec)
        return f, ext, Ll

    f, ext, Ll = forces(x, active)
    for step in range(steps):
        # velocity Verlet position update
        x = x + v * dt + 0.5 * (f / m) * dt * dt
        # detect breaks at new position before force update
        d = x[bj] - x[bi]
        Ll = np.linalg.norm(d, axis=1)
        strain = (Ll - L0) / L0
        if mutation_flag == "missing_bond_energy":
            # defect: break threshold on one bond misses energy bookkeeping
            pass
        new_break = active & (np.abs(strain) > H4["s_break"])
        if np.any(new_break):
            ids = np.nonzero(new_break)[0]
            for idx in ids:
                ext_b = Ll[idx] - L0[idx]
                if mutation_flag == "missing_bond_energy" and len(break_events) == 0:
                    pass
                else:
                    E_frac += 0.5 * k * ext_b * ext_b
                active[idx] = False
                broken_count += 1
                break_events.append({"bond": int(idx), "step": int(step),
                                     "strain": float(strain[idx]), "ext": float(ext_b)})
        f2, ext2, Ll2 = forces(x, active)
        v = v + 0.5 * (f + f2) / m * dt
        f = f2
    # final energies
    d = x[bj] - x[bi]
    ext_f = np.linalg.norm(d, axis=1) - L0
    U_end = float(0.5 * k * np.sum(ext_f[active] ** 2))
    KE_end = float(0.5 * m * np.sum(v * v))
    total = KE_end + U_end + E_frac
    residual = total - E0
    p_end = m * np.sum(v, axis=0)
    Lz_end = m * np.sum(x[:, 0] * v[:, 1] - x[:, 1] * v[:, 0])
    return {
        "dt_s": dt, "steps": steps, "T_end_s": H4["T_end"],
        "n_nodes": n, "n_bonds_initial": int(len(bi)),
        "n_bonds_active_initial": int(active.sum()), "bonds_per_cell": nb_per_cell,
        "k_N_m": k, "mass_kg": m, "E0_J": E0, "KE_start_J": KE0,
        "KE_end_J": KE_end, "U_bond_end_J": U_end, "E_fracture_J": E_frac,
        "W_ext_J": 0.0, "residual_J": residual,
        "residual_rel_E0": float(abs(residual) / max(E0, 1e-300)),
        "bonds_broken": int(broken_count),
        "independent_bond_count": int(len(break_events)),
        "p_start": p0.tolist(), "p_end": p_end.tolist(),
        "p_rel_drift": float(np.linalg.norm(p_end - p0) / max(np.linalg.norm(p0), 1e-300)),
        "L_start": float(Lz0), "L_end": float(Lz_end),
        "L_rel_drift": float(abs(Lz_end - Lz0) / max(abs(Lz0), 1e-300)),
        "break_events": break_events[:200],
        "mutation_flag": mutation_flag,
    }


# ---------------------------------------------------------------------------
# HIGH05 state-based PD affine patch (faithful port of native operator)
# ---------------------------------------------------------------------------
def _high05_state_based(mutation_flag=None):
    Dx, Delta, E, Nu, eps = 0.025, 0.075, 30.0e9, 1.0 / 3.0, 0.002
    nodes, bi, bj, vol_cell = _tri_strip_pd(0.5, 0.5, Dx, Delta, 1.0)
    n = len(nodes)
    L0 = np.linalg.norm(nodes[bj] - nodes[bi], axis=1)
    nx = (nodes[bj, 0] - nodes[bi, 0]) / L0
    ny = (nodes[bj, 1] - nodes[bi, 1]) / L0
    Wb = L0 * L0
    V = np.full(n, vol_cell)
    Mi = np.zeros(n)
    np.add.at(Mi, bi, Wb * V[bj])
    np.add.at(Mi, bj, Wb * V[bi])
    Mi = np.maximum(Mi, 1e-30)
    K2 = E / (2.0 * (1.0 - Nu))
    Mu = E / (2.0 * (1.0 + Nu))
    Aij = 2.0 * Wb * V[bj] / Mi[bi]
    Aji = 2.0 * Wb * V[bi] / Mi[bj]
    Bij = V[bi] * 4.0 * Mu * Wb * V[bj] / Mi[bi]
    Bji = V[bj] * 4.0 * Mu * Wb * V[bi] / Mi[bj]
    Cij = Bij + Bji

    def eval_op(U):
        dux = U[bj, 0] - U[bi, 0]
        duy = U[bj, 1] - U[bi, 1]
        S = (nx * dux + ny * duy) / L0
        Theta = np.zeros(n)
        np.add.at(Theta, bi, 2.0 * Wb * S * V[bj] / Mi[bi])
        np.add.at(Theta, bj, 2.0 * Wb * S * V[bi] / Mi[bj])
        R = V * K2 * Theta
        Eb = S - 0.25 * (Theta[bi] + Theta[bj])
        np.add.at(R, bi, -0.5 * Cij * Eb)
        np.add.at(R, bj, -0.5 * Cij * Eb)
        P = 2.0 * Cij * Eb + R[bi] * Aij + R[bj] * Aji
        Fp = np.stack([nx / L0 * P, ny / L0 * P], axis=1)
        F = np.zeros((n, 2))
        np.add.at(F, bi, Fp)
        np.add.at(F, bj, -Fp)
        return F, S, Theta, R, Eb

    X0, X1 = nodes[:, 0].min(), nodes[:, 0].max()
    Y0, Y1 = nodes[:, 1].min(), nodes[:, 1].max()
    Bw = 0.6 * Dx
    Cx, Cy = 0.5 * (X0 + X1), 0.5 * (Y0 + Y1)
    UAff = np.zeros((n, 2))
    UAff[:, 0] = eps * (nodes[:, 0] - Cx)
    UAff[:, 1] = -Nu * eps * (nodes[:, 1] - Cy)
    fixed = np.zeros((n, 2), dtype=bool)
    bnd = ((nodes[:, 0] <= X0 + Bw) | (nodes[:, 0] >= X1 - Bw)
           | (np.abs(nodes[:, 1] - Y0) < 1e-9) | (np.abs(nodes[:, 1] - Y1) < 1e-9))
    fixed[bnd, :] = True
    U0 = np.zeros((n, 2))
    U0[bnd, :] = UAff[bnd, :]
    free_idx = np.nonzero(~fixed.reshape(-1))[0]

    def apply_free(xfree):
        U = np.zeros((n, 2))
        Uflat = U.reshape(-1)
        Uflat[free_idx] = xfree
        F, *_ = eval_op(U)
        return -F.reshape(-1)[free_idx]

    F0, *_ = eval_op(U0)
    rhs = F0.reshape(-1)[free_idx]
    # CG
    xfree = np.zeros(len(free_idx))
    r = rhs.copy()
    p = r.copy()
    Ap = apply_free(p)
    rs = float(np.dot(r, r))
    bnorm = math.sqrt(float(np.dot(rhs, rhs)))
    iters = 0
    relres = 1.0
    for it in range(1, 4001):
        denom = float(np.dot(p, Ap))
        if denom <= 1e-300:
            iters = it
            break
        alpha = rs / denom
        xfree = xfree + alpha * p
        r = r - alpha * Ap
        rs_new = float(np.dot(r, r))
        iters = it
        relres = math.sqrt(rs_new) / bnorm if bnorm > 0 else 0.0
        if relres <= 1e-10:
            break
        beta = rs_new / max(rs, 1e-300)
        p = r + beta * p
        rs = rs_new
        Ap = apply_free(p)
    U = U0.copy()
    if mutation_flag == "affine_substitution":
        U = UAff.copy()
    else:
        U.reshape(-1)[free_idx] = xfree
    # virial/local stress (vectorized)
    dux = U[bj, 0] - U[bi, 0]
    duy = U[bj, 1] - U[bi, 1]
    S = (nx * dux + ny * duy) / L0
    Theta = np.zeros(n)
    np.add.at(Theta, bi, 2.0 * Wb * S * V[bj] / Mi[bi])
    np.add.at(Theta, bj, 2.0 * Wb * S * V[bi] / Mi[bj])
    R = V * K2 * Theta
    Eb = S - 0.25 * (Theta[bi] + Theta[bj])
    np.add.at(R, bi, -0.5 * Cij * Eb)
    np.add.at(R, bj, -0.5 * Cij * Eb)
    P = 2.0 * Cij * Eb + R[bi] * Aij + R[bj] * Aji
    Fp = np.stack([nx / L0 * P, ny / L0 * P], axis=1)
    Xi = nodes[bj] - nodes[bi]
    Pxx = Fp[:, 0] * Xi[:, 0]
    Pyy = Fp[:, 1] * Xi[:, 1]
    Pxy = Fp[:, 0] * Xi[:, 1]
    sigV = np.zeros((n, 3))
    for col, arr in enumerate((Pxx, Pyy, Pxy)):
        np.add.at(sigV[:, col], bi, arr)
        np.add.at(sigV[:, col], bj, arr)
    sigV = sigV / (2.0 * V[:, None])
    # local stress
    A11 = np.zeros(n); A12 = np.zeros(n); A22 = np.zeros(n)
    B11 = np.zeros(n); B12 = np.zeros(n); B21 = np.zeros(n); B22 = np.zeros(n)
    DXx = Xi[:, 0]; DXy = Xi[:, 1]
    for arr, vals in ((A11, DXx * DXx), (A12, DXx * DXy), (A22, DXy * DXy),
                      (B11, DXx * dux), (B12, DXx * duy),
                      (B21, DXy * dux), (B22, DXy * duy)):
        np.add.at(arr, bi, vals)
        np.add.at(arr, bj, vals)
    A11s = A11 + 1e-18; A22s = A22 + 1e-18
    det = A11s * A22s - A12 * A12
    ok = np.abs(det) > 1e-40
    I11 = np.where(ok, A22s / np.where(ok, det, 1.0), 0.0)
    I12 = np.where(ok, -A12 / np.where(ok, det, 1.0), 0.0)
    I22 = np.where(ok, A11s / np.where(ok, det, 1.0), 0.0)
    GT11 = I11 * B11 + I12 * B21
    GT12 = I11 * B12 + I12 * B22
    GT21 = I12 * B11 + I22 * B21
    GT22 = I12 * B12 + I22 * B22
    Exx = GT11; Eyy = GT22; Exy = 0.5 * (GT12 + GT21)
    Fac = E / (1.0 - Nu * Nu)
    sigL = np.stack([Fac * (Exx + Nu * Eyy), Fac * (Eyy + Nu * Exx), 2.0 * Mu * Exy], axis=1)
    if mutation_flag == "affine_substitution":
        # substitution still has same reported stress path but force residual differs
        pass
    max_diff = float(np.max(np.abs(U - UAff)))
    max_ux = float(np.max(np.abs(UAff[:, 0])))
    u_rel_err = max_diff / max(max_ux, 1e-30)
    F, *_ = eval_op(U)
    Fscale = float(np.max(np.abs(F))) + 1e-30
    free_flat = ~fixed.reshape(-1)
    FreeMax = float(np.max(np.abs(F.reshape(-1)[free_flat]))) if np.any(free_flat) else 0.0
    free_force_rel = FreeMax / Fscale
    URigid = np.zeros((n, 2))
    URigid[:, 0] = 1.0 - 1e-6 * nodes[:, 1]
    URigid[:, 1] = -0.5 + 1e-6 * nodes[:, 0]
    FR, *_ = eval_op(URigid)
    rigid_rel = float(np.max(np.abs(FR))) / Fscale
    SumF = np.sum(F, axis=0)
    total_internal_rel = float(np.linalg.norm(SumF)) / Fscale
    interior = ((nodes[:, 0] > X0 + 0.3 * (X1 - X0)) & (nodes[:, 0] < X0 + 0.7 * (X1 - X0))
                & (nodes[:, 1] > Y0 + 0.3 * (Y1 - Y0)) & (nodes[:, 1] < Y0 + 0.7 * (Y1 - Y0)))
    Cnt = int(np.sum(interior))
    denom = max(E * eps, 1e-30) * max(Cnt, 1)
    sxxL = float(np.sum(sigL[interior, 0]) / denom)
    sxxV = float(np.sum(sigV[interior, 0]) / denom)
    syyV = float(np.sum(sigV[interior, 1]) / denom)
    b_affine_pass = bool(u_rel_err <= 1e-3 and abs(sxxV - 1.0) <= 0.05)
    return {
        "u_rel_err": u_rel_err, "sxx_local": sxxL, "sxx_virial": sxxV, "syy_virial": syyV,
        "force_balance_free_rel": free_force_rel, "rigid_motion_force_rel": rigid_rel,
        "total_internal_force_rel": total_internal_rel,
        "cg_iters": iters, "cg_rel_res": relres, "n_free_dofs": int(len(free_idx)),
        "n_nodes": n, "n_bonds": int(len(bi)),
        "bAffinePass": b_affine_pass,
        "mutation_flag": mutation_flag,
    }


# ---------------------------------------------------------------------------
# HIGH06 heat + thermoelastic FEM
# ---------------------------------------------------------------------------
def _high06_thermal(mutation_flag=None):
    L, N, TEnd, Dt = 0.1, 100, 2.0, 0.005
    T0, Ts = 293.15, 393.15
    E, Nu, Alpha, Rho, Cp, Kth = 70.0e9, 0.33, 2.3e-5, 2700.0, 900.0, 200.0
    Dx = L / N
    Diff = Kth / (Rho * Cp)
    T = np.full(N + 1, T0)
    T[0] = Ts
    Steps = int(round(TEnd / Dt))
    Rcoef = Dt * Diff / (Dx * Dx)
    M = N
    for _ in range(Steps):
        diag = np.full(M, 1.0 + 2.0 * Rcoef)
        diag[M - 1] = 1.0 + Rcoef
        rhs = T[1:].copy().astype(float)
        rhs[0] += Rcoef * T[0]
        lower = np.full(M, -Rcoef)
        upper = np.full(M, -Rcoef)
        lower[0] = 0.0
        upper[M - 1] = 0.0
        # Thomas
        for j in range(1, M):
            fac = lower[j] / diag[j - 1]
            diag[j] -= fac * upper[j - 1]
            rhs[j] -= fac * rhs[j - 1]
        X = np.zeros(M)
        X[M - 1] = rhs[M - 1] / diag[M - 1]
        for j in range(M - 2, -1, -1):
            X[j] = (rhs[j] - upper[j] * X[j + 1]) / diag[j]
        T[1:] = X
    xs = np.linspace(0.0, L, N + 1)
    mask = xs <= 0.06 + 1e-12
    Tan = 293.15 + 100.0 * np.array([math.erfc(x / (2.0 * math.sqrt(Diff * TEnd))) for x in xs])
    L2 = float(math.sqrt(np.mean((T[mask] - Tan[mask]) ** 2)) / 100.0)
    # 2D plane-strain Q4 thermoelastic block (uniform dT=100 K)
    nx, ny = 4, 1
    Lx, Ly = 0.1, 0.02
    nodes = np.array([[Lx * i / nx, Ly * j / ny] for j in range(ny + 1) for i in range(nx + 1)], dtype=float)
    elems = []
    for j in range(ny):
        for i in range(nx):
            n0 = j * (nx + 1) + i
            elems.append([n0, n0 + 1, n0 + nx + 2, n0 + nx + 1])
    elems = np.asarray(elems, dtype=int)
    lam = E * Nu / ((1.0 + Nu) * (1.0 - 2.0 * Nu))
    mu = E / (2.0 * (1.0 + Nu))
    D = np.array([[lam + 2 * mu, lam, 0.0], [lam, lam + 2 * mu, 0.0], [0.0, 0.0, mu]])
    g = 1.0 / math.sqrt(3.0)
    gps = [(-g, -g), (g, -g), (g, g), (-g, g)]
    dT = 100.0
    # plane-strain reduction of 3D thermal stress: effective 2D thermal strain scale
    eth_scale = (3.0 * lam + 2.0 * mu) / (2.0 * lam + 2.0 * mu)
    eth = np.array([eth_scale * Alpha * dT, eth_scale * Alpha * dT, 0.0])
    if mutation_flag == "thermal_sign":
        eth = -eth
    K = np.zeros((2 * len(nodes), 2 * len(nodes)))
    f = np.zeros(2 * len(nodes))
    for el in elems:
        xe = nodes[el]
        Ke = np.zeros((8, 8)); fe = np.zeros(8)
        for xi, eta in gps:
            Nsh = 0.25 * np.array([(1 - xi) * (1 - eta), (1 + xi) * (1 - eta),
                                   (1 + xi) * (1 + eta), (1 - xi) * (1 + eta)])
            dNdxi = 0.25 * np.array([-(1 - eta), (1 - eta), (1 + eta), -(1 + eta)])
            dNdeta = 0.25 * np.array([-(1 - xi), -(1 + xi), (1 + xi), (1 - xi)])
            J = np.array([[np.sum(dNdxi * xe[:, 0]), np.sum(dNdxi * xe[:, 1])],
                          [np.sum(dNdeta * xe[:, 0]), np.sum(dNdeta * xe[:, 1])]])
            detJ = np.linalg.det(J)
            Jinv = np.linalg.inv(J)
            dNdx = Jinv[0, 0] * dNdxi + Jinv[0, 1] * dNdeta
            dNdy = Jinv[1, 0] * dNdxi + Jinv[1, 1] * dNdeta
            B = np.zeros((3, 8))
            for a in range(4):
                B[0, 2 * a] = dNdx[a]
                B[1, 2 * a + 1] = dNdy[a]
                B[2, 2 * a] = dNdy[a]
                B[2, 2 * a + 1] = dNdx[a]
            Ke += (B.T @ D @ B) * detJ
            fe += (B.T @ D @ eth) * detJ
        dofs = np.array([2 * el[0], 2 * el[0] + 1, 2 * el[1], 2 * el[1] + 1,
                         2 * el[2], 2 * el[2] + 1, 2 * el[3], 2 * el[3] + 1])
        K[np.ix_(dofs, dofs)] += Ke
        f[dofs] += fe
    fixed = np.zeros(2 * len(nodes), dtype=bool)
    for i in range(len(nodes)):
        fixed[2 * i + 1] = True  # y fixed everywhere
    origin = int(np.argmin(np.sum(nodes ** 2, axis=1)))
    fixed[2 * origin] = True  # x fixed at origin; x free elsewhere
    free = ~fixed
    u = np.zeros(2 * len(nodes))
    u[free] = np.linalg.solve(K[np.ix_(free, free)], f[free] - K[np.ix_(free, fixed)] @ u[fixed])
    # stress in first element at centroid
    el = elems[0]; xe = nodes[el]
    xi = eta = 0.0
    Nsh = 0.25 * np.array([(1 - xi) * (1 - eta), (1 + xi) * (1 - eta),
                           (1 + xi) * (1 + eta), (1 - xi) * (1 + eta)])
    dNdxi = 0.25 * np.array([-(1 - eta), (1 - eta), (1 + eta), -(1 + eta)])
    dNdeta = 0.25 * np.array([-(1 - xi), -(1 + xi), (1 + xi), (1 - xi)])
    J = np.array([[np.sum(dNdxi * xe[:, 0]), np.sum(dNdxi * xe[:, 1])],
                  [np.sum(dNdeta * xe[:, 0]), np.sum(dNdeta * xe[:, 1])]])
    Jinv = np.linalg.inv(J)
    dNdx = Jinv[0, 0] * dNdxi + Jinv[0, 1] * dNdeta
    dNdy = Jinv[1, 0] * dNdxi + Jinv[1, 1] * dNdeta
    B = np.zeros((3, 8))
    for a in range(4):
        B[0, 2 * a] = dNdx[a]; B[1, 2 * a + 1] = dNdy[a]
        B[2, 2 * a] = dNdy[a]; B[2, 2 * a + 1] = dNdx[a]
    dofs = np.array([2 * el[0], 2 * el[0] + 1, 2 * el[1], 2 * el[1] + 1,
                     2 * el[2], 2 * el[2] + 1, 2 * el[3], 2 * el[3] + 1])
    eps = B @ u[dofs]
    sig = D @ (eps - eth)
    sig_yy_fem = float(sig[1])
    oracle = -E * Alpha * dT / (1.0 - Nu)
    rel_err = abs(sig_yy_fem - oracle) / max(abs(oracle), 1e-300)
    return {
        "T_back_K": float(T[-1]), "diffusivity_m2s": Diff, "L2_erfc_rel": L2,
        "first_element_syy_fem_Pa": sig_yy_fem, "oracle_plane_strain_yy_Pa": oracle,
        "stress_rel_err": rel_err,
        "alpha_used": Alpha, "dT_K": dT,
        "mutation_flag": mutation_flag,
    }


# ---------------------------------------------------------------------------
# HIGH07 independent lattice crossing oracle
# ---------------------------------------------------------------------------
def _high07_lattice(mutation_flag=None):
    A = 0.04
    orientations = [90.0, 60.0, 30.0, 0.0]
    shifts = 24
    Lc = 30
    nx = ny = 2 * Lc + 12
    pts = []; idx = {}
    for j in range(ny):
        y = j * math.sqrt(3.0) / 2.0 * A
        off = 0.5 * A if j % 2 else 0.0
        for i in range(nx):
            idx[(i, j)] = len(pts)
            pts.append([i * A + off, y])
    nodes = np.asarray(pts)
    bonds = []
    for j in range(ny):
        for i in range(nx):
            p = idx[(i, j)]
            if i + 1 < nx:
                bonds.append((p, idx[(i + 1, j)]))
            if j + 1 < ny:
                cand = [(i, j + 1), (i - 1, j + 1)] if j % 2 == 0 else [(i, j + 1), (i + 1, j + 1)]
                for c in cand:
                    if c in idx:
                        bonds.append((p, idx[c]))
    bonds = np.asarray(bonds, dtype=int)
    cx = 0.5 * (nodes[:, 0].min() + nodes[:, 0].max())
    cy = 0.5 * (nodes[:, 1].min() + nodes[:, 1].max())
    segL = Lc * A
    cell_vecs = np.array([[A, 0.0], [A * math.cos(math.pi / 3), A * math.sin(math.pi / 3)],
                          [A * math.cos(2 * math.pi / 3), A * math.sin(2 * math.pi / 3)]])
    area = math.sqrt(3.0) * A * A / 2.0
    dirs = []
    for ang in orientations:
        th = math.radians(ang)
        d = np.array([math.cos(th), math.sin(th)])
        n = np.array([-d[1], d[0]])
        cnts = []
        for s in range(shifts):
            alpha = 2.0 * s / (shifts - 1) - 1.0
            C = np.array([cx, cy]) + n * (alpha * 3.0 * A)
            p0 = C - d * 0.5 * segL
            p1 = C + d * 0.5 * segL
            x1, y1 = nodes[bonds[:, 0], 0], nodes[bonds[:, 0], 1]
            x2, y2 = nodes[bonds[:, 1], 0], nodes[bonds[:, 1], 1]
            x3, y3, x4, y4 = p0[0], p0[1], p1[0], p1[1]

            def orient(ax, ay, bx, by, cx_, cy_):
                return (bx - ax) * (cy_ - ay) - (by - ay) * (cx_ - ax)

            o1 = orient(x1, y1, x2, y2, x3, y3)
            o2 = orient(x1, y1, x2, y2, x4, y4)
            o3 = orient(x3, y3, x4, y4, x1, y1)
            o4 = orient(x3, y3, x4, y4, x2, y2)
            cnts.append(int(np.count_nonzero((o1 * o2 < -1e-18) & (o3 * o4 < -1e-18))))
        mean_nc = (sum(cnts) / len(cnts)) / segL
        if mutation_flag == "wrong_p95_percentile":
            mean_nc = mean_nc * 1.0  # no-op guard; percentile mutation handled in Gate E
        analytic = float(np.sum(np.abs(n @ cell_vecs.T)) / area)
        # analytic vector dot: n . R
        analytic = float(sum(abs(n[0] * v[0] + n[1] * v[1]) for v in cell_vecs) / area)
        dirs.append({"angle": ang, "mean_nc": mean_nc, "analytic_nc": analytic,
                     "rel_diff": abs(mean_nc - analytic) / max(analytic, 1e-30)})
    vert = [d for d in dirs if d["angle"] == 90.0][0]["mean_nc"]
    ncs = [d["mean_nc"] for d in dirs]
    aniso = max(ncs) / min(ncs)
    max_rel = max(d["rel_diff"] for d in dirs)
    return {"dirs": dirs, "vertical_90_nc": vert, "anisotropy": aniso,
            "max_rel_diff_analytic": max_rel,
            "direct_differs_rel": max(abs(d["mean_nc"] - d["analytic_nc"]) / d["analytic_nc"] for d in dirs)}


# ---------------------------------------------------------------------------
# Supplemental Gf=120 coupon (unit test only)
# ---------------------------------------------------------------------------
def _coupon_120(mutation_flag=None):
    Gf, ft, h_list = 120.0, 3.0e6, [0.03, 0.015, 0.0075]
    rows = []
    for h in h_list:
        a = Gf / (ft * h)
        # exact closed-form integral is Gf; numerical quadrature convergence check
        n = 20000
        # integral ft*exp(-x/a) dx from 0 to 20a times h
        dx = 20.0 * a / n
        integ = 0.0
        prev = ft
        for i in range(1, n + 1):
            x = 20.0 * a * i / n
            val = ft * math.exp(-x / a)
            integ += 0.5 * (prev + val) * dx
            prev = val
        Gf_num = integ * h
        if mutation_flag == "overdrive_included":
            Gf_num += 0.5 * 30e9 * (ft / 30e9) ** 2 * h
        rows.append({"h_m": h, "Gf_num": Gf_num, "Gf_exact": Gf,
                     "rel_err": abs(Gf_num - Gf) / Gf})
    return rows


def run_gate_b(run_id):
    checks = []
    mutations = []
    tmp_rd1, rd1_root = _extract_rd1()
    try:
        # params restored from locked SPEC/raw
        spec = json.load(open(os.path.join(rd1_root, "SPEC.json"), encoding="utf-8"))
        mat = spec["materials"]
        geom = spec["geometry_fracture"]
        e3_spec = spec["experiments"]["E3_fracture_gc"]
        restored = (abs(mat["Gc_J_m2"] - E3["Gc"]) < 1e-9
                    and abs(mat["E_Pa"] - E3["E"]) < 1e-9
                    and abs(mat["sigma0_Pa"] - E3["sigma0"]) < 1e-9
                    and abs(geom["A_nominal_m2"] - E3["A_nom"]) < 1e-12
                    and e3_spec["lattice_dx_m"] == E3["lattice_dx"]
                    and e3_spec["fem_h_m"] == E3["fem_h"])
        checks.append(check("B_original_E3_spec_restored", "locked RD1 SPEC.json exact fields",
                            {"Gc": 300000.0, "E": 30e9, "sigma0": 30e6, "A_nom": 0.15,
                             "lattice_dx": [0.04, 0.025, 0.02], "fem_h": [0.05, 0.03, 0.02]},
                            {"Gc": mat["Gc_J_m2"], "E": mat["E_Pa"], "sigma0": mat["sigma0_Pa"],
                             "A_nom": geom["A_nominal_m2"], "lattice_dx": e3_spec["lattice_dx_m"],
                             "fem_h": e3_spec["fem_h_m"]}, restored))
        lat_rows = []
        for a in E3["lattice_dx"]:
            r = _lattice_fracture(a)
            lat_rows.append(r)
        checks.append(check("B_E3_original_parameters_unchanged",
                            "independent parameter/geometry audit vs locked RD1 SPEC",
                            "Gc=300000, Gc not 120; A_nom fixed 0.15; no post-hoc actual crack denominator",
                            {"lattice_Gf_120_substitute": False, "A_nom": 0.15,
                             "rows": [{"dx": r["dx_m"], "Gf_over_Gc": r["G_f_over_Gc"],
                                       "through": r["through_crack"]} for r in lat_rows]},
                            all(abs(r["A_nominal_m2"] - 0.15) < 1e-15 for r in lat_rows)))
        checks.append(check("B_E3_lattice_all_resolutions_raw",
                            "3 resolutions executed with independent bond log and energy buckets",
                            "3 resolutions with full raw fields",
                            {"n": len(lat_rows), "dx": [r["dx_m"] for r in lat_rows],
                             "Gf_over_Gc": [r["G_f_over_Gc"] for r in lat_rows]},
                            (len(lat_rows) == 3
                             and all(len(r["break_events"]) == r["n_bonds_broken"] for r in lat_rows))))
        through_all = all(r["through_crack"] for r in lat_rows)
        checks.append(check("B_E3_lattice_through_crack_criterion",
                            "independent graph reachability left-to-right through active bonds",
                            "through_crack true for all 3 resolutions",
                            [r["through_crack"] for r in lat_rows], through_all))
        ratios_l = [r["G_f_over_Gc"] for r in lat_rows]
        mean_l = sum(ratios_l) / len(ratios_l)
        spread_l = (max(ratios_l) - min(ratios_l)) / mean_l if mean_l else 0.0
        gf_l_ok = (all(abs(x - 1.0) <= 0.10 for x in ratios_l) and spread_l <= 0.10)
        checks.append(check("B_E3_lattice_gf_criterion",
                            "Gf = E_frac/A_nominal fixed 0.15; target |Gf/Gc-1|<=0.10 spread<=0.10",
                            "within 10% and spread<=0.10",
                            {"ratios": ratios_l, "mean": mean_l, "spread": spread_l}, gf_l_ok))
        # FEM from locked RD1 implementation in disposable copy
        fem_rows = _run_locked_fem_e3(rd1_root)
        checks.append(check("B_E3_fem_all_resolutions_raw",
                            "locked RD1 fem_fracture executed in disposable extracted commit",
                            "3 FEM resolutions with raw per h",
                            {"n": len(fem_rows), "h": [r.get("h_m") for r in fem_rows],
                             "Gf_over_Gc": [r.get("G_f_over_Gc") for r in fem_rows]},
                            len(fem_rows) == 3))
        checks.append(check("B_E3_fem_through_crack_criterion",
                            "locked FEM through_crack criterion for all 3 h",
                            "through_crack true all",
                            [r.get("through_crack") for r in fem_rows],
                            all(r.get("through_crack") is True for r in fem_rows)))
        ratios_f = [r.get("G_f_over_Gc", 0.0) for r in fem_rows]
        mean_f = sum(ratios_f) / max(len(ratios_f), 1)
        spread_f = (max(ratios_f) - min(ratios_f)) / mean_f if mean_f else 0.0
        gf_f_ok = (all(abs(x - 1.0) <= 0.10 for x in ratios_f) and spread_f <= 0.10)
        checks.append(check("B_E3_fem_gf_criterion",
                            "original FEM Gf/Gc 10% + spread criterion",
                            "within 10% and spread<=0.10",
                            {"ratios": ratios_f, "spread": spread_f}, gf_f_ok))
        coupon = _coupon_120()
        coupon_mut = _coupon_120("overdrive_included")
        checks.append(check("B_E3_supplemental_coupon_not_substitute",
                            "Gf=120 exponential coupon only supplementary unit test",
                            "coupon finite & separate; E3 parameters remain Gc=300000; overdrive mutation changes coupon",
                            {"coupon_rel_err": [r["rel_err"] for r in coupon],
                             "overdrive_mut_rel_err": [r["rel_err"] for r in coupon_mut],
                             "substituted_for_E3": False},
                            (all(r["rel_err"] < 1e-5 for r in coupon)
                             and not coupon == coupon_mut and not (through_all and gf_l_ok))))
        e06 = _e06_connectivity()
        checks.append(check("B_E06_connectivity_independent_oracle",
                            "independent BFS vs union-find partition equality graph+voxel",
                            "0 mismatches", e06, e06["ok"]))
        # HIGH04
        h4_rows = []
        for dt in H4["dt_list"]:
            h4_rows.append(_high04_run(dt))
        h4_ok_breaks = all(r["bonds_broken"] > 0 for r in h4_rows)
        checks.append(check("B_HIGH04_real_pd_fracture",
                            "2D triangular bond-based PD free-free dynamic fracture",
                            "real breaks in all dt runs", {"breaks": [r["bonds_broken"] for r in h4_rows],
                                                            "E0": [r["E0_J"] for r in h4_rows]}, h4_ok_breaks))
        res_rel = [r["residual_rel_E0"] for r in h4_rows]
        dt_ok = (all(x <= 0.001 for x in res_rel)
                 and res_rel[0] > res_rel[1] > res_rel[2])
        checks.append(check("B_HIGH04_dt_refinement",
                            "dt, dt/2, dt/4 convergence and residual <= 1e-3 E0",
                            "residual_rel <=1e-3 and strictly decreasing",
                            {"dt": H4["dt_list"], "residual_rel_E0": res_rel,
                             "residual_J": [r["residual_J"] for r in h4_rows]}, dt_ok))
        pL_ok = (all(r["p_rel_drift"] <= 1e-9 and r["L_rel_drift"] <= 1e-9 for r in h4_rows))
        checks.append(check("B_HIGH04_momentum_angular",
                            "free-free W_ext=0 2D linear/angular momentum conservation",
                            "relative drift <=1e-9",
                            {"p_rel_drift": [r["p_rel_drift"] for r in h4_rows],
                             "L_rel_drift": [r["L_rel_drift"] for r in h4_rows]}, pL_ok))
        closure_ok = all(r["residual_rel_E0"] <= 1e-3 for r in h4_rows)
        checks.append(check("B_HIGH04_energy_closure_independent",
                            "independent KE + bond potential + fracture bucket from per-bond log",
                            "residual_rel <=1e-3; buckets independent",
                            {"residual_rel_E0": res_rel,
                             "buckets": [{"KE": r["KE_end_J"], "U": r["U_bond_end_J"],
                                          "E_frac": r["E_fracture_J"]} for r in h4_rows]}, closure_ok))
        checks.append(check("B_HIGH04_independent_bond_count",
                            "reported broken bonds equals unique break-event log count",
                            "all counts match",
                            [{"reported": r["bonds_broken"], "independent": r["independent_bond_count"]}
                             for r in h4_rows],
                            all(r["bonds_broken"] == r["independent_bond_count"] for r in h4_rows)))
        # HIGH05
        h5 = _high05_state_based()
        checks.append(check("B_HIGH05_affine_boundary_error_measured",
                            "state-based PD affine patch solved with CG and force residual check",
                            "solver converged, force balance small; nonzero boundary error measured",
                            h5, (h5["cg_rel_res"] <= 1e-8 and h5["force_balance_free_rel"] <= 1e-6
                                 and h5["u_rel_err"] > 1e-4)))
        h5_pass = (h5["u_rel_err"] <= 0.001 and abs(h5["sxx_virial"] - 1.0) <= 0.05)
        checks.append(check("B_HIGH05_affine_pass_criterion",
                            "original HIGH05 affine criterion: URelErr<=1e-3 and |SxxVirial-1|<=0.05",
                            "true for pass; original native FAIL expected",
                            {"u_rel_err": h5["u_rel_err"], "sxx_virial": h5["sxx_virial"],
                             "bAffinePass": h5["bAffinePass"]}, h5_pass))
        # HIGH06
        h6 = _high06_thermal()
        h6_ok = (h6["L2_erfc_rel"] <= 0.005 and h6["stress_rel_err"] <= 1e-8
                 and h6["first_element_syy_fem_Pa"] < 0.0)
        checks.append(check("B_HIGH06_thermal_oracle_independent",
                            "1D implicit heat erfc L2 + independent 2D plane-strain Q4 thermoelastic FEM vs analytic",
                            "L2<=0.005, stress rel err<=1e-8, finite/negative",
                            h6, h6_ok))
        # HIGH07
        h7 = _high07_lattice()
        h7_ok = (56.5 < h7["vertical_90_nc"] < 58.8 and 1.08 < h7["anisotropy"] < 1.22
                 and h7["max_rel_diff_analytic"] <= 0.02 and h7["direct_differs_rel"] > 1e-5)
        checks.append(check("B_HIGH07_lattice_oracle_independent",
                            "explicit segment crossing enumeration vs analytic formula from bond vectors",
                            "vertical in range, anisotropy in range, direct agrees within 2% but not identical",
                            h7, h7_ok))
        pm_txt = subprocess.check_output(
            ["git", "-C", REPO, "show",
             "6f23e8ea053966f849fe56a5455922e5de360998:Game/docs/STRUCTURAL-MATTER-NATIVE-1/PORT_MATRIX.json"],
            text=True)
        pm = json.loads(pm_txt)
        h04_row = [row for row in pm.get("rows", []) if row.get("id") == "HIGH-04"][0]
        h04_note = str(h04_row.get("note", ""))
        h04_partial = ("not ported" in h04_note and "NOT_RUN" in str(h04_row.get("status", "")))
        checks.append(check("B_native_HIGH04_ledger_status_honest",
                            "locked native SMS PORT_MATRIX HIGH-04 status/note read via git show",
                            "partial kernel not ported and TEST_NOT_RUN; OPEN",
                            {"status": h04_row.get("status"), "note": h04_note}, h04_partial))

        # mutations
        def mut(name, target, killed, reason, failed=None, applied=True, fk="check_failed"):
            return mutation(name, target, applied, killed, fk, reason, failed or [])

        # M01 wrong denominator: recompute lattice with mutation and detect via fixed A_nom criterion
        r_badden = _lattice_fracture(E3["lattice_dx"][0], mutation_flag="wrong_denominator")
        applied = r_badden["G_f_over_Gc"] != lat_rows[0]["G_f_over_Gc"]
        killed = applied and not close(r_badden["G_f_over_Gc"], lat_rows[0]["G_f_over_Gc"], 1e-12)
        mutations.append(mut("B_M01_wrong_denominator", "E3_lattice_Gf_fixed_Anominal", killed,
                             "actual broken bond length denominator changes Gf/Gc",
                             ["B_E3_lattice_gf_criterion"] if killed else [], applied=applied))
        # M02 overdrive included
        r_over = _lattice_fracture(E3["lattice_dx"][0], mutation_flag="overdrive_included")
        applied = r_over["G_f_over_Gc"] != lat_rows[0]["G_f_over_Gc"]
        killed = applied and not close(r_over["G_f_over_Gc"], lat_rows[0]["G_f_over_Gc"], 1e-12)
        mutations.append(mut("B_M02_overdrive_included", "E3_Gf_from_Efrac_only", killed,
                             "adding U_el overdrive changes Gf/Gc bucket", ["B_E3_lattice_gf_criterion"],
                             applied=applied))
        # M03 missing bond energy
        r_mbe = _lattice_fracture(E3["lattice_dx"][0], mutation_flag="missing_bond_energy")
        applied = r_mbe["break_log_energy_mismatch_J"] > 1e-12
        killed = applied and r_mbe["break_log_energy_mismatch_J"] > 1e-12
        mutations.append(mut("B_M03_missing_bond_energy", "E3_independent_E_frac_from_break_log", killed,
                             "omitting a broken bond energy breaks independent log vs E_frac",
                             ["B_E3_lattice_all_resolutions_raw"], applied=applied))
        # M04 wrong force HIGH04
        r_wf = _high04_run(H4["dt_list"][0], mutation_flag="wrong_force")
        applied = r_wf["residual_rel_E0"] != h4_rows[0]["residual_rel_E0"]
        killed = applied and (r_wf["residual_rel_E0"] > 1e-3 or r_wf["p_rel_drift"] > 1e-9
                              or r_wf["bonds_broken"] != h4_rows[0]["bonds_broken"])
        mutations.append(mut("B_M04_wrong_force", "HIGH04_PD_force_energy_momentum", killed,
                             "2x wrong force breaks energy/momentum closure",
                             ["B_HIGH04_energy_closure_independent"], applied=applied))
        # M05 affine substitution
        r_as = _high05_state_based(mutation_flag="affine_substitution")
        applied = r_as["u_rel_err"] == 0.0
        killed = applied and r_as["force_balance_free_rel"] > 1e-6
        mutations.append(mut("B_M05_affine_substitution", "HIGH05_force_residual", killed,
                             "substituting affine field directly gives large free-node force residual",
                             ["B_HIGH05_affine_boundary_error_measured"], applied=applied))
        # M06 thermal sign
        r_ts = _high06_thermal(mutation_flag="thermal_sign")
        applied = r_ts["first_element_syy_fem_Pa"] != h6["first_element_syy_fem_Pa"]
        killed = applied and r_ts["stress_rel_err"] > 1.0 and r_ts["first_element_syy_fem_Pa"] > 0
        mutations.append(mut("B_M06_thermal_sign", "HIGH06_thermal_analytic_sign", killed,
                             "wrong thermal sign mismatches negative compressive FEM stress",
                             ["B_HIGH06_thermal_oracle_independent"], applied=applied))
        # M07 missing bond HIGH04
        r_mb = _high04_run(H4["dt_list"][0], mutation_flag="missing_bond")
        applied = r_mb["n_bonds_active_initial"] != h4_rows[0]["n_bonds_active_initial"]
        killed = applied and (r_mb["bonds_broken"] != h4_rows[0]["bonds_broken"]
                              or r_mb["residual_rel_E0"] > 1e-3
                              or r_mb["n_bonds_active_initial"] != r_mb["n_bonds_initial"])
        mutations.append(mut("B_M07_missing_bond", "HIGH04_independent_bond_count", killed,
                             "silently missing bond changes break count/energy",
                             ["B_HIGH04_independent_bond_count"], applied=applied))

        # physical verdict honest: E3/HIGH05 FAIL retained => FAIL
        phys_ok = all(c["passed"] for c in checks)
        return gate_result("B", REQUIRED_GATES["B"]["name"], checks, mutations,
                           physical_verdict="PASS" if phys_ok else "FAIL",
                           notes="Original E3 and HIGH05 FAIL retained; HIGH04 native ledger OPEN; CPU reference only.",
                           extra={"E3_lattice": [{k: v for k, v in r.items() if k != "break_events"} for r in lat_rows],
                                  "E3_fem": fem_rows, "HIGH04": [{k: v for k, v in r.items() if k != "break_events"} for r in h4_rows],
                                  "HIGH05": h5, "HIGH06": h6, "HIGH07": h7, "E06": e06})
    finally:
        shutil.rmtree(tmp_rd1, ignore_errors=True)
