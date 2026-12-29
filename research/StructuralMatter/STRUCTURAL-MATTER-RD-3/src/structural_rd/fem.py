"""Candidate A: linear tetrahedral FEM (3D), J2 small-strain plasticity, 2D truss,
thermoelasticity and 1D transient heat conduction. SI units.

Not production code. Limitations are recorded in REPORT.md / METHOD-COMPARISON.md:
small strains, isotropic elasticity, no contact, no continuum crack propagation.
"""
from __future__ import annotations

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spla


# ---------------------------------------------------------------------------
# Mesh
# ---------------------------------------------------------------------------

def box_mesh(Lx: float, Ly: float, Lz: float, nx: int, ny: int, nz: int):
    """Structured box mesh, Kuhn 6-tet split per cube (face conforming)."""
    xs = np.linspace(0.0, Lx, nx + 1)
    ys = np.linspace(0.0, Ly, ny + 1)
    zs = np.linspace(0.0, Lz, nz + 1)
    X, Y, Z = np.meshgrid(xs, ys, zs, indexing="ij")
    nodes = np.column_stack([X.ravel(), Y.ravel(), Z.ravel()])

    def nid(i, j, k):
        return (i * (ny + 1) + j) * (nz + 1) + k

    tets = []
    local = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0),
                      (0, 0, 1), (1, 0, 1), (0, 1, 1), (1, 1, 1)])
    kuhn = [(0, 1, 3, 7), (0, 1, 5, 7), (0, 2, 3, 7),
            (0, 2, 6, 7), (0, 4, 5, 7), (0, 4, 6, 7)]
    for i in range(nx):
        for j in range(ny):
            for k in range(nz):
                ids = [nid(i + a, j + b, k + c) for (a, b, c) in local]
                for t in kuhn:
                    tets.append([ids[t[0]], ids[t[1]], ids[t[2]], ids[t[3]]])
    tets = np.asarray(tets, dtype=np.int64)
    # enforce positive signed volume (swap last two if needed)
    p = nodes[tets]
    vol = np.einsum("ij,ij->i", np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]),
                    p[:, 3] - p[:, 0]) / 6.0
    neg = vol < 0
    if np.any(neg):
        tets[neg, 2], tets[neg, 3] = tets[neg, 3].copy(), tets[neg, 2].copy()
    return nodes, tets


# ---------------------------------------------------------------------------
# Linear elasticity element
# ---------------------------------------------------------------------------

def elasticity_matrix(E: float, nu: float) -> np.ndarray:
    lam = E * nu / ((1.0 + nu) * (1.0 - 2.0 * nu))
    mu = E / (2.0 * (1.0 + nu))
    D = np.zeros((6, 6))
    D[:3, :3] = lam
    D[0, 0] = D[1, 1] = D[2, 2] = lam + 2.0 * mu
    D[3, 3] = D[4, 4] = D[5, 5] = mu
    return D


def tet_B(p: np.ndarray) -> tuple[np.ndarray, float]:
    """p: (4,3) node coords. Returns B (6,12) engineering strain and volume."""
    T = np.column_stack([p[1] - p[0], p[2] - p[0], p[3] - p[0]])  # 3x3
    det = np.linalg.det(T)
    vol = abs(det) / 6.0
    invT = np.linalg.inv(T)
    dN_xi = np.array([[-1.0, -1.0, -1.0],
                      [1.0, 0.0, 0.0],
                      [0.0, 1.0, 0.0],
                      [0.0, 0.0, 1.0]])  # (4,3)
    dN = dN_xi @ invT  # (4,3) gradients of shape functions
    B = np.zeros((6, 12))
    for a in range(4):
        x, y, z = dN[a]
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
    return B, vol


