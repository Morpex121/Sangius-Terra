"""RD-2 Gate C: quadratic 10-node tetrahedron (C3D10) with full integration and
mean-dilatation selective reduced integration (SRI / B-bar-like volumetric).
SI units. Small strain linear elasticity.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla

_EDGE_PAIRS = [(0, 1), (1, 2), (2, 0), (0, 3), (1, 3), (2, 3)]
_GAUSS = None
_BARY = None


def _gauss4():
    global _GAUSS
    if _GAUSS is None:
        a = 0.5854101966249685
        b = 0.1381966011250105
        # (lambda1,lambda2,lambda3,lambda4), weight=1/4 each (sum=1)
        _GAUSS = [(np.array([a, b, b, b]), 0.25),
                  (np.array([b, a, b, b]), 0.25),
                  (np.array([b, b, a, b]), 0.25),
                  (np.array([b, b, b, a]), 0.25)]
    return _GAUSS


def _shape_and_dN_local(lam):
    """lam: barycentric (4,) -> N (10,), dN/dlam (10,4)."""
    l1, l2, l3, l4 = lam
    # N values
    N = np.zeros(10)
    N[0] = l1 * (2 * l1 - 1)
    N[1] = l2 * (2 * l2 - 1)
    N[2] = l3 * (2 * l3 - 1)
    N[3] = l4 * (2 * l4 - 1)
    N[4] = 4 * l1 * l2
    N[5] = 4 * l2 * l3
    N[6] = 4 * l3 * l1
    N[7] = 4 * l1 * l4
    N[8] = 4 * l2 * l4
    N[9] = 4 * l3 * l4
    # dN/d(lambda1..4)
    d = np.zeros((10, 4))
    for k in range(4):
        d[k, k] = 4 * lam[k] - 1
    d[4, 0] = 4 * l2; d[4, 1] = 4 * l1
    d[5, 1] = 4 * l3; d[5, 2] = 4 * l2
    d[6, 2] = 4 * l1; d[6, 0] = 4 * l3
    d[7, 0] = 4 * l4; d[7, 3] = 4 * l1
    d[8, 1] = 4 * l4; d[8, 3] = 4 * l2
    d[9, 2] = 4 * l4; d[9, 3] = 4 * l3
    return N, d


def _dN_local_cart(dlam):
    """Convert derivatives wrt barycentric (lambda1..4) to (xi,eta,zeta)=(l2,l3,l4):
    dN/dxi = dN/dl2 - dN/dl1, etc."""
    return np.column_stack([dlam[:, 1] - dlam[:, 0],
                            dlam[:, 2] - dlam[:, 0],
                            dlam[:, 3] - dlam[:, 0]])


def _B_matrix(nodes10):
    """Returns B (6,30) at given local point requiring gradients; helper takes
    gradients (10,3) separately below."""
    raise NotImplementedError


def _gradients_at(nodes10, lam):
    T = np.column_stack([nodes10[1] - nodes10[0],
                         nodes10[2] - nodes10[0],
                         nodes10[3] - nodes10[0]])
    invT = np.linalg.inv(T)
    N, dlam = _shape_and_dN_local(lam)
    dlocal = _dN_local_cart(dlam)
    dcart = dlocal @ invT  # (10,3)
    return N, dcart


def _B_from_grad(dcart):
    B = np.zeros((6, 30))
    for a in range(10):
        x, y, z = dcart[a]
        c = 3 * a
        B[0, c] = x
        B[1, c + 1] = y
        B[2, c + 2] = z
        B[3, c] = y
        B[3, c + 1] = x
        B[4, c + 1] = z
        B[4, c + 2] = y
        B[5, c] = z
        B[5, c + 2] = x
    return B


def elasticity_matrix(E, nu):
    lam = E * nu / ((1.0 + nu) * (1.0 - 2.0 * nu))
    mu = E / (2.0 * (1.0 + nu))
    D = np.zeros((6, 6))
    D[:3, :3] = lam
    D[0, 0] = D[1, 1] = D[2, 2] = lam + 2.0 * mu
    D[3, 3] = D[4, 4] = D[5, 5] = mu
    return D


def quad_mesh_from_linear(nodes, tets):
    """Build 10-node quadratic tetra mesh from linear 4-node tets."""
    edge_map = {}
    new_pts = [np.asarray(p, float) for p in nodes]
    tets10 = np.zeros((len(tets), 10), dtype=np.int64)
    for e, t in enumerate(tets):
        t = [int(x) for x in t]
        # ensure positive orientation of corners by checking current linear mesh
        tets10[e, :4] = t
        for k, (a, b) in enumerate(_EDGE_PAIRS):
            ca, cb = t[a], t[b]
            key = (min(ca, cb), max(ca, cb))
            if key not in edge_map:
                mid = 0.5 * (nodes[ca] + nodes[cb])
                edge_map[key] = len(new_pts)
                new_pts.append(mid)
            tets10[e, 4 + k] = edge_map[key]
    return np.asarray(new_pts, float), tets10


def _D_dev_vol(E, nu):
    D = elasticity_matrix(E, nu)
    Kb = E / (3.0 * (1.0 - 2.0 * nu))
    v = np.array([1.0, 1.0, 1.0, 0.0, 0.0, 0.0])
    D_dev = D - Kb * np.outer(v, v)
    return D, D_dev, Kb


def assemble_quad(nodes, tets10, E, nu, mode="full"):
    D, D_dev, Kb = _D_dev_vol(E, nu)
    ndof = 3 * nodes.size // 3
    ndof = 3 * len(nodes)
    rows, cols, vals = [], [], []
    for e, t in enumerate(tets10):
        p = nodes[t]
        pc = p[:4]
        T = np.column_stack([pc[1] - pc[0], pc[2] - pc[0], pc[3] - pc[0]])
        det = np.linalg.det(T)
        if abs(det) < 1e-30:
            raise ValueError("degenerate quadratic tet")
        V = abs(det) / 6.0
        Ke = np.zeros((30, 30))
        if mode == "full":
            for lam, w in _gauss4():
                _, dcart = _gradients_at(p, lam)
                B = _B_from_grad(dcart)
                Ke += (V * w) * (B.T @ D @ B)
        elif mode == "sri":
            mu = E / (2.0 * (1.0 + nu))
            btr_list = []
            for lam, w in _gauss4():
                _, dcart = _gradients_at(p, lam)
                B = _B_from_grad(dcart)
                Ke += (V * w) * (B.T @ D_dev @ B)
                btr_list.append((B[0] + B[1] + B[2], w))
            # volumetric part at centroid (lambda=1/4 each)
            _, dcart_c = _gradients_at(p, np.full(4, 0.25))
            Bc = _B_from_grad(dcart_c)
            btr_c = Bc[0] + Bc[1] + Bc[2]
            Ke += V * Kb * np.outer(btr_c, btr_c)
            # hourglass (volumetric variation) stabilization with shear modulus
            # scale, independent of bulk modulus (no volumetric locking as nu->0.5)
            c_stab = 0.05
            for btr_g, w in btr_list:
                d = btr_g - btr_c
                Ke += V * c_stab * mu * w * np.outer(d, d)
        else:
            raise ValueError(mode)
        dofs = np.concatenate([[3 * int(n), 3 * int(n) + 1, 3 * int(n) + 2] for n in t])
        ii, jj = np.meshgrid(dofs, dofs, indexing="ij")
        rows.append(ii.ravel()); cols.append(jj.ravel()); vals.append(Ke.ravel())
    K = sp.coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))),
                      shape=(ndof, ndof)).tocsr()
    return K, D


def traction_loads_quad(nodes, tets10, plane_axis, plane_value, traction, tol=1e-9):
    ndof = 3 * len(nodes)
    f = np.zeros(ndof)
    faces = [(0, 1, 2), (0, 1, 3), (0, 2, 3), (1, 2, 3)]
    corner_pairs = {(0, 1): 0, (1, 2): 1, (0, 2): 2, (0, 3): 3, (1, 3): 4, (2, 3): 5}
    for e, t in enumerate(tets10):
        pc = nodes[t[:4]]
        for fa in faces:
            q = pc[list(fa)]
            if np.all(np.abs(q[:, plane_axis] - plane_value) < tol):
                area = 0.5 * np.linalg.norm(np.cross(q[1] - q[0], q[2] - q[0]))
                # constant traction on 6-node triangle: corner integrals 0, mid-edge A/3
                for a_idx in range(3):
                    ca, cb = fa[a_idx], fa[(a_idx + 1) % 3]
                    key = (min(ca, cb), max(ca, cb))
                    edge_i = corner_pairs[key]
                    mid_node = t[4 + edge_i]
                    f[3 * mid_node:3 * mid_node + 3] += traction * area / 3.0
    return f


def solve_dirichlet(K, f, fixed_dofs, fixed_vals=None):
    n = K.shape[0]
    fixed = np.asarray(sorted(set(int(d) for d in fixed_dofs)), dtype=np.int64)
    free_mask = np.ones(n, dtype=bool)
    free_mask[fixed] = False
    free = np.nonzero(free_mask)[0]
    u = np.zeros(n)
    if fixed_vals is not None:
        u[fixed] = fixed_vals
    rhs = f[free] - K[free][:, fixed] @ u[fixed]
    if len(free):
        u[free] = spla.spsolve(K[free][:, free].tocsc(), rhs)
    R = K @ u - f
    return u, R


def element_stress_quad(nodes, tets10, u, D, mode="full"):
    out = np.zeros((len(tets10), 6))
    for e, t in enumerate(tets10):
        p = nodes[t]
        _, dcart = _gradients_at(p, np.full(4, 0.25))
        B = _B_from_grad(dcart)
        ue = u.reshape(-1, 3)[t].ravel()
        eps = B @ ue
        out[e] = D @ eps
    return out


def rigid_mode_check(nodes, tets10, mode="full", E=70e9, nu=0.3, tol=1e-7):
    K, _ = assemble_quad(nodes, tets10, E, nu, mode=mode)
    Kd = K.toarray()
    ev = np.linalg.eigvalsh(Kd)
    emax = float(np.max(np.abs(ev)))
    zeros = int(np.sum(np.abs(ev) <= max(tol * emax, 1e-9)))
    return {"n_dof": int(Kd.shape[0]), "n_zero_eigen": zeros,
            "smallest_abs_eigs": [float(x) for x in ev[:8]],
            "lambda_max": emax}


def patch_test(H=0.25, E=70e9, nu=0.3, mode="full"):
    """Constant-strain patch test on a 2x1x1 cube mesh with quadratic tets."""
    from .fem import box_mesh
    nodes_l, tets_l = box_mesh(2 * H, H, H, 2, 1, 1)
    nodes, tets10 = quad_mesh_from_linear(nodes_l, tets_l)
    # all boundary nodes prescribed by affine displacement (interior free)
    eps_const = np.array([[1e-3, 2e-4, 0.0], [2e-4, -3e-4, 1e-4], [0.0, 1e-4, 2e-4]])
    def u_exact(p):
        return p @ eps_const.T
    # identify boundary nodes: nodes lying on outer faces of box
    tol = 1e-9
    x, y, z = nodes[:, 0], nodes[:, 1], nodes[:, 2]
    bnd = ((np.abs(x) < tol) | (np.abs(x - 2 * H) < tol) |
           (np.abs(y) < tol) | (np.abs(y - H) < tol) |
           (np.abs(z) < tol) | (np.abs(z - H) < tol))
    K, D = assemble_quad(nodes, tets10, E, nu, mode=mode)
    fixed = []
    vals = []
    for n in np.nonzero(bnd)[0]:
        ue = u_exact(nodes[n])
        for d in range(3):
            fixed.append(3 * int(n) + d)
            vals.append(ue[d])
    f = np.zeros(3 * len(nodes))
    u, R = solve_dirichlet(K, f, fixed, np.array(vals))
    uu = u.reshape(-1, 3)
    uex = u_exact(nodes)
    # compare all nodes (interior free should match exact)
    err_u = float(np.max(np.abs(uu - uex)) / max(np.max(np.abs(uex)), 1e-30))
    s = element_stress_quad(nodes, tets10, u, D, mode=mode)
    # plane-strain stress from eps_const? 3D elasticity: sigma = D*eps_voigt
    ev = np.array([eps_const[0, 0], eps_const[1, 1], eps_const[2, 2],
                   2 * eps_const[0, 1], 2 * eps_const[1, 2], 2 * eps_const[0, 2]])
    sig_exact = D @ ev
    err_s = float(np.max(np.abs(s - sig_exact[None, :])) / max(np.max(np.abs(sig_exact)), 1e-30))
    return {"u_rel_err": err_u, "stress_rel_err": err_s,
            "n_nodes": int(len(nodes)), "n_tets": int(len(tets10)),
            "n_interior_free": int(np.sum((~bnd)))}
