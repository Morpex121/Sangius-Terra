"""F01 linear elastic Q4 plane-stress patch and F02 hyperelastic/anisotropic checks."""
import math
import numpy as np

from .common import Lcg


# ---------------- F01: 2D plane-stress Q4 FEM ----------------

def plane_stress_D(E, nu):
    c = E / (1.0 - nu * nu)
    return c * np.array([[1.0, nu, 0.0], [nu, 1.0, 0.0], [0.0, 0.0, (1.0 - nu) * 0.5]])


def q4_mesh(nx, ny, Lx=1.0, Ly=1.0):
    xs = np.linspace(0.0, Lx, nx + 1)
    ys = np.linspace(0.0, Ly, ny + 1)
    nodes = np.array([(xs[i], ys[j]) for j in range(ny + 1) for i in range(nx + 1)])
    elems = []
    for j in range(ny):
        for i in range(nx):
            n0 = j * (nx + 1) + i
            elems.append([n0, n0 + 1, n0 + nx + 2, n0 + nx + 1])
    return nodes, elems


def q4_stiffness(nodes, elems, E, nu):
    D = plane_stress_D(E, nu)
    ndof = 2 * len(nodes)
    K = np.zeros((ndof, ndof))
    gp = (-1.0 / math.sqrt(3.0), 1.0 / math.sqrt(3.0))
    for el in elems:
        xy = nodes[el]
        Ke = np.zeros((8, 8))
        for xi in gp:
            for eta in gp:
                dN = 0.25 * np.array([
                    [-(1 - eta), (1 - eta), (1 + eta), -(1 + eta)],
                    [-(1 - xi), -(1 + xi), (1 + xi), (1 - xi)]])
                J = dN @ xy
                detJ = np.linalg.det(J)
                dNdx = np.linalg.solve(J, dN)
                B = np.zeros((3, 8))
                for a in range(4):
                    B[0, 2 * a] = dNdx[0, a]
                    B[1, 2 * a + 1] = dNdx[1, a]
                    B[2, 2 * a] = dNdx[1, a]
                    B[2, 2 * a + 1] = dNdx[0, a]
                Ke += B.T @ D @ B * detJ
        dof = []
        for a in el:
            dof += [2 * a, 2 * a + 1]
        K[np.ix_(dof, dof)] += Ke
    return K


def q4_stress_field(nodes, elems, u, E, nu):
    D = plane_stress_D(E, nu)
    gp = (-1.0 / math.sqrt(3.0), 1.0 / math.sqrt(3.0))
    out = []
    for el in elems:
        xy = nodes[el]
        ue = np.array([u[2 * a:2 * a + 2] for a in el]).reshape(8)
        for xi in gp:
            for eta in gp:
                dN = 0.25 * np.array([
                    [-(1 - eta), (1 - eta), (1 + eta), -(1 + eta)],
                    [-(1 - xi), -(1 + xi), (1 + xi), (1 - xi)]])
                J = dN @ xy
                dNdx = np.linalg.solve(J, dN)
                B = np.zeros((3, 8))
                for a in range(4):
                    B[0, 2 * a] = dNdx[0, a]
                    B[1, 2 * a + 1] = dNdx[1, a]
                    B[2, 2 * a] = dNdx[1, a]
                    B[2, 2 * a + 1] = dNdx[0, a]
                out.append(D @ (B @ ue))
    return np.array(out)


def solve_dirichlet(K, f, fixed_dofs, fixed_vals):
    free = np.setdiff1d(np.arange(K.shape[0]), fixed_dofs)
    u = np.zeros(K.shape[0])
    u[fixed_dofs] = fixed_vals
    rhs = f[free] - K[np.ix_(free, fixed_dofs)] @ fixed_vals
    u[free] = np.linalg.solve(K[np.ix_(free, free)], rhs)
    return u