def assemble_stiffness(nodes: np.ndarray, tets: np.ndarray, E: float, nu: float):
    D = elasticity_matrix(E, nu)
    ndof = nodes.size
    rows, cols, vals = [], [], []
    grad_ref = np.array([[-1.0, -1.0, -1.0], [1.0, 0.0, 0.0],
                         [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]])
    for t in tets:
        p = nodes[t]
        T = np.column_stack([p[1] - p[0], p[2] - p[0], p[3] - p[0]])
        det = np.linalg.det(T)
        if abs(det) < 1e-30:
            raise ValueError("degenerate tet")
        vol = abs(det) / 6.0
        dN = grad_ref @ np.linalg.inv(T)
        B = np.zeros((6, 12))
        for a in range(4):
            x, y, z = dN[a]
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
        Ke = vol * (B.T @ D @ B)
        dofs = np.concatenate([[3 * n, 3 * n + 1, 3 * n + 2] for n in t])
        ii, jj = np.meshgrid(dofs, dofs, indexing="ij")
        rows.append(ii.ravel())
        cols.append(jj.ravel())
        vals.append(Ke.ravel())
    K = sp.coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))),
                      shape=(ndof, ndof)).tocsr()
    return K, D


def traction_loads(nodes: np.ndarray, tets: np.ndarray, plane_axis: int,
                   plane_value: float, traction: np.ndarray, tol: float = 1e-9):
    """Consistent nodal loads for constant traction on boundary faces lying in
    coordinate plane x[plane_axis] == plane_value. Linear triangles: area/3."""
    ndof = nodes.size
    f = np.zeros(ndof)
    faces = [(0, 1, 2), (0, 1, 3), (0, 2, 3), (1, 2, 3)]
    for t in tets:
        p = nodes[t]
        for fa in faces:
            q = p[list(fa)]
            on = np.all(np.abs(q[:, plane_axis] - plane_value) < tol)
            if on:
                area = 0.5 * np.linalg.norm(np.cross(q[1] - q[0], q[2] - q[0]))
                for k in fa:
                    nn = t[k]
                    f[3 * nn:3 * nn + 3] += traction * area / 3.0
    return f


def solve_dirichlet(K: sp.csr_matrix, f: np.ndarray, fixed_dofs, fixed_vals=None):
    """Elimination-style Dirichlet solve. Returns u, reaction R = K u - f."""
    n = K.shape[0]
    fixed = np.asarray(sorted(set(int(d) for d in fixed_dofs)), dtype=np.int64)
    free_mask = np.ones(n, dtype=bool)
    free_mask[fixed] = False
    free = np.nonzero(free_mask)[0]
    u = np.zeros(n)
    if fixed_vals is not None:
        u[fixed] = fixed_vals
    Kff = K[free][:, free]
    rhs = f[free] - K[free][:, fixed] @ u[fixed]
    if len(free):
        u[free] = spla.spsolve(Kff.tocsc(), rhs)
    R = K @ u - f
    return u, R


def element_stress(nodes: np.ndarray, tets: np.ndarray, u: np.ndarray, D: np.ndarray,
                   thermal_strain: np.ndarray | None = None):
    """Returns stress (ntets,6) and strain (ntets,6) engineering Voigt."""
    out_s = np.zeros((len(tets), 6))
    out_e = np.zeros((len(tets), 6))
    for k, t in enumerate(tets):
        p = nodes[t]
        B, _ = tet_B(p)
        ue = u.reshape(-1, 3)[t].ravel()
        eps = B @ ue
        e_th = np.zeros(6) if thermal_strain is None else (
            thermal_strain[k] if thermal_strain.ndim == 2 else thermal_strain)
        out_e[k] = eps
        out_s[k] = D @ (eps - e_th)
    return out_s, out_e


# ---------------------------------------------------------------------------
# Thermoelasticity
# ---------------------------------------------------------------------------

def thermal_strain_vector(alpha: float, dT: float) -> np.ndarray:
    return np.array([alpha * dT, alpha * dT, alpha * dT, 0.0, 0.0, 0.0])


def solve_thermoelastic(nodes, tets, E, nu, alpha, el_dT, fixed_dofs, f_ext=None):
    """el_dT: scalar or array (ntets,) temperature change per element."""
    K, D = assemble_stiffness(nodes, tets, E, nu)
    n = nodes.size
    if f_ext is None:
        f_ext = np.zeros(n)
    if np.isscalar(el_dT):
        el_dT = np.full(len(tets), float(el_dT))
    f_th = np.zeros(n)
    strain_th = np.zeros((len(tets), 6))
    for k, t in enumerate(tets):
        p = nodes[t]
        B, vol = tet_B(p)
        e_th = thermal_strain_vector(alpha, float(el_dT[k]))
        strain_th[k] = e_th
        fe = vol * (B.T @ (D @ e_th))
        dofs = np.concatenate([[3 * nn, 3 * nn + 1, 3 * nn + 2] for nn in t])
        f_th[dofs] += fe
    rhs = f_ext + f_th
    u, R = solve_dirichlet(K, rhs, fixed_dofs)
    stress, strain = element_stress(nodes, tets, u, D, thermal_strain=strain_th)
    return {"u": u, "reactions": R, "stress": stress, "strain": strain,
            "f_total": rhs, "K": K, "D": D}


