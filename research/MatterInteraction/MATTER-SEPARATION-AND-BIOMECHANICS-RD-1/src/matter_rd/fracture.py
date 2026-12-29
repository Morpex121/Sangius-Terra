"""F06 resolution sweep and fracture energy on fixed A_nominal (E3 remains OPEN/FAIL).

CHANGED_MODEL analogue: coarse triangulated lattice SENT specimen (0.6 x 0.3 m,
notch at x=0.3 from y=0.15 to top, load along x). Prior E3 grids .04/.025/.02
were not re-run; this fixture uses dx=0.10/0.075/0.05 explicitly as a scaled
CPU analogue and its verdict does not close E3.
"""
import math
import warnings
import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.linalg import spsolve, MatrixRankWarning

from .common import bench

GC = 300.0e3      # J/m^2
A_NOMINAL = 0.15  # m^2 fixed for every resolution
E_MOD = 30.0e9    # Pa
THICK = 1.0       # m
L_X, L_Y = 0.6, 0.3
NOTCH_X = 0.3
NOTCH_TIP_Y = 0.15
RES = [(6, 6, 0.10), (8, 8, 0.075), (12, 12, 0.05)]  # (nx, ny, nominal dx)


def build_lattice(nx, ny):
    dx, dy = L_X / nx, L_Y / ny
    nodes = [(i * dx, j * dy) for j in range(ny + 1) for i in range(nx + 1)]
    bonds = []
    for j in range(ny + 1):
        for i in range(nx + 1):
            a = j * (nx + 1) + i
            if i < nx:
                bonds.append((a, a + 1))
            if j < ny:
                bonds.append((a, a + nx + 1))
            if i < nx and j < ny:
                bonds.append((a, a + nx + 2))         # diagonal +
                bonds.append((a + 1, a + nx + 1))     # diagonal -
    return nodes, bonds, dx, dy


def crossing_y(p, q, x0):
    """Return y where segment pq intersects vertical line x=x0, or None."""
    x1, y1 = p
    x2, y2 = q
    d1, d2 = x1 - x0, x2 - x0
    if abs(d1) < 1e-12 and abs(d2) < 1e-12:
        return None  # colinear vertical handled by midpoint
    if d1 == 0.0:
        return y1 if d2 > 0 else None
    if d2 == 0.0:
        return y2 if d1 < 0 else None
    if (d1 < 0 < d2) or (d2 < 0 < d1):
        t = d1 / (d1 - d2)
        return y1 + t * (y2 - y1)
    return None


def bond_crosses_segment(p, q, x0, y_lo, y_hi):
    """Bond intersects open/closed segment x=x0, y in [y_lo, y_hi]."""
    if abs(p[0] - x0) < 1e-12 and abs(q[0] - x0) < 1e-12:
        ym = 0.5 * (p[1] + q[1])
        return (y_lo - 1e-12 <= ym <= y_hi + 1e-12) and abs(q[1] - p[1]) > 1e-12
    yc = crossing_y(p, q, x0)
    if yc is None:
        return False
    return (y_lo - 1e-12 <= yc <= y_hi + 1e-12)


def count_crossings(nodes, bonds, x0, y_lo, y_hi):
    return sum(1 for a, b in bonds if bond_crosses_segment(nodes[a], nodes[b], x0, y_lo, y_hi))


def solve_step(nodes, bonds, active, k_by_bond, ux_fixed, uy_pin):
    n = len(nodes)
    ndof = 2 * n
    rows, cols, vals = [], [], []
    for idx, (a, b) in enumerate(bonds):
        if not active[idx]:
            continue
        pa, pb = nodes[a], nodes[b]
        vx, vy = pb[0] - pa[0], pb[1] - pa[1]
        L0 = math.hypot(vx, vy)
        ex, ey = vx / L0, vy / L0
        k = k_by_bond
        g = np.array([-ex, -ey, ex, ey])
        ke = k * np.outer(g, g)
        dofs = [2 * a, 2 * a + 1, 2 * b, 2 * b + 1]
        for r in range(4):
            for c in range(4):
                rows.append(dofs[r]); cols.append(dofs[c]); vals.append(ke[r, c])
    K = coo_matrix((vals, (rows, cols)), shape=(ndof, ndof)).tocsr()
    fixed = {}
    for i in ux_fixed:
        fixed[2 * i] = ux_fixed[i]
    fixed[2 * uy_pin + 1] = 0.0
    free = np.array([i for i in range(ndof) if i not in fixed])
    fdofs = np.array(sorted(fixed.keys()))
    fvals = np.array([fixed[i] for i in fdofs])
    rhs = -K[free][:, fdofs] @ fvals
    A = K[free][:, free]
    with warnings.catch_warnings():
        warnings.simplefilter("error", MatrixRankWarning)
        try:
            uf = spsolve(A.tocsc(), rhs)
        except Exception:
            return None
    if not np.all(np.isfinite(uf)):
        return None
    u = np.zeros(ndof)
    u[fdofs] = fvals
    u[free] = uf
    return u


def bond_strains(nodes, bonds, u):
    out = []
    for a, b in bonds:
        pa, pb = nodes[a], nodes[b]
        vx, vy = pb[0] - pa[0], pb[1] - pa[1]
        L0 = math.hypot(vx, vy)
        ex, ey = vx / L0, vy / L0
        du = (u[2 * b] - u[2 * a], u[2 * b + 1] - u[2 * a + 1])
        out.append((du[0] * ex + du[1] * ey) / L0)
    return out


