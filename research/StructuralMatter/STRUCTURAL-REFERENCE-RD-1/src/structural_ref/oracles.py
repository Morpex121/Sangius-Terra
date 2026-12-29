"""Independent oracles (analytic / geometric enumeration), not solver-derived."""
from __future__ import annotations

import math
from typing import Dict, Iterable, List, Sequence, Tuple

import numpy as np


def plane_stress_C(E: float, nu: float) -> np.ndarray:
    """2D plane-stress stiffness matrix in Voigt order [xx, yy, xy_engineering]."""
    c = E / (1.0 - nu * nu)
    return c * np.array([[1.0, nu, 0.0], [nu, 1.0, 0.0], [0.0, 0.0, (1.0 - nu) / 2.0]], dtype=float)


def timoshenko_cantilever(P: float, L: float, H: float, t: float, E: float, nu: float, kappa: float = 5.0 / 6.0) -> Dict[str, float]:
    G = E / (2.0 * (1.0 + nu))
    I = t * H ** 3 / 12.0
    A = H * t
    eb = P * L ** 3 / (3.0 * E * I)
    shear = P * L / (kappa * G * A)
    return {
        "Euler_Bernoulli_m": float(eb),
        "shear_m": float(shear),
        "Timoshenko_m": float(eb + shear),
        "G_Pa": float(G),
        "I_m4": float(I),
        "A_m2": float(A),
    }


def triangular_cell_bonds(a: float) -> Tuple[np.ndarray, float]:
    """Undirected nearest-neighbor bond vectors per primitive cell of a triangular lattice."""
    ang = np.deg2rad([0.0, 60.0, 120.0])
    vecs = a * np.stack([np.cos(ang), np.sin(ang)], axis=1)
    area = math.sqrt(3.0) * a * a / 2.0
    return vecs, float(area)


def pd_cell_bonds(a: float, horizon: float) -> Tuple[np.ndarray, float]:
    """Undirected triangular-lattice bond vectors with length <= horizon, once per cell."""
    a1 = np.array([a, 0.0])
    a2 = np.array([a / 2.0, a * math.sqrt(3.0) / 2.0])
    vecs = []
    # enough integer range for horizon <= 4a
    for m in range(-6, 7):
        for n in range(-6, 7):
            if m == 0 and n == 0:
                continue
            v = m * a1 + n * a2
            L = float(np.linalg.norm(v))
            if L <= horizon + 1e-12:
                # keep each undirected pair once: lexicographic positive
                if (v[0] > 1e-12) or (abs(v[0]) <= 1e-12 and v[1] > 0):
                    vecs.append(v)
    area = math.sqrt(3.0) * a * a / 2.0
    return np.asarray(vecs, dtype=float), float(area)


def lattice_elastic_constants(bond_vectors: np.ndarray, cell_area: float, k: float) -> Dict[str, float]:
    """Effective plane-stress constants from affine energy sum over undirected bonds per cell.

    Each bond vector r with unit n has energy 0.5*k*(n^T * eps * r)^2 = 0.5*k*L^2*(n^T eps n)^2.
    W = sum_bonds / cell_area. Stiffness k is the axial spring stiffness [N/m] per bond.
    """
    r = np.asarray(bond_vectors, dtype=float)
    L = np.linalg.norm(r, axis=1)
    n = r / L[:, None]
    L2 = L * L

    def W(eps: np.ndarray) -> float:
        # n^T eps n (tensor 2x2)
        val = n[:, 0] ** 2 * eps[0, 0] + n[:, 1] ** 2 * eps[1, 1] + 2.0 * n[:, 0] * n[:, 1] * eps[0, 1]
        return float(0.5 * k * np.sum(L2 * val * val) / cell_area)

    e_xx = np.array([[1.0, 0.0], [0.0, 0.0]])
    e_yy = np.array([[0.0, 0.0], [0.0, 1.0]])
    e_xy = np.array([[0.0, 0.5], [0.5, 0.0]])
    C11 = 2.0 * W(e_xx)
    C22 = 2.0 * W(e_yy)
    W11 = W(e_xx + e_yy)
    C12 = W11 - 0.5 * C11 - 0.5 * C22
    C66 = 2.0 * W(e_xy)
    nu = C12 / C11 if C11 != 0 else float("nan")
    E = C11 * (1.0 - nu * nu)
    return {
        "C11": float(C11), "C22": float(C22), "C12": float(C12), "C66": float(C66),
        "E": float(E), "nu": float(nu),
        "isotropy_residual": float(abs(C66 - (C11 - C12) / 2.0) / max(abs(C11), 1e-300)),
    }


def segment_crossings(nodes: np.ndarray, bonds: np.ndarray, p0: np.ndarray, p1: np.ndarray) -> int:
    """Count undirected bonds whose interior crosses segment p0-p1 (proper intersection)."""
    x1, y1 = nodes[bonds[:, 0], 0], nodes[bonds[:, 0], 1]
    x2, y2 = nodes[bonds[:, 1], 0], nodes[bonds[:, 1], 1]
    x3, y3 = float(p0[0]), float(p0[1])
    x4, y4 = float(p1[0]), float(p1[1])

    def orient(ax, ay, bx, by, cx, cy):
        return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)

    o1 = orient(x1, y1, x2, y2, x3, y3)
    o2 = orient(x1, y1, x2, y2, x4, y4)
    o3 = orient(x3, y3, x4, y4, x1, y1)
    o4 = orient(x3, y3, x4, y4, x2, y2)
    cross = (o1 * o2 < -1e-18) & (o3 * o4 < -1e-18)
    return int(np.count_nonzero(cross))