# ---------------------------------------------------------------------------
# J2 small-strain plasticity with isotropic hardening (element-constant state)
# ---------------------------------------------------------------------------

def _tensor_from_voigt(e: np.ndarray, shear_engineering: bool = True) -> np.ndarray:
    out = np.array([[e[0], e[3] / (2.0 if shear_engineering else 1.0), e[5] / (2.0 if shear_engineering else 1.0)],
                    [e[3] / (2.0 if shear_engineering else 1.0), e[1], e[4] / (2.0 if shear_engineering else 1.0)],
                    [e[5] / (2.0 if shear_engineering else 1.0), e[4] / (2.0 if shear_engineering else 1.0), e[2]]])
    return out


def j2_return_mapping(D: np.ndarray, E: float, nu: float, sy: float, H: float,
                      eps_total: np.ndarray, state_prev: dict) -> tuple[np.ndarray, dict]:
    """3D J2 radial return for total strain (Voigt engineering shear)."""
    mu = E / (2.0 * (1.0 + nu))
    ep_prev = state_prev["ep"]  # tensor (3,3)
    alpha_prev = state_prev["alpha"]
    eps_t = _tensor_from_voigt(eps_total, shear_engineering=True)
    ee_trial = eps_t - ep_prev
    e_trial = _tensor_from_voigt(ee_trial.reshape(-1), shear_engineering=False) if False else None
    # Build trial stress directly from tensor trial strain.
    tr = np.trace(ee_trial)
    sig_trial = 2.0 * mu * ee_trial + (D[0, 0] - 2.0 * mu) * tr * np.eye(3)
    p_mean = np.trace(sig_trial) / 3.0
    s = sig_trial - p_mean * np.eye(3)
    s_norm = np.sqrt(np.sum(s * s))
    q_trial = np.sqrt(1.5) * s_norm
    f = q_trial - (sy + H * alpha_prev)
    if f <= 0.0:
        ep_new = ep_prev.copy()
        alpha_new = alpha_prev
        sig = sig_trial
    else:
        dgam = f / (3.0 * mu + H)
        fac = max(0.0, 1.0 - 3.0 * mu * dgam / max(q_trial, 1e-30))
        s_new = s * fac
        sig = s_new + p_mean * np.eye(3)
        q_new = np.sqrt(1.5) * max(np.sqrt(np.sum(s_new * s_new)), 1e-30)
        n_dev = s_new / q_new  # (3/2) s/q * dgam gives equivalent plastic increment dgam
        ep_new = ep_prev + 1.5 * dgam * n_dev
        alpha_new = alpha_prev + dgam
    out = np.array([sig[0, 0], sig[1, 1], sig[2, 2], sig[0, 1], sig[1, 2], sig[0, 2]])
    return out, {"ep": ep_new, "alpha": alpha_new}


def plastic_uniaxial_analytic(E, sy, H, eps_total):
    """Analytic monotonic uniaxial tension with linear isotropic hardening."""
    if E * eps_total <= sy:
        return E * eps_total, 0.0
    # sigma = E*(eps - p), p = (sigma - sy)/H
    sig = (E * eps_total + E * sy / H) / (1.0 + E / H)
    p = (sig - sy) / H
    return sig, p


def _numeric_tangent(D, E, nu, sy, H, eps, state_prev, h):
    Dn = np.zeros((6, 6))
    for c in range(6):
        ep2 = eps.copy()
        ep2[c] += h
        s2, _ = j2_return_mapping(D, E, nu, sy, H, ep2, state_prev)
        em2 = eps.copy()
        em2[c] -= h
        s1, _ = j2_return_mapping(D, E, nu, sy, H, em2, state_prev)
        Dn[:, c] = (s2 - s1) / (2.0 * h)
    return Dn