def run_f01():
    E, nu = 30e9, 0.3
    A = np.array([[2e-3, 5e-4], [-3e-4, 1e-3]])
    eps = 0.5 * (A + A.T)
    sigma_exact = plane_stress_D(E, nu) @ np.array([eps[0, 0], eps[1, 1], 2 * eps[0, 1]])
    affine = {}
    for n in (4, 8, 16):
        nodes, elems = q4_mesh(n, n)
        K = q4_stiffness(nodes, elems, E, nu)
        # prescribe all boundary nodes; affine field is exact for linear FEM
        bnode = [i for i, (x, y) in enumerate(nodes)
                 if i < n + 1 or i >= n * (n + 1) or i % (n + 1) in (0, n)]
        fixed = []
        vals = []
        u_exact = np.zeros(2 * len(nodes))
        for i, (x, y) in enumerate(nodes):
            ue = A @ np.array([x, y])
            u_exact[2 * i:2 * i + 2] = ue
        for i in bnode:
            fixed += [2 * i, 2 * i + 1]
            vals += [u_exact[2 * i], u_exact[2 * i + 1]]
        u = solve_dirichlet(K, np.zeros(2 * len(nodes)), np.array(fixed), np.array(vals))
        u_err = np.max(np.abs(u - u_exact)) / np.max(np.abs(u_exact))
        stresses = q4_stress_field(nodes, elems, u, E, nu)
        s_err = np.max(np.abs(stresses - sigma_exact)) / np.max(np.abs(sigma_exact))
        affine[f"n{n}"] = {"u_rel_err": float(u_err), "stress_rel_err": float(s_err)}

    # uniaxial tension strip [0,1]x[0,0.2], traction sigma_xx = 1e6 Pa
    sig = 1e6
    uni = {}
    for n in (2, 4, 8):
        nx, ny = n, max(1, n // 2)
        nodes, elems = q4_mesh(nx, ny, 1.0, 0.2)
        K = q4_stiffness(nodes, elems, E, nu)
        f = np.zeros(2 * len(nodes))
        dy = 0.2 / ny
        # consistent edge traction on right edge x=1: each segment gives dy/2*sig per endpoint
        for j in range(ny):
            i0 = j * (nx + 1) + nx
            i1 = (j + 1) * (nx + 1) + nx
            f[2 * i0] += 0.5 * dy * sig
            f[2 * i1] += 0.5 * dy * sig
        fixed = []
        vals = []
        for i, (x, y) in enumerate(nodes):
            if abs(x) < 1e-12:
                fixed.append(2 * i)
                vals.append(0.0)
                if abs(y) < 1e-12:
                    fixed.append(2 * i + 1)
                    vals.append(0.0)
        u = solve_dirichlet(K, f, np.array(fixed), np.array(vals))
        tip = max(nodes[i][0] for i in range(len(nodes)) if abs(nodes[i][0] - 1.0) < 1e-12)
        # average ux on right edge
        ids = [i for i, (x, y) in enumerate(nodes) if abs(x - 1.0) < 1e-12]
        ux_tip = float(np.mean([u[2 * i] for i in ids]))
        exact = sig * 1.0 / E
        uni[f"n{n}"] = {"tip_ux": ux_tip, "exact": exact,
                        "rel_err": abs(ux_tip - exact) / exact}

    # small rigid rotation field on boundary-constrained patch.
    # Linear elasticity represents infinitesimal rotations exactly: u = theta * W x,
    # W = [[0,-1],[1,0]] (a finite-angle rotation contains O(theta^2) strain terms
    # that linear elements cannot reproduce and is not an objectivity test here).
    th = 0.3
    W = np.array([[0.0, -1.0], [1.0, 0.0]])
    nodes, elems = q4_mesh(4, 4)
    K = q4_stiffness(nodes, elems, E, nu)
    n = 4
    bnode = [i for i, (x, y) in enumerate(nodes)
             if i < n + 1 or i >= n * (n + 1) or i % (n + 1) in (0, n)]
    fixed, vals = [], []
    for i in bnode:
        p = nodes[i]
        up = th * (W @ p)
        fixed += [2 * i, 2 * i + 1]
        vals += [up[0], up[1]]
    u = solve_dirichlet(K, np.zeros(2 * len(nodes)), np.array(fixed), np.array(vals))
    energy = 0.5 * u @ K @ u
    vol_area = 1.0
    rigid_ratio = abs(energy) / (E * vol_area * 1e-4)
    return {"affine": affine, "uniaxial": uni,
            "rigid_rotation_energy_ratio": float(rigid_ratio)}


# ---------------- F02: compressible Neo-Hookean + anisotropic fiber ----------------

def nh_energy(F, mu, lam):
    F = np.asarray(F, dtype=float)
    C = F.T @ F
    J = np.linalg.det(F)
    return 0.5 * mu * (np.trace(C) - 3.0) - mu * math.log(J) + 0.5 * lam * math.log(J) ** 2


def fiber_energy(F, a0, k1, k2):
    F = np.asarray(F, dtype=float)
    a0 = np.asarray(a0, dtype=float)
    I4 = float(a0 @ (F.T @ F) @ a0)
    return (k1 / (2.0 * k2)) * (math.exp(k2 * (I4 - 1.0) ** 2) - 1.0)


def nh_pk1(F, mu, lam):
    F = np.asarray(F, dtype=float)
    J = np.linalg.det(F)
    FinvT = np.linalg.inv(F).T
    return mu * (F - FinvT) + lam * math.log(J) * FinvT


def fiber_pk1(F, a0, k1, k2):
    F = np.asarray(F, dtype=float)
    a0 = np.asarray(a0, dtype=float)
    C = F.T @ F
    I4 = float(a0 @ C @ a0)
    dWdI = k1 * (I4 - 1.0) * math.exp(k2 * (I4 - 1.0) ** 2)
    fa = F @ a0
    return 2.0 * dWdI * np.outer(fa, a0)


def fd_pk1(F, energy_fn, h=1e-7):
    P = np.zeros((3, 3))
    for i in range(3):
        for j in range(3):
            step = h * max(1.0, abs(F[i, j]))
            Fp = F.copy(); Fp[i, j] += step
            Fm = F.copy(); Fm[i, j] -= step
            P[i, j] = (energy_fn(Fp) - energy_fn(Fm)) / (2.0 * step)
    return P


def random_rotation(rng):
    # random unit quaternion -> rotation matrix
    q = np.array([rng.uniform(-1, 1) for _ in range(4)])
    q = q / np.linalg.norm(q)
    w, x, y, z = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def run_f02():
    mu, lam = 1e6, 1e6
    rng = Lcg(20261224)
    mats = []
    for _ in range(3):
        while True:
            F = np.eye(3) + np.array([[rng.uniform(-0.2, 0.2) for _ in range(3)] for _ in range(3)])
            J = np.linalg.det(F)
            if 0.8 <= J <= 1.3:
                mats.append(F)
                break
    a0 = np.array([1.0, 0.0, 0.0])
    k1, k2 = 0.2 * mu, 4.0
    fd_nh, fd_fib, obj = [], [], []
    for F in mats:
        Pn = nh_pk1(F, mu, lam)
        Pfd = fd_pk1(F, lambda X: nh_energy(X, mu, lam))
        fd_nh.append(float(np.max(np.abs(Pn - Pfd)) / max(np.max(np.abs(Pn)), 1e-30)))
        Ef = lambda X: nh_energy(X, mu, lam) + fiber_energy(X, a0, k1, k2)
        Pf = nh_pk1(F, mu, lam) + fiber_pk1(F, a0, k1, k2)
        Pffd = fd_pk1(F, Ef)
        fd_fib.append(float(np.max(np.abs(Pf - Pffd)) / max(np.max(np.abs(Pf)), 1e-30)))
        Q = random_rotation(rng)
        e0 = nh_energy(F, mu, lam)
        e1 = nh_energy(F @ Q, mu, lam)
        obj.append(abs(e1 - e0) / max(abs(e0), 1.0))

    # incompressible uniaxial limit
    lam_param = 1e4 * mu
    lz = 1.10
    # solve lateral stretch l (l1=l2=l) with P_xx = mu(l - 1/l) + lam_param*ln(l^2 lz)/l = 0
    lo, hi = 0.9, 1.05
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        J = mid * mid * lz
        pxx = mu * (mid - 1.0 / mid) + lam_param * math.log(J) / mid
        if pxx > 0.0:
            hi = mid
        else:
            lo = mid
    l = 0.5 * (lo + hi)
    J = l * l * lz
    pzz = mu * (lz - 1.0 / lz) + lam_param * math.log(J) / lz
    l_exact = lz ** -0.5
    sig_exact = mu * (lz - lz ** -2)
    J_iso1 = np.diag([1.1, 1.1, 1.0 / (1.1 * 1.1)])
    iso_energy_pair = nh_energy(J_iso1, mu, 1e4 * mu), nh_energy(J_iso1, mu, 1e6 * mu)
    # anisotropy control
    F_along = np.diag([1.05, 1.0 / math.sqrt(1.05), 1.0 / math.sqrt(1.05)])
    F_trans = np.diag([1.0, 1.05, 1.0 / 1.05])
    d_fib_along = fiber_energy(F_along, a0, k1, k2)
    d_fib_trans = fiber_energy(F_trans, a0, k1, k2)
    return {
        "fd_P_NH_rel": fd_nh, "fd_P_fiber_rel": fd_fib,
        "objectivity_rel": obj,
        "incompressible": {
            "lambda_lat": l, "lambda_lat_exact": l_exact,
            "lambda_lat_rel_err": abs(l - l_exact) / l_exact,
            "P_zz": pzz, "P_zz_exact": sig_exact,
            "stress_rel_err": abs(pzz - sig_exact) / abs(sig_exact),
            "J": J, "J_minus_1": abs(J - 1.0),
        },
        "isochoric_energy_diff_over_mu": abs(iso_energy_pair[0] - iso_energy_pair[1]) / mu,
        "fiber_energy_along": d_fib_along, "fiber_energy_transverse": d_fib_trans,
        "anisotropy_delta": d_fib_along - d_fib_trans,
    }