def build_lattice_patch(a: float, nx: int, ny: int) -> Tuple[np.ndarray, np.ndarray]:
    """Triangular lattice patch with nearest-neighbor bonds (node positions and bond indices)."""
    pts = []
    idx = {}
    for j in range(ny):
        y = j * (math.sqrt(3.0) / 2.0) * a
        off = 0.5 * a if (j % 2) else 0.0
        for i in range(nx):
            idx[(i, j)] = len(pts)
            pts.append([i * a + off, y])
    nodes = np.asarray(pts, dtype=float)
    bonds = []
    for j in range(ny):
        for i in range(nx):
            p = idx[(i, j)]
            if (i + 1, j) in idx and i + 1 < nx:
                bonds.append((p, idx[(i + 1, j)]))
            if j + 1 < ny:
                # up-right and up-left neighbors depending on row offset
                if j % 2 == 0:
                    cand = [(i, j + 1), (i - 1, j + 1)]
                else:
                    cand = [(i, j + 1), (i + 1, j + 1)]
                for c in cand:
                    if c in idx:
                        bonds.append((p, idx[c]))
    return nodes, np.asarray(bonds, dtype=int)


def crossing_density_oracle(a: float, orientations_deg: Sequence[float] = (90.0, 60.0, 30.0, 0.0),
                            shifts: int = 24, length_cells: int = 40) -> Dict[str, object]:
    """Independent lattice bond crossing density n_c [1/m] via explicit enumeration.

    Enumerates undirected bonds of a large triangular patch crossing a segment of length
    L = length_cells * a at several orientations and lateral shifts; each bond counted once.
    No use of any solver matrix or analytic formula.
    """
    nx = 2 * length_cells + 12
    ny = 2 * length_cells + 12
    nodes, bonds = build_lattice_patch(a, nx, ny)
    # center of patch
    cx = 0.5 * (nodes[:, 0].min() + nodes[:, 0].max())
    cy = 0.5 * (nodes[:, 1].min() + nodes[:, 1].max())
    L = length_cells * a
    out = {}
    for ang in orientations_deg:
        th = math.radians(ang)
        d = np.array([math.cos(th), math.sin(th)])
        n = np.array([-d[1], d[0]])
        counts = []
        # shifts along normal and along segment; keep segment inside patch
        for s in np.linspace(-3.0 * a, 3.0 * a, shifts):
            c = np.array([cx, cy]) + s * n
            p0 = c - 0.5 * L * d
            p1 = c + 0.5 * L * d
            counts.append(segment_crossings(nodes, bonds, p0, p1))
        counts_arr = np.asarray(counts, dtype=float)
        out[f"{ang:g}"] = {
            "mean_count": float(counts_arr.mean()),
            "mean_nc_per_m": float(counts_arr.mean() / L),
            "min_nc_per_m": float(counts_arr.min() / L),
            "max_nc_per_m": float(counts_arr.max() / L),
            "shifts": int(shifts),
            "segment_length_m": float(L),
            "bonds_in_patch": int(len(bonds)),
        }
    vertical = out.get("90")
    if vertical is None:
        vertical = list(out.values())[0]
    avg_nc = float(np.mean([v["mean_nc_per_m"] for v in out.values()]))
    return {
        "spacing_m": float(a),
        "orientations": out,
        "vertical_90_nc_per_m": float(vertical["mean_nc_per_m"]),
        "orientation_average_nc_per_m": avg_nc,
        "anisotropy_ratio": float(max(v["mean_nc_per_m"] for v in out.values()) / min(v["mean_nc_per_m"] for v in out.values())),
    }


def exact_one_element_dissipation(E: float, eps0: float, epsc: float) -> Dict[str, float]:
    """Analytic integral for law sigma=(1-D)E*eps, D=(eps-eps0)/(epsc-eps0), eps in [eps0,epsc]."""
    integrand = lambda e: (1.0 - (e - eps0) / (epsc - eps0)) * E * e if eps0 <= e <= epsc else (E * e if e < eps0 else 0.0)
    # closed form: E/6*(epsc-eps0)*(epsc+2*eps0)
    closed = E / 6.0 * (epsc - eps0) * (epsc + 2.0 * eps0)
    # independent high-resolution Simpson over the damaging range [eps0, epsc] only
    xs2 = np.linspace(eps0, epsc, 4001)
    simpson = lambda x, y: float((x[1] - x[0]) / 3.0 * (y[0] + y[-1] + 4.0 * y[1:-1:2].sum() + 2.0 * y[2:-1:2].sum()))
    num = simpson(xs2, E * xs2 * (1.0 - (xs2 - eps0) / (epsc - eps0)))
    return {"closed_form": float(closed), "simpson": float(num), "rel_diff": float(abs(closed - num) / abs(closed))}