def solve_j2_uniaxial(E=210e9, nu=0.3, sy=250e6, H=20e9, eps_peak=0.0032,
                      n_load_steps=8):
    """Quasi-static displacement-controlled J2 bar (uniform strain mesh).

    Mesh 1 cube split into 6 tets is sufficient; we use 2x1x1 = 12 tets for a
    non-trivial assembly. Newton iteration with numeric element tangent.
    Returns dict with measured stress_peak, plastic eq strain, residual strain.
    """
    import scipy.sparse as sp_
    Lx, Ly, Lz = 1.0, 0.25, 0.25
    nodes, tets = box_mesh(Lx, Ly, Lz, 2, 1, 1)
    ntets = len(tets)
    D = elasticity_matrix(E, nu)
    ndof = nodes.size
    left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
    right = np.where(np.isclose(nodes[:, 0], Lx))[0]
    # Constrain ux on both faces (Dirichlet handled via elimination), plus
    # minimal rigid y,z constraints at left face nodes.
    fixed_ux = sorted(set([3 * int(n) for n in np.concatenate([left, right])]))
    # minimal rigid-mode constraints compatible with free lateral contraction:
    # origin (y=z=0) is stationary in y,z; a node at z=0 kills rotation about x.
    cand = left[np.isclose(nodes[left, 2], 0.0)]
    n_y = int(cand[np.argmax(nodes[cand, 1])]) if len(cand) else int(left[0])
    n0 = int(left[0])
    extra = [3 * n0 + 1, 3 * n0 + 2, 3 * n_y + 2]
    fixed = sorted(set(fixed_ux + extra))

    def assemble(u, state):
        fint = np.zeros(ndof)
        rows, cols, vals = [], [], []
        new_state = {}
        stresses = np.zeros((ntets, 6))
        for e, t in enumerate(tets):
            p = nodes[t]
            B, vol = tet_B(p)
            dofs = np.concatenate([[3 * int(nn), 3 * int(nn) + 1, 3 * int(nn) + 2] for nn in t])
            ue = u[dofs]
            eps = B @ ue
            sig, st = j2_return_mapping(D, E, nu, sy, H, eps, state[e])
            new_state[e] = st
            stresses[e] = sig
            fint[dofs] += vol * (B.T @ sig)
            Dn = _numeric_tangent(D, E, nu, sy, H, eps, state[e], 1e-7 * max(np.max(np.abs(eps)), 1e-7))
            Ke = vol * (B.T @ Dn @ B)
            ii, jj = np.meshgrid(dofs, dofs, indexing="ij")
            rows.append(ii.ravel()); cols.append(jj.ravel()); vals.append(Ke.ravel())
        Kt = sp_.coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))),
                            shape=(ndof, ndof)).tocsr()
        return fint, Kt, new_state, stresses

    state = {e: {"ep": np.zeros((3, 3)), "alpha": 0.0} for e in range(ntets)}
    u = np.zeros(ndof)
    free = np.array([d for d in range(ndof) if d not in set(fixed)], dtype=np.int64)
    history = []
    iters_log = []
    for step_eps in np.linspace(0.0, eps_peak, n_load_steps + 1)[1:]:
        delta = step_eps * Lx
        for n in right:
            u[3 * int(n)] = delta
        converged = False
        # intermediate Newton trials must NOT mutate the committed history:
        # radial return is always evaluated from the previous step's state.
        for it in range(25):
            fint, Kt, new_state, stresses = assemble(u, state)
            res = -fint[free]
            if np.linalg.norm(res) <= 1e-9 * max(np.linalg.norm(fint), 1.0):
                converged = True
                break
            du = spla.spsolve(Kt[free][:, free].tocsc(), res)
            u[free] += du
        iters_log.append((it, converged))
        if not converged:
            fint, Kt, new_state, stresses = assemble(u, state)
        state = new_state
        # average axial stress from element stresses weighted by volume
        vols = np.array([tet_B(nodes[t])[1] for t in tets])
        avg_sxx = float(np.sum(stresses[:, 0] * vols) / np.sum(vols))
        history.append((step_eps, avg_sxx))

    # Unloading: find final prescribed delta so that average sigma_xx == 0.
    def unload_eval(d):
        uu = u.copy()
        for n in right:
            uu[3 * int(n)] = d
        st0 = {e: {"ep": state[e]["ep"].copy(), "alpha": state[e]["alpha"]} for e in state}
        st = st0
        for _ in range(30):
            fint, Kt, new_st, stresses = assemble(uu, st0)
            res = -fint[free]
            if np.linalg.norm(res) <= 1e-8 * max(np.linalg.norm(fint), 1.0):
                st = new_st
                break
            du = spla.spsolve(Kt[free][:, free].tocsc(), res)
            uu[free] += du
        vols = np.array([tet_B(nodes[t])[1] for t in tets])
        return float(np.sum(stresses[:, 0] * vols) / np.sum(vols)), uu, st, stresses

    lo, hi = eps_peak * Lx * 0.2, eps_peak * Lx
    for _ in range(50):
        mid = 0.5 * (lo + hi)
        s_mid, _, _, _ = unload_eval(mid)
        if s_mid > 0:
            hi = mid
        else:
            lo = mid
    delta_res = 0.5 * (lo + hi)
    s_res, u_res, st_res, stresses_res = unload_eval(delta_res)
    # plastic equivalent strain from element alpha
    alpha_avg = float(np.mean([s["alpha"] for s in st_res.values()]))
    eps_res = delta_res / Lx
    return {
        "history": history, "peak_stress": history[-1][1], "peak_strain": eps_peak,
        "residual_strain": eps_res, "residual_stress": s_res,
        "alpha_avg": alpha_avg, "n_tets": ntets,
        "residual_u_max": float(np.max(np.abs(u_res))),
        "iters_log": iters_log,
        "peak_uy_absmax": float(np.max(np.abs(u.reshape(-1, 3)[:, 1]))),
        "tets_volumes": vols.tolist() if False else None,
    }


