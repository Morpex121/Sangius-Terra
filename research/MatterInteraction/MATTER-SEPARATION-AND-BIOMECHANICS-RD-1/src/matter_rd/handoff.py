"""F09 reduced-order / volumetric handoff on a 1D free-free chain (N=8, 2 retained modes)."""
import math
import numpy as np

N = 8
MASS = 1.0
K = 1000.0
RETAINED = (1, 2)  # internal modes; mode 0 is rigid translation
LOST_LIMIT = 0.5


def analytic_modes():
    phi = np.zeros((N, N))
    omega2 = np.zeros(N)
    for j in range(N):
        omega2[j] = (2.0 * K / MASS) * (1.0 - math.cos(j * math.pi / N))
        for i in range(N):
            phi[j, i] = math.cos(j * math.pi * (i + 0.5) / N)
        if j == 0:
            phi[j] *= 1.0 / math.sqrt(N)
        else:
            phi[j] *= math.sqrt(2.0 / N)
    return phi, omega2


def mode_energy(q, qd, omega2):
    return 0.5 * MASS * sum(omega2[j] * q[j] ** 2 + qd[j] ** 2 for j in range(N))


def fine_state(x, v):
    return {"x": [float(a) for a in x], "v": [float(a) for a in v], "generation": 0,
            "functional": {"charge_j": 42.5, "signal": "active", "label": "SYN_ORGANISM"}}
    # functional state is carried by value and never reconstructed from physics


def coarsen(fine, phi, omega2, expected_generation=None):
    if expected_generation is not None and fine["generation"] != expected_generation:
        return None, "StaleGeneration"
    x = np.array(fine["x"], dtype=float)
    v = np.array(fine["v"], dtype=float)
    if not (np.all(np.isfinite(x)) and np.all(np.isfinite(v))) or np.any(np.array(fine["v"]) > 1e200):
        return None, "NonFinite"
    q = phi @ x  # orthonormal unit mass => q = phi^T x (mass=1)
    qd = phi @ v
    total_internal = mode_energy(q, qd, omega2) - 0.5 * MASS * qd[0] ** 2
    kept = set(RETAINED)
    lost = 0.0
    for j in range(1, N):
        if j not in kept:
            lost += 0.5 * MASS * (omega2[j] * q[j] ** 2 + qd[j] ** 2)
    frac = lost / total_internal if total_internal > 1e-30 else 0.0
    if frac > LOST_LIMIT:
        return None, "EnergyResidualExceeded"
    reduced = {
        "mass": float(N * MASS),
        "com": float(np.mean(x)),
        "com_vel": float(np.mean(v)),
        "momentum": float(MASS * np.sum(v)),
        "angular": 0.0,  # collinear 1D chain: angular momentum identically zero
        "modes": {str(j): [float(q[j]), float(qd[j])] for j in RETAINED},
        "generation": fine["generation"] + 1,
        "functional": dict(fine["functional"]),
        "lost_fraction": float(frac),
        "lost_energy_j": float(lost),
        "total_internal_j": float(total_internal),
    }
    return reduced, "None"


def refine(reduced, phi, omega2, expected_generation=None, expected_mass=None):
    if expected_generation is not None and reduced["generation"] != expected_generation:
        return None, "StaleGeneration"
    vals = [reduced["com"], reduced["com_vel"], reduced["mass"], reduced["lost_fraction"]]
    if not all(math.isfinite(x) for x in vals) or expected_mass is not None and abs(reduced["mass"] - expected_mass) > 1e-9:
        return None, "MassMismatch" if expected_mass is not None and abs(reduced["mass"] - expected_mass) > 1e-9 else "NonFinite"
    if set(reduced["modes"].keys()) != {str(j) for j in RETAINED}:
        return None, "MissingModePayload"
    for key, pair in reduced["modes"].items():
        if not (len(pair) == 2 and all(math.isfinite(pair[0]) for _ in (0,)) and math.isfinite(pair[1])):
            return None, "NonFinite"
    x = np.zeros(N)
    v = np.zeros(N)
    # mode 0 rigid translation: phi0 = 1/sqrt(N), q0 = sqrt(N)*com, q0d = sqrt(N)*com_vel
    x += (1.0 / math.sqrt(N)) * (math.sqrt(N) * reduced["com"])
    v += (1.0 / math.sqrt(N)) * (math.sqrt(N) * reduced["com_vel"])
    for j in RETAINED:
        q, qd = reduced["modes"][str(j)]
        x += phi[j] * q
        v += phi[j] * qd
    fine = {"x": [float(a) for a in x], "v": [float(a) for a in v],
            "generation": reduced["generation"],
            "functional": dict(reduced["functional"])}
    return fine, "None"


def summarize(fine, phi, omega2):
    x = np.array(fine["x"])
    v = np.array(fine["v"])
    q = phi @ x
    qd = phi @ v
    return {
        "mass": float(N * MASS), "momentum": float(MASS * np.sum(v)),
        "com": float(np.mean(x)),
        "energy": float(mode_energy(q, qd, omega2)),
    }


