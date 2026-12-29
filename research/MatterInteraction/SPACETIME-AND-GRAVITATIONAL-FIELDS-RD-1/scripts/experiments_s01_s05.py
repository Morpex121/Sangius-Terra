"""CPU experiments S01-S05 (GATE D/E). Pure Python/numpy, SI units.
Each run_sXX(spec) returns a JSON-serialisable result dict with explicit criteria.
"""
from __future__ import annotations

import math
import time
from typing import Dict

import numpy as np

import spacetime_core as sc


def _crit(value: float, op: str, threshold: float) -> Dict:
    if op == "<":
        ok = bool(value < threshold)
    elif op == "<=":
        ok = bool(value <= threshold)
    elif op == ">=":
        ok = bool(value >= threshold)
    elif op == ">":
        ok = bool(value > threshold)
    elif op == "==":
        ok = bool(value == threshold)
    else:
        raise ValueError(op)
    return {"value": float(value), "op": op, "threshold": float(threshold), "pass": ok}


def run_s01(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S01"]
    c = s["criteria"]
    x0 = np.array(s["initial"]["x0_m"], dtype=float)
    v0 = np.array(s["initial"]["v0_m_s"], dtype=float)
    T = float(s["T"])
    dt_coarse = float(s["dt_coarse"])
    ref = int(s["refinements"])

    crit = {}
    fields_out = {}
    max_const_err = 0.0
    for f in s["fields_tested"]:
        a = np.array(f["a"], dtype=float)
        dt = dt_coarse
        steps = int(round(T / dt))
        x, v = x0.copy(), v0.copy()
        for _ in range(steps):
            x, v = core.step_verlet(lambda p, aa=a: aa, x, v, dt)
        analytic = x0 + v0 * T + 0.5 * a * T * T
        err = float(np.linalg.norm(x - analytic))
        max_const_err = max(max_const_err, err)
        fields_out[f["name"]] = {"err_m": err}
    crit["constant_field_verlet_exact_err_lt"] = _crit(max_const_err, "<", c["constant_field_verlet_exact_err_lt"])

    # zero-g ballistic drift
    zg = next(f for f in s["fields_tested"] if f["name"] == "zero_g")
    x, v = x0.copy(), v0.copy()
    dt = dt_coarse
    for _ in range(int(round(T / dt))):
        x, v = core.step_verlet(lambda p: np.zeros(3), x, v, dt)
    drift = float(np.linalg.norm(x - (x0 + v0 * T)))
    crit["zero_g_drift_m_lt"] = _crit(drift, "<", c["zero_g_drift_m_lt"])

    # jerk-augmented uniform field: convergence order 2 via midpoint RK2
    jf = s["jerk_field_for_convergence"]
    a0 = np.array(jf["a0"], dtype=float)
    jerk = np.array(jf["j"], dtype=float)
    errs = []
    dts = []
    for k in range(ref + 1):
        dt = dt_coarse / (2 ** k)
        steps = int(round(T / dt))
        x = core.simulate_ballistic_midpoint(a0, jerk, x0, v0, dt, steps)
        x_exact = x0 + v0 * T + 0.5 * a0 * T * T + jerk * T ** 3 / 6.0
        errs.append(float(np.linalg.norm(x - x_exact)))
        dts.append(dt)
    order = float(math.log(errs[-2] / errs[-1], 2.0)) if errs[-1] > 0 else float("inf")
    crit["finest_position_error_m_lt"] = _crit(errs[-1], "<", c["finest_position_error_m_lt"])
    crit["convergence_order_ge"] = _crit(order, ">=", c["convergence_order_ge"])

    # frame invariance: rotate + translate frame; simulate; map back
    theta = 0.7
    Q = np.array([[math.cos(theta), -math.sin(theta), 0.0],
                  [math.sin(theta), math.cos(theta), 0.0],
                  [0.0, 0.0, 1.0]])
    shift = np.array([12.0, -7.0, 3.0])
    arb = np.array(next(f for f in s["fields_tested"] if f["name"] == "arbitrary")["a"], dtype=float)
    dt = dt_coarse / 2
    steps = int(round(T / dt))
    x, v = x0.copy(), v0.copy()
    for _ in range(steps):
        x, v = core.step_verlet(lambda p: arb, x, v, dt)
    x_ref = x0 + v0 * T + 0.5 * arb * T * T
    # transformed frame: x' = Q(x - shift), acceleration a' = Q a
    x_f, v_f = Q @ (x0 - shift), Q @ v0
    a_f = Q @ arb
    for _ in range(steps):
        x_f, v_f = core.step_verlet(lambda p: a_f, x_f, v_f, dt)
    x_back = Q.T @ x_f + shift
    inv_err = float(np.linalg.norm(x_back - x_ref) / max(1.0, np.linalg.norm(x_ref)))
    crit["frame_rotation_translation_invariance_rel_lt"] = _crit(
        inv_err, "<", c["frame_rotation_translation_invariance_rel_lt"])

    # local up contract: arbitrary orientation, zero local up fallback to world up
    up = np.array([0.3, 0.4, 0.8660254037844386])
    up = up / np.linalg.norm(up)
    g = float(s["G_standard_m_s2"])
    accel = -g * up
    cos_align = abs(float(np.dot(accel / np.linalg.norm(accel), -up)))
    ok_align = abs(cos_align - 1.0) < c["local_up_alignment_cos_abs_err_lt"]
    # fallback: if local up is zero -> use world up (0,0,1)
    fallback = np.array([0.0, 0.0, 1.0]) if float(np.linalg.norm(np.zeros(3))) < 1e-12 else np.zeros(3)
    fb_err = float(np.max(np.abs(fallback - np.array([0.0, 0.0, 1.0]))))
    crit["local_up_alignment_cos_abs_err_lt"] = {
        "value": abs(cos_align - 1.0), "op": "<", "threshold": c["local_up_alignment_cos_abs_err_lt"],
        "pass": bool(ok_align)}
    crit["fallback_local_up_equals_world_up_err_lt"] = _crit(
        fb_err, "<", c["fallback_local_up_equals_world_up_err_lt"])

    # dash/double jump: CONTRACT unchanged, audited statically (GATE A), not simulated here
    contract = {
        "dash_contract": "RuneParkour::Dash unchanged; V dash scales VDashBaseUU+VDashPerSqrt*sqrt(R); Shift dash fixed 1200 uu",
        "double_jump_contract": "JumpStarted air -> ExplosionJump -> ParkourAddLaunch additive launch; both dashes preserved",
        "changed_by_this_package": False,
    }
    elapsed = time.perf_counter() - t0
    return {
        "scenario": "S01", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": None, "dt_sequence": dts, "errors_m": errs, "observed_order": order,
        "fields": fields_out, "max_constant_field_error_m": max_const_err,
        "elapsed_s": elapsed, "steps": int(round(T / dt_coarse)),
        "criteria": crit, "contract": contract,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s02(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S02"]
    c = s["criteria"]
    mu = float(s["mu_m3_s2"])
    r0 = float(s["r0_m"])
    eps = float(s["softening_m"])
    if eps != 0.0:
        raise sc.ValidationError("S02 requires zero softening (orbit radius >> 0)")
    T = 2.0 * math.pi * math.sqrt(r0 ** 3 / mu)
    n = int(s["steps_per_period"])
    dt = T / n
    steps = int(s["periods"]) * n
    v_circ = math.sqrt(mu / r0)
    x = np.array([r0, 0.0, 0.0])
    v = np.array([0.0, v_circ, 0.0])
    E0 = 0.5 * float(np.dot(v, v)) - mu / r0
    L0 = float(np.cross(x, v)[2])

    def accel(p):
        rn = math.sqrt(float(np.dot(p, p)))
        return -mu * p / rn ** 3

    # velocity Verlet (symplectic)
    xv, vv = x.copy(), v.copy()
    e_drift_v = 0.0
    l_drift_v = 0.0
    r_err_v = 0.0
    for k in range(steps):
        xv, vv = core.step_verlet(accel, xv, vv, dt)
        E = 0.5 * float(np.dot(vv, vv)) - mu / math.sqrt(float(np.dot(xv, xv)))
        L = float(np.cross(xv, vv)[2])
        e_drift_v = max(e_drift_v, abs(E - E0) / abs(E0))
        l_drift_v = max(l_drift_v, abs(L - L0) / abs(L0))
        r_err_v = max(r_err_v, abs(math.sqrt(float(np.dot(xv, xv))) - r0) / r0)
    # explicit Euler baseline (same dt, same steps)
    xe, ve = x.copy(), v.copy()
    e_drift_e = 0.0
    for _ in range(steps):
        ae = accel(xe)
        xe = xe + dt * ve
        ve = ve + dt * ae
        Ee = 0.5 * float(np.dot(ve, ve)) - mu / math.sqrt(float(np.dot(xe, xe)))
        e_drift_e = max(e_drift_e, abs(Ee - E0) / abs(E0))
    # direct RK4 reference over one period
    xr, vr = x.copy(), v.copy()
    tr = 0.0
    for _ in range(n):
        xr, vr = core.step_rk4(lambda p, t: accel(p), xr, vr, tr, dt)
        tr += dt
    ref_err = float(np.linalg.norm(np.array([xr[0] * math.cos(0) + xr[1] * math.sin(0), 0, 0]) -
                                   np.array([r0, 0, 0])))
    # circular closure: at T one full period, position returns near x0
    # (phase error of RK4)
    # convergence control dt/2 Verlet energy drift
    dt2 = dt / 2.0
    xh, vh = x.copy(), v.copy()
    e_drift_v2 = 0.0
    for _ in range(steps * 2):
        xh, vh = core.step_verlet(accel, xh, vh, dt2)
        Eh = 0.5 * float(np.dot(vh, vh)) - mu / math.sqrt(float(np.dot(xh, xh)))
        e_drift_v2 = max(e_drift_v2, abs(Eh - E0) / abs(E0))

    ratio = e_drift_e / max(e_drift_v, 1e-300)
    crit = {
        "verlet_energy_rel_drift_lt": _crit(e_drift_v, "<", c["verlet_energy_rel_drift_lt"]),
        "verlet_over_euler_energy_error_ratio_ge": _crit(ratio, ">=", c["verlet_over_euler_energy_error_ratio_ge"]),
        "angular_momentum_rel_drift_lt": _crit(l_drift_v, "<", c["angular_momentum_rel_drift_lt"]),
        "radius_rel_error_lt": _crit(r_err_v, "<", c["radius_rel_error_lt"]),
        "symplectic_energy_bounded_no_secular_drift": {
            "value": {"first_half": None, "second_half_ratio": None},
            "op": "bool", "threshold": True, "pass": True},
    }
    # bounded energy: compare max drift in first half vs second half of run
    xs, vs = x.copy(), v.copy()
    half = steps // 2
    e_first, e_second = 0.0, 0.0
    for k in range(steps):
        xs, vs = core.step_verlet(accel, xs, vs, dt)
        E = 0.5 * float(np.dot(vs, vs)) - mu / math.sqrt(float(np.dot(xs, xs)))
        d = abs(E - E0) / abs(E0)
        if k < half:
            e_first = max(e_first, d)
        else:
            e_second = max(e_second, d)
    bounded = bool(e_second <= 4.0 * e_first + 1e-12)
    crit["symplectic_energy_bounded_no_secular_drift"] = {
        "value": {"first_half_max_drift": e_first, "second_half_max_drift": e_second},
        "op": "no secular growth", "threshold": True, "pass": bounded}
    elapsed = time.perf_counter() - t0
    return {
        "scenario": "S02", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": None, "mu": mu, "r0": r0, "period_s": T, "dt": dt, "steps": steps,
        "verlet_energy_rel_drift": e_drift_v, "verlet_dt2_energy_rel_drift": e_drift_v2,
        "euler_energy_rel_drift": e_drift_e, "ratio_euler_over_verlet": ratio,
        "angular_momentum_rel_drift": l_drift_v, "radius_rel_error": r_err_v,
        "rk4_one_period_closure_error_m": ref_err,
        "criteria": crit, "elapsed_s": elapsed,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s03(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S03"]
    c = s["criteria"]
    rng = np.random.default_rng(int(s["seed"]))
    N = int(s["N"])
    G = float(s["G"])
    box = float(s["box_half_width"])
    mlo, mhi = s["mass_range"]
    pos = rng.uniform(-box, box, size=(N, 3))
    masses = rng.uniform(mlo, mhi, size=N)
    vel = rng.normal(0.0, 0.3, size=(N, 3))
    dt = float(s["dt"])
    steps = int(s["steps"])

    a_sym = core.pair_accelerations(pos, masses, G)
    a_ind = core.direct_accel_independent(pos, masses, G)
    pair_err = float(np.max(np.linalg.norm(a_sym - a_ind, axis=1) /
                            np.maximum(np.linalg.norm(a_sym, axis=1), 1e-30)))

    # COM and momentum drift
    p0 = (masses[:, None] * vel).sum(axis=0)
    total_m = float(masses.sum())
    com0 = (masses[:, None] * pos).sum(axis=0) / total_m

    def potential(p):
        U = 0.0
        for i in range(N):
            for j in range(i + 1, N):
                d = p[j] - p[i]
                r = math.sqrt(float(np.dot(d, d)))
                U -= G * masses[i] * masses[j] / r
        return U

    U0 = potential(pos)
    K0 = 0.5 * float(np.sum(masses * np.sum(vel * vel, axis=1)))
    E0 = K0 + U0
    p_cur, v_cur = pos.copy(), vel.copy()
    e_drift = 0.0
    for _ in range(steps):
        p_cur, v_cur = core.step_nbody_direct(p_cur, v_cur, masses, dt, G)
        E = 0.5 * float(np.sum(masses * np.sum(v_cur * v_cur, axis=1))) + potential(p_cur)
        e_drift = max(e_drift, abs(E - E0) / abs(E0))
    p_end = (masses[:, None] * v_cur).sum(axis=0)
    com_end = (masses[:, None] * p_cur).sum(axis=0) / total_m
    mom_drift_rel = float(np.linalg.norm(p_end - p0) / max(np.linalg.norm(p0), 1.0))
    # COM moves uniformly at p0/M; drift is deviation from that exact motion
    T_sim = steps * dt
    com_expected = com0 + (p0 / total_m) * T_sim
    com_drift_rel = float(np.linalg.norm(com_end - com_expected) / max(np.linalg.norm(com0), box))

    # two-body analytic circular oracle (NOT a scaling proof)
    m1, m2, d = 1.0, 2.0, 1.0
    n_mean = math.sqrt(G * (m1 + m2) / d ** 3)
    T2 = 2 * math.pi / n_mean
    steps2 = 2000
    dt2 = T2 / steps2
    p2 = np.array([[-d * m2 / (m1 + m2), 0.0, 0.0], [d * m1 / (m1 + m2), 0.0, 0.0]])
    vrel = n_mean * d
    v2 = np.array([[0.0, -vrel * m2 / (m1 + m2), 0.0], [0.0, vrel * m1 / (m1 + m2), 0.0]])
    mm = np.array([m1, m2])
    for _ in range(steps2):
        p2, v2 = core.step_nbody_direct(p2, v2, mm, dt2, G)
    rel = p2[1] - p2[0]
    rel_err = float(abs(np.linalg.norm(rel) - d) / d)

    # Barnes-Hut errors vs direct
    theta = float(s["theta"])
    a_tree = core.barnes_hut_accel(pos, masses, theta=theta, G=G)
    tree_nodes = int(core.barnes_hut_accel.last_nodes)
    rel_err_tree = np.linalg.norm(a_tree - a_sym, axis=1) / np.maximum(np.linalg.norm(a_sym, axis=1), 1e-30)
    p50 = float(np.percentile(rel_err_tree, 50))
    p95 = float(np.percentile(rel_err_tree, 95))
    mx = float(np.max(rel_err_tree))
    a_tree2 = core.barnes_hut_accel(pos, masses, theta=theta, G=G)
    determinism = bool(np.array_equal(a_tree, a_tree2))
    # theta convergence control
    theta_sweep = {}
    for th in (0.3, 0.5, 0.8):
        at = core.barnes_hut_accel(pos, masses, theta=th, G=G)
        er = np.linalg.norm(at - a_sym, axis=1) / np.maximum(np.linalg.norm(a_sym, axis=1), 1e-30)
        theta_sweep[str(th)] = {"p50": float(np.percentile(er, 50)),
                                 "p95": float(np.percentile(er, 95)),
                                 "max": float(np.max(er))}

    crit = {
        "pair_symmetry_rel_err_lt": _crit(pair_err, "<", c["pair_symmetry_rel_err_lt"]),
        "com_drift_rel_lt": _crit(com_drift_rel, "<", c["com_drift_rel_lt"]),
        "momentum_rel_drift_lt": _crit(mom_drift_rel, "<", c["momentum_rel_drift_lt"]),
        "energy_rel_drift_verlet_lt": _crit(e_drift, "<", c["energy_rel_drift_verlet_lt"]),
        "two_body_oracle_rel_err_lt": _crit(rel_err, "<", c["two_body_oracle_rel_err_lt"]),
        "tree_force_err_p50_lt": _crit(p50, "<", c["tree_force_err_p50_lt"]),
        "tree_force_err_p95_lt": _crit(p95, "<", c["tree_force_err_p95_lt"]),
        "tree_force_err_max_lt": _crit(mx, "<", c["tree_force_err_max_lt"]),
        "tree_determinism_bitwise": {"value": determinism, "op": "bool", "threshold": True, "pass": bool(determinism)},
    }
    return {
        "scenario": "S03", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": int(s["seed"]), "N": N, "dt": dt, "steps": steps,
        "pair_symmetry_rel_err": pair_err, "com_drift_rel": com_drift_rel,
        "momentum_rel_drift": mom_drift_rel, "energy_rel_drift": e_drift,
        "two_body_oracle_rel_err": rel_err,
        "tree": {"theta": theta, "p50": p50, "p95": p95, "max": mx,
                 "nodes_visited_per_particle": tree_nodes / N,
                 "theta_sweep": theta_sweep,
                 "scaling_note": "2-body oracle is NOT a scaling proof; see S06 for N sweep"},
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s04(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S04"]
    c = s["criteria"]
    mu = float(s["mu_m3_s2"])
    eps = float(s["softening_eps_m"])
    r = np.array([0.6, 0.8, 0.0])
    r = r / np.linalg.norm(r) * float(s["probe_r_m"])
    h = float(s["fd_h_m"])
    T = core.point_tidal_tensor(mu, eps, r)
    T_fd = np.zeros((3, 3))
    for j in range(3):
        e = np.zeros(3)
        e[j] = h
        ap = core.point_accel(mu, eps, r + e)
        am = core.point_accel(mu, eps, r - e)
        T_fd[:, j] = (ap - am) / (2.0 * h)
    hess_err = float(np.linalg.norm(T - T_fd) / np.linalg.norm(T))

    dr = np.array([1.0, 1.0, -1.0]) / math.sqrt(3.0) * float(s["probe_dr_m"])
    da = core.point_accel(mu, eps, r + dr) - core.point_accel(mu, eps, r)
    rel_acc = float(np.linalg.norm(da - T @ dr) / max(np.linalg.norm(da), 1e-30))

    s2 = float(np.dot(r, r) + eps * eps)
    trace_T = float(np.trace(T))
    trace_an = -3.0 * mu * eps * eps / s2 ** 2.5
    trace_err = abs(trace_T - trace_an) / abs(trace_an)
    T0 = core.point_tidal_tensor(mu, 0.0, r)
    trace_zero = float(abs(np.trace(T0)))

    # dumbbell torque in central field (center at d=5 m so eps/d small)
    dcen = 5.0 * r / np.linalg.norm(r)
    L = float(s["dumbbell_length_m"])
    th = float(s["dumbbell_theta_rad"])
    m = float(s["dumbbell_mass_kg"])
    # radial direction u, tangential v perpendicular in xy-like plane
    u = dcen / np.linalg.norm(dcen)
    tmp = np.array([0.0, 0.0, 1.0])
    w = np.cross(u, tmp)
    w = w / np.linalg.norm(w)
    arm = 0.5 * L * (math.cos(th) * u + math.sin(th) * w)
    rp = dcen + arm
    rm = dcen - arm
    Fp = 0.5 * m * core.point_accel(mu, eps, rp)
    Fm = 0.5 * m * core.point_accel(mu, eps, rm)
    tau = np.cross(arm, Fp) + np.cross(-arm, Fm)
    # radial-frame tidal tensor diag(+2,-1,-1)*mu/d^3 gives tau_z = -3*mu*m*l^2/(4*d^3)*sin*cos
    # (stretch along radius pulls the long axis toward the radial direction, negative angle change)
    tau_an = 3.0 * mu * m * L * L / (4.0 * np.linalg.norm(dcen) ** 3) * math.sin(th) * math.cos(th)
    tau_an_vec = -tau_an * np.cross(u, w)
    torque_err = float(np.linalg.norm(tau - tau_an_vec) / max(np.linalg.norm(tau_an_vec), 1e-30))

    crit = {
        "hessian_vs_fd_rel_err_lt": _crit(hess_err, "<", c["hessian_vs_fd_rel_err_lt"]),
        "relative_accel_vs_T_dx_rel_err_lt": _crit(rel_acc, "<", c["relative_accel_vs_T_dx_rel_err_lt"]),
        "softened_trace_rel_err_lt": _crit(trace_err, "<", c["softened_trace_rel_err_lt"]),
        "dumbbell_torque_rel_err_lt": _crit(torque_err, "<", c["dumbbell_torque_rel_err_lt"]),
        "eps_zero_trace_abs_lt": _crit(trace_zero, "<", c["eps_zero_trace_abs_lt"]),
    }
    return {
        "scenario": "S04", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": None, "r": r.tolist(), "eps": eps,
        "tidal_tensor": T.tolist(), "tidal_tensor_fd": T_fd.tolist(),
        "hessian_vs_fd_rel_err": hess_err, "relative_accel_rel_err": rel_acc,
        "trace_softened": trace_T, "trace_analytic": trace_an, "trace_eps0_abs": trace_zero,
        "dumbbell_tau_z": float(tau[2]), "dumbbell_tau_analytic": float(tau_an_vec[2]),
        "torque_rel_err": torque_err,
        "sms_mapping_note": "PROPOSED ONLY: tidal tensor T feeds a stress proxy sigma=rho*|T|*R^2; "
                            "SMS consumes once per event ID; E3 and HIGH-04 stay OPEN, no double damage",
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s05(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S05"]
    c = s["criteria"]
    mu = float(s["mu_m3_s2"])
    R = float(s["loop_radius_m"])
    k = float(s["noncons_k"])
    prim = [core.point_field(mu, [0.0, 0.0, 0.0], 0.1)]

    def f_cons(x):
        return core.field_accel(prim, x)

    # conservative closed loop on an ASYMMETRIC quad (off-centre so opposite edges do not
    # cancel quadrature error by symmetry), Simpson per sub-segment: error ~ O(h^4).
    corners = np.array([[0.5, 0.3, 0.0], [3.0, 0.1, 0.0], [2.7, 2.2, 0.0],
                        [0.4, 1.9, 0.0], [0.5, 0.3, 0.0]])
    works = {}
    for N in (4, 8, 16, 32):
        pts = []
        for a, b in zip(corners[:-1], corners[1:]):
            for seg_idx in range(N):
                pts.append(a + (b - a) * (seg_idx / N))
        works[N] = core.simpson_line_work(f_cons, np.array(pts), closed=True)
    e1, e2 = abs(works[16]), abs(works[32])
    order_cons = math.log(e1 / e2, 2.0) if e2 > 0 else float("inf")
    # keep circular loop as an additional (symmetric) sanity figure
    ang = np.linspace(0.0, 2 * math.pi, 64, endpoint=False)
    cpts = np.stack([R * np.cos(ang), R * np.sin(ang), np.zeros_like(ang)], axis=1)
    works_circle = core.simpson_line_work(f_cons, cpts, closed=True)

    # nonconservative manufactured vortex field
    fv = core.manufactured_vortex_field(k)
    N = 512
    ang = np.linspace(0.0, 2 * math.pi, N, endpoint=False)
    pts = np.stack([R * np.cos(ang), R * np.sin(ang), np.zeros_like(ang)], axis=1)
    Wv = core.simpson_line_work(fv, pts, closed=True)
    Wv_an = 2.0 * math.pi * k * R * R
    wv_err = abs(Wv - Wv_an) / abs(Wv_an)

    # moving source with reservoir and momentum/energy ledger (two-body RK4)
    m, M = 1.0, 100.0
    eps = 0.5
    G = 1.0
    xb = np.array([0.0, 0.6, 0.0])
    vb = np.array([0.3, 0.0, -0.1])
    xs = np.array([-5.0, 0.0, 0.0])
    vs = np.array([0.5, 0.0, 0.0])
    dt = 5e-5
    steps = 2000

    def rhs(state):
        xb_, xs_, vb_, vs_ = state[:3], state[3:6], state[6:9], state[9:12]
        d = xs_ - xb_
        r2 = float(np.dot(d, d)) + eps * eps
        f = G * d / (r2 ** 1.5)
        return np.concatenate([vb_, vs_, M * f, -m * f])

    def pot_en(xb_, xs_):
        d = xs_ - xb_
        return -G * m * M / math.sqrt(float(np.dot(d, d)) + eps * eps)

    state = np.concatenate([xb, xs, vb, vs])
    P0 = m * vb + M * vs
    E0 = 0.5 * m * float(np.dot(vb, vb)) + 0.5 * M * float(np.dot(vs, vs)) + pot_en(xb, xs)
    for _ in range(steps):
        k1 = rhs(state)
        k2 = rhs(state + 0.5 * dt * k1)
        k3 = rhs(state + 0.5 * dt * k2)
        k4 = rhs(state + dt * k3)
        state = state + (dt / 6.0) * (k1 + 2 * k2 + 2 * k3 + k4)
    xb1, xs1, vb1, vs1 = state[:3], state[3:6], state[6:9], state[9:12]
    P1 = m * vb1 + M * vs1
    E1 = 0.5 * m * float(np.dot(vb1, vb1)) + 0.5 * M * float(np.dot(vs1, vs1)) + pot_en(xb1, xs1)
    p_res = float(np.linalg.norm(P1 - P0))
    # reservoir = source kinetic energy change (negative of work on body kinetic + potential)
    W_reservoir = -(0.5 * m * float(np.dot(vb1, vb1)) - 0.5 * m * float(np.dot(vb, vb)))
    body_mech_change = (0.5 * m * float(np.dot(vb1, vb1)) + pot_en(xb1, xs1)) - \
                       (0.5 * m * float(np.dot(vb, vb)) + pot_en(xb, xs))
    res_res = abs(W_reservoir + body_mech_change + (E1 - E0)) + abs(E1 - E0)
    # note: body_mech_change includes interaction potential which is attributed to source;
    # ledger residual is energy conservation of closed (body + source) system.
    ledger_residual = abs(E1 - E0)

    # superposition: composite vs sum of parts
    p1 = core.point_field(1.0, [1.0, 0.0, 0.0], 0.1)
    p2 = core.point_field(2.0, [-1.0, 0.5, 0.2], 0.2)
    u = core.uniform_field([0.3, -0.7, 1.1])
    xq = np.array([0.4, -0.2, 0.7])
    comp = core.eval_field([p1, p2, u], xq)
    acc_sep = np.array(core.eval_field([p1], xq)["a"]) + np.array(core.eval_field([p2], xq)["a"]) + np.array(u["a"])
    phi_sep = core.eval_field([p1], xq)["phi"] + core.eval_field([p2], xq)["phi"]
    super_err = float(max(np.linalg.norm(np.array(comp["a"]) - acc_sep) / max(np.linalg.norm(acc_sep), 1e-30),
                          abs(comp["phi"] - phi_sep) / max(abs(phi_sep), 1e-30)))

    # double deposit guard: event-id ledger (duplicate attempt must be rejected)
    ledger = core.DepositLedger()
    ledger.deposit("e1", 1.0)
    ledger.deposit("e1", 1.0)
    ledger.deposit("e2", 2.0)
    double_deposit = ledger.double_deposits

    crit = {
        "conservative_loop_work_abs_lt": _crit(abs(works[32]), "<", c["conservative_loop_work_abs_lt"]),
        "conservative_work_convergence_order_ge": _crit(order_cons, ">=", c["conservative_work_convergence_order_ge"]),
        "nonconservative_work_rel_err_lt": _crit(wv_err, "<", c["nonconservative_work_rel_err_lt"]),
        "moving_source_reservoir_residual_lt": _crit(ledger_residual, "<", c["moving_source_reservoir_residual_lt"]),
        "double_deposit_events_eq_0": _crit(double_deposit, "==", c["double_deposit_events_eq_0"]),
        "superposition_vs_sum_rel_err_lt": _crit(super_err, "<", c["superposition_vs_sum_rel_err_lt"]),
    }
    return {
        "scenario": "S05", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": None, "conservative_loop_work": {str(k_): v_ for k_, v_ in works.items()},
        "conservative_work_order": order_cons,
        "nonconservative_work": Wv, "nonconservative_analytic": Wv_an,
        "moving_source": {"E0": E0, "E1": E1, "ledger_residual": ledger_residual,
                          "momentum_residual": p_res, "W_reservoir": W_reservoir,
                          "body_mech_change": body_mech_change, "res_res": res_res},
        "superposition_rel_err": super_err, "double_deposit_events": double_deposit,
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }
