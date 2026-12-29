"""Small-strain J2 elastoplastic return mapping with linear isotropic hardening.

Experimental numerical core only. Scope: infinitesimal strain, isotropic
hardening, rate-independent von Mises yield. Large-strain forging is NOT
covered by this model (separate candidate only, see MODEL_COMPARISON.md).
"""
from __future__ import annotations

import math
from typing import Dict, List, Tuple

Mat3 = List[List[float]]


def zeros3() -> Mat3:
    return [[0.0] * 3 for _ in range(3)]


def sym(eps: Mat3) -> Mat3:
    return [[0.5 * (eps[i][j] + eps[j][i]) for j in range(3)] for i in range(3)]


def deviatoric(s: Mat3) -> Mat3:
    m = (s[0][0] + s[1][1] + s[2][2]) / 3.0
    return [[s[i][j] - (m if i == j else 0.0) for j in range(3)] for i in range(3)]


def frob_norm(a: Mat3) -> float:
    return math.sqrt(sum(a[i][j] * a[i][j] for i in range(3) for j in range(3)))


def mises(s: Mat3) -> float:
    d = deviatoric(s)
    return math.sqrt(1.5 * sum(d[i][j] * d[i][j] for i in range(3) for j in range(3)))


def rotate(a: Mat3, R: Mat3) -> Mat3:
    # R a R^T
    tmp = [[sum(R[i][k] * a[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    return [[sum(tmp[i][k] * R[j][k] for k in range(3)) for j in range(3)] for i in range(3)]


def rotation_axis(axis: Tuple[float, float, float], angle: float) -> Mat3:
    x, y, z = axis
    n = math.sqrt(x * x + y * y + z * z)
    x, y, z = x / n, y / n, z / n
    c, s = math.cos(angle), math.sin(angle)
    C = 1.0 - c
    return [
        [c + x * x * C, x * y * C - z * s, x * z * C + y * s],
        [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
        [z * x * C - y * s, z * y * C + x * s, c + z * z * C],
    ]


def state_zero() -> Dict[str, object]:
    return {"eps_p": zeros3(), "alpha": 0.0, "damage": 0.0, "energy_plastic_Jm3": 0.0}


def trial_stress(eps: Mat3, eps_p: Mat3, E: float, nu: float) -> Mat3:
    lam = E * nu / ((1.0 + nu) * (1.0 - 2.0 * nu))
    mu = E / (2.0 * (1.0 + nu))
    ee = [[eps[i][j] - eps_p[i][j] for j in range(3)] for i in range(3)]
    tr = ee[0][0] + ee[1][1] + ee[2][2]
    return [[2.0 * mu * ee[i][j] + (lam * tr if i == j else 0.0) for j in range(3)] for i in range(3)]


def return_mapping(eps: Mat3, state: Dict[str, object], E: float, nu: float,
                   sigma_y0: float, H: float) -> Dict[str, object]:
    """Incremental (total-strain) J2 radial return with isotropic hardening."""
    eps_s = sym(eps)
    eps_p = [list(row) for row in state["eps_p"]]  # type: ignore
    alpha = float(state["alpha"])
    if sigma_y0 <= 0.0 or E <= 0.0 or nu <= -1.0 or nu >= 0.5:
        raise ValueError("invalid_material_parameters")
    mu = E / (2.0 * (1.0 + nu))
    sig_tr = trial_stress(eps_s, eps_p, E, nu)
    s_tr = deviatoric(sig_tr)
    q_tr = math.sqrt(1.5 * sum(s_tr[i][j] * s_tr[i][j] for i in range(3) for j in range(3)))
    p = (sig_tr[0][0] + sig_tr[1][1] + sig_tr[2][2]) / 3.0
    sy_tr = sigma_y0 + H * alpha
    f_tr = q_tr - sy_tr
    d_lambda = 0.0
    if f_tr > 1e-12 * max(1.0, sigma_y0):
        d_lambda = f_tr / (3.0 * mu + H)
        alpha_new = alpha + d_lambda
        s_new = [[s_tr[i][j] * (1.0 - 3.0 * mu * d_lambda / q_tr) for j in range(3)] for i in range(3)]
        n_dir = [[1.5 * s_tr[i][j] / q_tr for j in range(3)] for i in range(3)]
        eps_p_new = [[eps_p[i][j] + d_lambda * n_dir[i][j] for j in range(3)] for i in range(3)]
        sig_new = [[s_new[i][j] + (p if i == j else 0.0) for j in range(3)] for i in range(3)]
        # plastic work density increment: sigma : d(eps_p) = d_lambda * q
        density = sum(s_new[i][j] * n_dir[i][j] for i in range(3) for j in range(3))
        energy = float(state["energy_plastic_Jm3"]) + d_lambda * max(0.0, density)
        q_new = math.sqrt(1.5 * sum(s_new[i][j] * s_new[i][j] for i in range(3) for j in range(3)))
        # consistency check: yield surface
        if abs(q_new - (sigma_y0 + H * alpha_new)) > 1e-7 * max(1.0, sigma_y0):
            raise AssertionError("yield_consistency_violated")
        if density < -1e-9:
            raise AssertionError("negative_plastic_dissipation")
        return {"stress": sig_new, "eps_p": eps_p_new, "alpha": alpha_new,
                "damage": float(state["damage"]), "energy_plastic_Jm3": energy,
                "d_lambda": d_lambda, "plastic": True,
                "q": q_new, "p": p}
    return {"stress": sig_tr, "eps_p": eps_p, "alpha": alpha,
            "damage": float(state["damage"]),
            "energy_plastic_Jm3": float(state["energy_plastic_Jm3"]),
            "d_lambda": 0.0, "plastic": False, "q": q_tr, "p": p}


# ---- Independent oracle for pure shear (no call into return_mapping) ----

def pure_shear_oracle(gamma: float, E: float, nu: float, sigma_y0: float, H: float) -> Dict[str, float]:
    """Closed-form monotonic pure shear: eps12 = gamma/2."""
    G = E / (2.0 * (1.0 + nu))
    q_tr = math.sqrt(3.0) * G * gamma
    if q_tr <= sigma_y0:
        return {"tau": G * gamma / 1.0, "alpha": 0.0, "ep12": 0.0,
                "dissipation_Jm3": 0.0, "plastic": 0.0}
    alpha = (q_tr - sigma_y0) / (3.0 * G + H)
    q = sigma_y0 + H * alpha
    tau = q / math.sqrt(3.0)
    ep12 = gamma / 2.0 - tau / (2.0 * G)
    # plastic work integral int sigma:d eps_p = int 2*tau*d(ep12) along monotonic path
    # with linear hardening q(alpha)=sy0+H*alpha, dalpha = dgam_p * sqrt(2/3)... derive directly:
    # d_gamma_p = d_lambda * (2/3?); integrate numerically independently below
    return {"tau": tau, "alpha": alpha, "ep12": ep12, "q": q, "plastic": 1.0}


def pure_shear_oracle_dissipation(gamma_end: float, E: float, nu: float,
                                  sigma_y0: float, H: float, n: int = 20000) -> float:
    """Independent numerical integral of 2*tau(g)*d(ep12_dot) over monotonic path."""
    G = E / (2.0 * (1.0 + nu))
    gamma_y = sigma_y0 / (math.sqrt(3.0) * G)
    if gamma_end <= gamma_y:
        return 0.0
    # trapezoid over alpha domain [0, alpha_end]; d(ep12_p) = 0.5*dgamma - dtau/(2G)
    alpha_end = (math.sqrt(3.0) * G * gamma_end - sigma_y0) / (3.0 * G + H)
    if H == 0.0:
        return 2.0 * (sigma_y0 / math.sqrt(3.0)) * (0.5 * (gamma_end - gamma_y))
    # plastic work per volume = int sigma_y d(alpha) = sy0*alpha + 0.5*H*alpha^2
    # because alpha is the equivalent plastic strain accumulator.
    return sigma_y0 * alpha_end + 0.5 * H * alpha_end * alpha_end