# ---------------------------------------------------------------------------
# Timoshenko beam FE (C1b companion to 3D tet cantilever)
# ---------------------------------------------------------------------------

def timoshenko_cantilever(P: float, L: float, b: float, h: float, E: float, nu: float,
                          n_el: int, kappa: float = 5.0 / 6.0):
    """2-node Timoshenko beam, clamped at x=0, tip shear load P (downward)."""
    I = b * h ** 3 / 12.0
    A = b * h
    G = E / (2.0 * (1.0 + nu))
    Phi = 12.0 * E * I / (kappa * G * A * L * L) if False else None
    Le = L / n_el
    Phi = 12.0 * E * I / (kappa * G * A * Le * Le)
    kfac = E * I / ((1.0 + Phi) * Le ** 3)
    ke = kfac * np.array([
        [12.0, 6.0 * Le, -12.0, 6.0 * Le],
        [6.0 * Le, (4.0 + Phi) * Le * Le, -6.0 * Le, (2.0 - Phi) * Le * Le],
        [-12.0, -6.0 * Le, 12.0, -6.0 * Le],
        [6.0 * Le, (2.0 - Phi) * Le * Le, -6.0 * Le, (4.0 + Phi) * Le * Le],
    ])
    K = np.zeros((2 * (n_el + 1), 2 * (n_el + 1)))
    for e in range(n_el):
        dofs = [2 * e, 2 * e + 1, 2 * e + 2, 2 * e + 3]
        for a in range(4):
            for c in range(4):
                K[dofs[a], dofs[c]] += ke[a, c]
    F = np.zeros(2 * (n_el + 1))
    F[2 * n_el] = -P
    fixed = [0, 1]
    free = [d for d in range(len(F)) if d not in fixed]
    u = np.zeros(len(F))
    u[free] = np.linalg.solve(K[np.ix_(free, free)], F[free])
    tip = float(u[2 * n_el])
    eb = P * L ** 3 / (3.0 * E * I)
    timo = eb + P * L / (kappa * G * A)
    return {"tip": tip, "euler_bernoulli": eb, "timoshenko": timo,
            "n_el": n_el, "Phi": Phi}


# ---------------------------------------------------------------------------
# 2D truss (C3)
# ---------------------------------------------------------------------------