def active_components(nodes, bonds, active):
    n = len(nodes)
    adj = [[] for _ in range(n)]
    for idx, (a, b) in enumerate(bonds):
        if active[idx]:
            adj[a].append(b); adj[b].append(a)
    labels = [-1] * n
    cid = 0
    for s in range(n):
        if labels[s] != -1:
            continue
        stack = [s]; labels[s] = cid
        while stack:
            x = stack.pop()
            for y in adj[x]:
                if labels[y] == -1:
                    labels[y] = cid; stack.append(y)
        cid += 1
    return cid, labels


def run_resolution(nx, ny, dx_nom):
    nodes, bonds, dx, dy = build_lattice(nx, ny)
    # Notch line is offset by 0.3*dx from the x=0.3 column so no node lies exactly
    # on the notch above the tip (otherwise slit-line nodes become isolated DOFs).
    x_notch = NOTCH_X + 0.3 * dx
    active = []
    notch_removed = 0
    for a, b in bonds:
        p, q = nodes[a], nodes[b]
        if bond_crosses_segment(p, q, x_notch, NOTCH_TIP_Y + 1e-12, L_Y + 1e-9):
            active.append(False)
            notch_removed += 1
        else:
            active.append(True)
    n_c = count_crossings(nodes, bonds, x_notch, 0.0, NOTCH_TIP_Y - 1e-12)
    # also count crossing on the notch line as geometry oracle context
    e_b = GC * A_NOMINAL / max(1, n_c)
    k_bond = E_MOD * THICK  # A_bond/L0 = thickness
    eps_break = math.sqrt(2.0 * e_b / (k_bond * dx_nom * dx_nom))

    left = [j * (nx + 1) for j in range(ny + 1)]
    right = [j * (nx + 1) + nx for j in range(ny + 1)]
    pin = left[0]
    delta = 0.0
    step = 0.00025
    max_delta = 0.02
    broken = 0
    solver_limit = False
    converged_solves = 0
    while delta <= max_delta + 1e-12:
        ux_fixed = {}
        for i in left:
            ux_fixed[i] = -0.5 * delta
        for i in right:
            ux_fixed[i] = 0.5 * delta
        # fixed-point: solve, break over-threshold tension bonds, repeat
        for _ in range(60):
            u = solve_step(nodes, bonds, active, k_bond, ux_fixed, pin)
            if u is None:
                solver_limit = True
                break
            converged_solves += 1
            strains = bond_strains(nodes, bonds, u)
            over = [idx for idx in range(len(bonds)) if active[idx] and strains[idx] > eps_break]
            if not over:
                break
            for idx in over:
                active[idx] = False
                broken += 1
        else:
            solver_limit = True
        if solver_limit:
            break
        # through-crack: no active bond crosses remaining ligament segment
        remaining_cross = sum(1 for idx, (a, b) in enumerate(bonds)
                              if active[idx] and bond_crosses_segment(nodes[a], nodes[b], x_notch,
                                                                      0.0, NOTCH_TIP_Y - 1e-12))
        if remaining_cross == 0:
            break
        delta += step
    through = False
    if not solver_limit:
        remaining_cross = sum(1 for idx, (a, b) in enumerate(bonds)
                              if active[idx] and bond_crosses_segment(nodes[a], nodes[b], x_notch,
                                                                      0.0, NOTCH_TIP_Y - 1e-12))
        through = (remaining_cross == 0)
    # connected components at final state
    comps, _ = active_components(nodes, bonds, active)
    E_frac = broken * e_b
    G_f_nom = E_frac / A_NOMINAL
    # tension stress proxy on right boundary from last solve is not needed for gate
    return {
        "grid": [nx, ny], "dx_nominal_m": dx_nom, "dx_actual_m": dx, "dy_actual_m": dy,
        "nodes": len(nodes), "bonds": len(bonds), "notch_bonds_removed": notch_removed,
        "n_c_crossings_ligament": n_c, "e_b_J": e_b, "k_bond_N_per_m": k_bond,
        "eps_break": eps_break, "broken_bonds": broken,
        "E_frac_J": E_frac, "A_nominal_m2": A_NOMINAL, "G_f_nominal_J_per_m2": G_f_nom,
        "G_f_over_Gc": G_f_nom / GC, "through_crack": through,
        "solver_limit_reached": solver_limit, "final_delta_m": delta,
        "components": comps, "solves": converged_solves,
    }


def run_f06():
    results = []
    for nx, ny, dxn in RES:
        r = run_resolution(nx, ny, dxn)
        results.append(r)
    gfs = [r["G_f_nominal_J_per_m2"] for r in results]
    mean_gf = sum(gfs) / len(gfs)
    spread = (max(gfs) - min(gfs)) / mean_gf if mean_gf > 0 else float("inf")
    max_dev = max(abs(g / GC - 1.0) for g in gfs)
    all_through = all(r["through_crack"] for r in results)
    no_limit = all(not r["solver_limit_reached"] for r in results)
    return {
        "model": "2D triangulated lattice SENT analogue (CHANGED_MODEL scaled coarse)",
        "Gc_J_per_m2": GC, "A_nominal_m2": A_NOMINAL, "resolutions": results,
        "G_f_nominal_list": gfs, "mean_G_f": mean_gf, "spread": spread,
        "max_deviation_from_Gc": max_dev, "through_crack_all": all_through,
        "no_solver_limit": no_limit,
        "E3_prior_status": "FAIL_OPEN (STRUCTURAL-REFERENCE-RD-1 61db3d35; RD-2 cd4ef790; RD-3 51b708d0)",
        "E3_OPEN_BLOCKER": not (all_through and no_limit and max_dev <= 0.10 and spread <= 0.10),
    }