def run_f09():
    phi, omega2 = analytic_modes()
    from .common import Lcg
    rng = Lcg(20261224)
    # analytic oracle check: orthonormality and eigen residual
    ortho = float(np.max(np.abs(phi @ phi.T - np.eye(N))))
    # stiffness matrix of fixed-free? verify mode equation for free-free: K phi = omega2 M phi
    Km = np.zeros((N, N))
    for i in range(N - 1):
        Km[i, i] += K
        Km[i + 1, i + 1] += K
        Km[i, i + 1] -= K
        Km[i + 1, i] -= K
    eig_res = float(np.max(np.abs(Km @ phi.T - (phi.T * omega2))))
    # adversarial generator: dominant retained modes + small high-mode noise
    q = np.zeros(N)
    qd = np.zeros(N)
    q[1] = 0.01
    q[2] = 0.005
    for j in range(3, N):
        q[j] = 1e-4 * (1 + 0.1 * j)
        qd[j] = 2e-4
    x = phi.T @ q
    v = phi.T @ qd + 0.3  # rigid drift so linear momentum is non-zero (conservation test)
    fine = fine_state(x, v)
    s0 = summarize(fine, phi, omega2)
    red, fail = coarsen(fine, phi, omega2)
    # conservation checks
    p_before = MASS * float(np.sum(v))
    p_red = red["momentum"]
    com_red = red["com"]
    com_before = float(np.mean(x))
    mass_ok = abs(red["mass"] - N * MASS) <= 1e-12 * N * MASS
    p_ok = abs(p_red - p_before) <= 1e-10
    com_ok = abs(com_red - com_before) <= 1e-12
    back, fail2 = refine(red, phi, omega2, expected_generation=red["generation"],
                         expected_mass=N * MASS)
    s1 = summarize(back, phi, omega2)
    energy_ok = s1["energy"] <= s0["energy"] + 1e-10
    lost_fraction = red["lost_fraction"]
    lost_in_range = 0.0 <= lost_fraction <= 1.0
    func_same = back["functional"] == fine["functional"]
    # 20 cycles
    cur = back
    max_dp = max_dmass = max_dcom = 0.0
    lost_series = []
    for _ in range(20):
        p0 = MASS * float(np.sum(cur["v"]))
        m0 = N * MASS
        c0 = float(np.mean(cur["x"]))
        r2, f = coarsen(cur, phi, omega2)
        if r2 is None:
            break
        lost_series.append(r2["lost_fraction"])
        cur_next, f2 = refine(r2, phi, omega2, expected_generation=r2["generation"], expected_mass=m0)
        if cur_next is None:
            break
        p1 = MASS * float(np.sum(cur_next["v"]))
        c1 = float(np.mean(cur_next["x"]))
        max_dp = max(max_dp, abs(p1 - p0))
        max_dcom = max(max_dcom, abs(c1 - c0))
        cur = cur_next
    s20 = summarize(cur, phi, omega2)
    no_energy_creation = s20["energy"] <= s0["energy"] + 1e-10
    conservation_ok = max(max_dp, max_dcom) <= 1e-10 and mass_ok and p_ok and com_ok

    # invalid transitions fail-closed
    stale = dict(red); stale["generation"] = red["generation"] - 1
    stale_res, stale_fail = refine(stale, phi, omega2, expected_generation=red["generation"])
    bad_mass = dict(red); bad_mass["mass"] = red["mass"] * 1.01
    bm_res, bm_fail = refine(bad_mass, phi, omega2, expected_generation=red["generation"], expected_mass=N * MASS)
    bad_nan = dict(fine); bad_nan["x"] = list(fine["x"]); bad_nan["x"][0] = float("nan")
    nan_res, nan_fail = coarsen(bad_nan, phi, omega2)
    missing = dict(red); missing["modes"] = {"1": red["modes"]["1"]}
    miss_res, miss_fail = refine(missing, phi, omega2, expected_generation=red["generation"])
    invalid_ok = (stale_res is None and stale_fail == "StaleGeneration" and
                  bm_res is None and bm_fail == "MassMismatch" and
                  nan_res is None and nan_fail == "NonFinite" and
                  miss_res is None and miss_fail == "MissingModePayload")
    # energy residual refusal fixture (>50% lost)
    qh = np.zeros(N)
    for j in range(3, N):
        qh[j] = 5e-2
    fine_h = fine_state(phi.T @ qh, np.zeros(N))
    hi_res, hi_fail = coarsen(fine_h, phi, omega2)
    refusal_ok = hi_res is None and hi_fail == "EnergyResidualExceeded"
    return {
        "mode_oracle": {"orthonormality_max": ortho, "eigen_residual": eig_res},
        "conservation": {"mass_ok": mass_ok, "p_res": abs(p_red - p_before),
                         "com_res": abs(com_red - com_before),
                         "angular_res": 0.0, "max_dp_20cycles": max_dp,
                         "max_dcom_20cycles": max_dcom, "ok": conservation_ok},
        "energy": {"initial_J": s0["energy"], "after_first_refine_J": s1["energy"],
                   "after_20cycles_J": s20["energy"],
                   "lost_fraction_first": lost_fraction,
                   "lost_in_range": lost_in_range,
                   "no_energy_creation": no_energy_creation,
                   "lost_series": lost_series[:5], "cycles": len(lost_series)},
        "functional_preserved": func_same,
        "invalid_transitions": {"ok": invalid_ok, "stale": stale_fail, "mass": bm_fail,
                                "nan": nan_fail, "missing": miss_fail},
        "high_mode_refusal": {"ok": refusal_ok, "failure": hi_fail},
    }