def truss_solve(nodes: np.ndarray, elements: list[dict], supports: dict,
                loads: dict, tol_singular: float = 1e-10):
    """2D pin-jointed truss. elements: {i,j,EA,A?}; supports: {node: 'pin'|'roller_y'};
    loads: {node: (Fx,Fy)}. Returns dict with u, reactions, member force/stress,
    stable flag, rank/cond diagnostics."""
    nodes = np.asarray(nodes, float)
    nn = len(nodes)
    ndof = 2 * nn
    K = np.zeros((ndof, ndof))
    for el in elements:
        i, j = el["i"], el["j"]
        d = nodes[j] - nodes[i]
        L = np.linalg.norm(d)
        c, s = d / L
        ea = el["EA"]  # N
        k = ea / L * np.array([[c * c, c * s], [c * s, s * s]])
        T = np.zeros((4, 4))
        T[:2, :2] = k; T[:2, 2:] = -k; T[2:, :2] = -k; T[2:, 2:] = k
        dofs = [2 * i, 2 * i + 1, 2 * j, 2 * j + 1]
        for a, da in enumerate(dofs):
            for b, db in enumerate(dofs):
                K[da, db] += T[a, b]
    F = np.zeros(ndof)
    for n, (fx, fy) in loads.items():
        F[2 * n] += fx
        F[2 * n + 1] += fy
    fixed = []
    for n, kind in supports.items():
        if kind == "pin":
            fixed += [2 * n, 2 * n + 1]
        elif kind == "roller_y":
            fixed += [2 * n + 1]
        elif kind == "roller_x":
            fixed += [2 * n]
    fixed = sorted(set(fixed))
    free = np.array([d for d in range(ndof) if d not in set(fixed)], dtype=int)
    Kff = K[np.ix_(free, free)]
    # stability diagnostics: rank/cond of free stiffness
    if len(free):
        evals = np.linalg.eigvalsh(Kff)
        emax = float(np.max(np.abs(evals)))
        emin = float(np.min(np.abs(evals)))
        cond = emax / max(emin, 1e-300)
        rank = int(np.sum(np.abs(evals) > tol_singular * max(emax, 1.0)))
        stable = (rank == len(free)) and (cond < 1e12)
    else:
        evals = np.array([1.0]); cond = 1.0; rank = 0; stable = True
    u = np.zeros(ndof)
    if stable and len(free):
        u[free] = np.linalg.solve(Kff, F[free])
    elif len(free):
        # least squares for diagnostics only
        u[free], *_ = np.linalg.lstsq(K[np.ix_(free, free)], F[free], rcond=None)
    R = K @ u - F
    reactions = {n: (float(R[2 * n]), float(R[2 * n + 1])) for n in supports}
    forces = []
    for el in elements:
        i, j = el["i"], el["j"]
        d = nodes[j] - nodes[i]
        L = np.linalg.norm(d)
        c, s = d / L
        axial = el["EA"] / L * ((u[2 * j] - u[2 * i]) * c + (u[2 * j + 1] - u[2 * i + 1]) * s)
        forces.append(float(axial))
    return {"u": u, "reactions": reactions, "member_forces": forces,
            "stable": bool(stable), "cond": float(cond), "rank": rank,
            "n_free": len(free), "K": K, "F": F}


def build_bridge():
    """Two-chord 8 m truss, 4 panels, cross-braced panels (redundant)."""
    xs = [0.0, 2.0, 4.0, 6.0, 8.0]
    nodes = []
    bottom = {}
    top = {}
    for k, x in enumerate(xs):
        bottom[k] = len(nodes); nodes.append((x, 0.0))
    for k, x in enumerate(xs):
        top[k] = len(nodes); nodes.append((x, 2.0))
    elements = []

    def add(i, j, tag, strength=None, area=0.005):
        elements.append({"i": i, "j": j, "tag": tag, "EA": 2.0e11 * area,
                         "area": area, "strength": strength})

    for k in range(4):
        add(bottom[k], bottom[k + 1], f"bot{k}", 1e12, 0.008)
        add(top[k], top[k + 1], f"top{k}", 1e12, 0.008)
    for k in range(5):
        add(bottom[k], top[k], f"vert{k}", 1e12, 0.004)
    for k in range(4):
        add(bottom[k], top[k + 1], f"diagA{k}", 1e12, 0.004)
        add(bottom[k + 1], top[k], f"diagB{k}", 1e12, 0.004)
    return nodes, elements, bottom, top

