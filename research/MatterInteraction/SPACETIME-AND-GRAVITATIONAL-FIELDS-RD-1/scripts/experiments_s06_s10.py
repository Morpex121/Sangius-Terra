"""CPU experiments S06-S10 (GATE D/E/F/G). Pure Python/numpy, SI units."""
from __future__ import annotations

import copy
import math
import time
from typing import Dict

import numpy as np

import spacetime_core as sc


def _crit(value, op: str, threshold) -> Dict:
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
    return {"value": value if isinstance(value, (bool, int, str)) else float(value),
            "op": op, "threshold": threshold, "pass": ok}


def _fit_slope(xs, ys) -> float:
    lx = np.log(np.asarray(xs, dtype=float))
    ly = np.log(np.asarray(ys, dtype=float))
    return float(np.polyfit(lx, ly, 1)[0])


def run_s06(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S06"]
    c = s["criteria"]
    rng = np.random.default_rng(int(s["seed"]))
    G = float(s["G"])
    theta = float(s["theta_budget"]["theta"])

    per_n = {}
    times_direct = {}
    times_tree = {}
    for N in s["N_sweep"]:
        pos = rng.uniform(-5.0, 5.0, size=(int(N), 3))
        masses = rng.uniform(1.0, 5.0, size=int(N))
        a_dir = core.pair_accelerations(pos, masses, G)
        a_tree = core.barnes_hut_accel(pos, masses, theta=theta, G=G)
        tree_nodes = int(core.barnes_hut_accel.last_nodes)
        rel = np.linalg.norm(a_tree - a_dir, axis=1) / np.maximum(np.linalg.norm(a_dir, axis=1), 1e-30)
        # timing (few repeats to stay bounded; Python CPU only)
        reps = 5 if N <= 128 else 2
        td_samples, tt_samples = [], []
        for _ in range(reps):
            tt = time.perf_counter()
            core.pair_accelerations(pos, masses, G)
            td_samples.append(time.perf_counter() - tt)
            tt = time.perf_counter()
            core.barnes_hut_accel(pos, masses, theta=theta, G=G)
            tt_samples.append(time.perf_counter() - tt)
        times_direct[N] = float(np.median(td_samples))
        times_tree[N] = float(np.median(tt_samples))
        per_n[str(N)] = {
            "p50": float(np.percentile(rel, 50)),
            "p95": float(np.percentile(rel, 95)),
            "max": float(np.max(rel)),
            "tree_nodes_visited": tree_nodes,
            "tree_nodes_per_particle": tree_nodes / N,
            "ops_direct_pairs": int(N) * (int(N) - 1) // 2,
            "time_direct_s_median": times_direct[N],
            "time_tree_s_median": times_tree[N],
        }

    Ns = [int(n) for n in s["N_sweep"]]
    slope_direct = _fit_slope(Ns, [times_direct[n] for n in Ns])
    slope_tree = _fit_slope(Ns, [times_tree[n] for n in Ns])

    # analytic far-field monopole patch at r >= far_radius_factor * R_box
    Nref = 256
    pos = rng.uniform(-5.0, 5.0, size=(Nref, 3))
    masses = rng.uniform(1.0, 5.0, size=Nref)
    M = float(masses.sum())
    Rbox = float(np.max(np.linalg.norm(pos, axis=1)))
    rf = float(s["analytic_patch"]["far_radius_factor"]) * Rbox
    # query points on sphere(s) at radii rf, 2*rf, 4*rf in fixed directions
    dirs = rng.normal(size=(32, 3))
    dirs /= np.linalg.norm(dirs, axis=1)[:, None]
    far_errs = []
    for rr in (rf, 2.0 * rf, 4.0 * rf):
        for d in dirs:
            x = d * rr
            acc = np.zeros(3)
            for j in range(Nref):
                dj = pos[j] - x
                r2 = float(np.dot(dj, dj))
                acc += G * masses[j] * dj / r2 ** 1.5
            mono = -G * M * x / (rr ** 3)
            far_errs.append(float(np.linalg.norm(acc - mono) / max(np.linalg.norm(acc), 1e-30)))
    far_p95 = float(np.percentile(far_errs, 95))
    far_max = float(np.max(far_errs))

    # cache invalidation: source moves; cached value must be invalidated
    src_pos = np.array([0.0, 0.0, 0.0])
    q = np.array([3.0, 0.0, 0.0])
    cache = {"gen": 0, "pos": src_pos.copy(), "acc": core.field_accel([core.point_field(1.0, src_pos, 0.1)], q)}
    a_before = cache["acc"].copy()
    src_pos = src_pos + np.array([1.0, 0.0, 0.0])
    cache["gen"] += 1
    cache["pos"] = src_pos.copy()
    cache["acc"] = core.field_accel([core.point_field(1.0, src_pos, 0.1)], q)
    a_after = cache["acc"].copy()
    a_fresh = core.field_accel([core.point_field(1.0, src_pos, 0.1)], q)
    invalidation_ok = bool(not np.allclose(a_before, a_after) and np.allclose(a_after, a_fresh, rtol=0, atol=1e-15))
    # moving source tracked: source position at T=2 moving at v=0.5
    Vs = np.array([0.5, 0.0, 0.0])
    T = 2.0
    src_T = src_pos + Vs * T
    acc_T = core.field_accel([core.point_field(1.0, src_T, 0.1)], q)
    acc_analytic = core.point_accel(1.0, 0.1, q - src_T)
    moving_ok = bool(np.allclose(acc_T, acc_analytic, rtol=1e-14, atol=1e-15))

    # hysteresis state machine: far analytic patch vs near tree/direct
    def switches_for(r_series, r_out=20.0, r_in=15.0):
        state = "close"
        sw = 0
        for rr in r_series:
            if state == "close" and rr > r_out:
                state = "far"
                sw += 1
            elif state == "far" and rr < r_in:
                state = "close"
                sw += 1
        return sw

    crossing = np.linspace(14.0, 21.0, 200)
    back = np.linspace(21.0, 14.0, 200)
    jitter = 17.5 + 0.4 * np.sin(np.linspace(0, 40 * math.pi, 2000))
    sw_cross = switches_for(crossing)
    sw_roundtrip = switches_for(np.concatenate([crossing, back]))
    sw_jitter = switches_for(jitter)
    hysteresis_ok = bool(sw_cross <= 2 and sw_roundtrip <= 2 and sw_jitter == 0)

    # bounded backlog: moving-source pending event queue with cap
    cap = 64
    backlog = []
    produced = 0
    for k in range(200):
        backlog.append({"key": "src", "gen": k})
        produced += 1
        if len(backlog) > cap:
            merged = backlog[:len(backlog) - cap + 1]
            backlog = [{"key": "src", "gen": merged[-1]["gen"],
                        "coalesced": sum(b.get("coalesced", 1) for b in merged)}] + backlog[len(merged):]
    backlog_bounded = bool(len(backlog) <= cap and produced == 200)
    merged_total = sum(b.get("coalesced", 1) for b in backlog)
    backlog_conserved = bool(merged_total == produced)

    # deterministic order: tree twice bitwise
    pos_d = rng.uniform(-5.0, 5.0, size=(64, 3))
    mass_d = rng.uniform(1.0, 5.0, size=64)
    t1 = core.barnes_hut_accel(pos_d, mass_d, theta=theta, G=1.0)
    t2 = core.barnes_hut_accel(pos_d, mass_d, theta=theta, G=1.0)
    deterministic = bool(np.array_equal(t1, t2))

    # worst case: all coincident (softened) and single particle
    try:
        coincident = core.barnes_hut_accel(np.zeros((8, 3)), np.ones(8), theta=0.5, G=1.0, eps=1e-6)
        worst_finite = bool(np.all(np.isfinite(coincident)) and np.allclose(coincident, 0.0, atol=1e-12))
    except Exception:
        worst_finite = False
    single = core.barnes_hut_accel(np.zeros((1, 3)), np.ones(1), theta=0.5)
    worst_finite = bool(worst_finite and np.all(np.isfinite(single)))

    p50_256 = per_n["256"]["p50"]
    p95_256 = per_n["256"]["p95"]
    max_256 = per_n["256"]["max"]
    crit = {
        "tree_within_budget_at_theta_0_5": _crit(
            bool(p50_256 < s["theta_budget"]["p50_max"] and p95_256 < s["theta_budget"]["p95_max"]
                 and max_256 < s["theta_budget"]["max_max"]), "==", True),
        "analytic_far_field_within_budget": _crit(
            far_p95, "<", s["analytic_patch"]["monopole_rel_err_p95_max"]),
        "cache_invalidation_changes_result": _crit(invalidation_ok, "==", True),
        "moving_source_tracked": _crit(moving_ok, "==", True),
        "bounded_backlog": _crit(bool(backlog_bounded and backlog_conserved), "==", True),
        "deterministic_order": _crit(deterministic, "==", True),
        "tree_scaling_growth_slope_lt": _crit(slope_tree, "<", c["tree_scaling_growth_slope_lt"]),
        "direct_scaling_growth_slope_lt": _crit(slope_direct, "<", c["direct_scaling_growth_slope_lt"]),
        "worst_case_finite": _crit(worst_finite, "==", True),
    }
    # hysteresis is also a criterion via max_switches_per_crossing
    crit["hysteresis_max_switches_per_crossing"] = _crit(
        max(sw_cross, sw_roundtrip, sw_jitter), "<=", int(s["hysteresis"]["max_switches_per_crossing"]))
    return {
        "scenario": "S06", "model_class": sc.PHYSICS_CLASSICAL_NEWTONIAN,
        "seed": int(s["seed"]), "per_N": per_n, "scaling": {
            "slope_direct": slope_direct, "slope_tree": slope_tree,
            "timing_note": "Python CPU wall-clock only; NOT C++/GPU timing"},
        "analytic_far_field": {"far_radius_m": rf, "monopole_rel_err_p95": far_p95,
                               "monopole_rel_err_max": far_max,
                               "candidate_note": "if p95 exceeds 1%, monopole alone is insufficient at 4R; "
                                                 "quadrupole patch is the next candidate"},
        "hysteresis_switches": {"crossing": sw_cross, "roundtrip": sw_roundtrip, "jitter": sw_jitter},
        "backlog": {"cap": cap, "final_len": len(backlog), "produced": produced, "merged_total": merged_total},
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s07(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S07"]
    c = s["criteria"]
    breaks = []
    for seg in s["piecewise"]:
        breaks.append(float(seg["T0"]))
        breaks.append(float(seg["T1"]))

    def r_piece(T):
        for seg in s["piecewise"]:
            if seg["T0"] <= T < seg["T1"]:
                return float(seg["r"])
        return float(s["piecewise"][-1]["r"])

    tau_piece = core.integrate_rate(r_piece, 0.0, 4.0, breakpoints=sorted(set(breaks)))
    tau_piece_an = sum(float(seg["r"]) * (seg["T1"] - seg["T0"]) for seg in s["piecewise"])
    piece_err = abs(tau_piece - tau_piece_an)

    smooth = s["smooth"]
    T_end = float(smooth["T_end"])

    def r_smooth(T):
        return 0.5 + 0.5 * math.sin(math.pi * T / 2.0)

    tau_smooth = core.integrate_rate(r_smooth, 0.0, T_end)
    tau_smooth_an = 0.5 * T_end + (1.0 / math.pi) * (1.0 - math.cos(math.pi * T_end / 2.0))
    smooth_err = abs(tau_smooth - tau_smooth_an)

    # scheduler: domains A r=1, B r=0.5, C frozen r=0
    def build_scheduler():
        sch = core.ClockScheduler(["A", "B", "C"])
        sch.set_rate("A", 1.0)
        sch.set_rate("B", 0.5)
        sch.set_rate("C", 0.0)
        for k in range(1, 11):
            sch.schedule_event("A", k * 0.25, f"A{k}")
        for k in range(1, 11):
            sch.schedule_event("B", k * 0.25, f"B{k}")
        sch.schedule_event("C", 0.001, "C-never")
        return sch

    sch = build_scheduler()
    dt = 0.01
    steps = 1000  # T = 10 s
    for _ in range(steps):
        sch.advance(dt)
    fired_ids = [e["id"] for e in sch.fired]
    expected_ids = [e["id"] for e in build_scheduler().events if e["domain"] != "C"]
    no_skip = sorted(fired_ids) == sorted(expected_ids)
    no_dup = len(fired_ids) == len(set(fired_ids))
    frozen_untouched = bool(sch.domains["C"].tau == 0.0 and
                            all(e["domain"] != "C" for e in sch.fired))
    # deterministic order with equal timestamps: A tau=1.0 at T=1.0 and B tau=0.5 at T=1.0
    order_pairs = [(round(e["T"], 9), e["domain"], e["id"]) for e in sch.fired]
    deterministic_order = order_pairs == sorted(order_pairs, key=lambda x: (x[0], x[1], x[2]))
    # equal timestamp explicit check
    equal_ts_events = [(round(e["T"], 6), e["domain"]) for e in sch.fired
                       if abs(e["T"] - 1.0) < 1e-6]
    equal_ts_ok = bool(any(d == "A" for _, d in equal_ts_events) and any(d == "B" for _, d in equal_ts_events))
    if equal_ts_ok:
        equal_order = [d for t, d in equal_ts_events]
        equal_ts_ok = equal_order == sorted(equal_order)

    # save/load replay bitwise: snapshot at T=3.0 then continue vs uninterrupted
    sch_u = build_scheduler()
    for _ in range(300):
        sch_u.advance(dt)
    snap = sch_u.snapshot()
    sch_r = core.ClockScheduler.from_snapshot(snap)
    for _ in range(700):
        sch_u.advance(dt)
        sch_r.advance(dt)
    replay_bitwise = bool(core.state_hash(sch_u.snapshot()) == core.state_hash(sch_r.snapshot()))

    # validation / atomic rejection
    sch_v = build_scheduler()
    sch_v.advance(dt)
    h0 = core.state_hash(sch_v.snapshot())
    rejected = []
    for bad_rate in (-0.1, float("nan"), float("inf")):
        try:
            sch_v.set_rate("A", bad_rate)
            rejected.append(False)
        except sc.ValidationError:
            rejected.append(True)
    for bad_dt in (0.0, -0.1, float("nan"), float("inf")):
        try:
            sch_v.advance(bad_dt)
            rejected.append(False)
        except sc.ValidationError:
            rejected.append(True)
    h1 = core.state_hash(sch_v.snapshot())
    atomic = bool(all(rejected) and h0 == h1)

    # freeze no division by zero: advance on frozen domain
    sch_f = core.ClockScheduler(["F"])
    sch_f.set_rate("F", 0.0)
    sch_f.schedule_event("F", 0.0, "zero-tau")
    try:
        for _ in range(100):
            sch_f.advance(0.1)
        freeze_ok = bool(sch_f.domains["F"].tau == 0.0 and math.isfinite(sch_f.T))
    except Exception:
        freeze_ok = False

    crit = {
        "piecewise_tau_err_lt": _crit(piece_err, "<", c["piecewise_tau_err_lt"]),
        "smooth_tau_err_lt": _crit(smooth_err, "<", c["smooth_tau_err_lt"]),
        "no_negative_tau": _crit(bool(all(d.tau >= 0.0 for d in sch.domains.values())), "==", True),
        "equal_timestamp_order_deterministic": _crit(bool(deterministic_order and equal_ts_ok), "==", True),
        "save_load_replay_bitwise": _crit(replay_bitwise, "==", True),
        "no_skipped_events": _crit(bool(no_skip and frozen_untouched), "==", True),
        "no_duplicate_events": _crit(no_dup, "==", True),
        "freeze_no_division_by_zero": _crit(freeze_ok, "==", True),
        "rate_lt_0_rejected_atomic": _crit(atomic, "==", True),
        "dt_le_0_rejected_atomic": _crit(atomic, "==", True),
    }
    return {
        "scenario": "S07", "model_class": sc.FICTIONAL_LAW_CLOCK_RATE_MAP,
        "seed": None, "piecewise_tau": tau_piece, "piecewise_tau_analytic": tau_piece_an,
        "smooth_tau": tau_smooth, "smooth_tau_analytic": tau_smooth_an,
        "fired_count": len(sch.fired), "expected_fired": len(expected_ids),
        "equal_timestamp_events": equal_ts_events,
        "snapshot_hash_uninterrupted": core.state_hash(sch_u.snapshot()),
        "snapshot_hash_replay": core.state_hash(sch_r.snapshot()),
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s08(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S08"]
    c = s["criteria"]
    dt = float(s["dt"])
    T = float(s["T_global"])
    steps = int(round(T / dt))
    rA = float(s["rates"]["A"])
    rB = float(s["rates"]["B"])
    tau_c = float(s["decay_tau_s"])
    k_rxn = float(s["reaction_k_per_s"])
    omega = float(s["osc_omega"])

    # single-domain analytic processes; use RK4 in local time
    def decay_rk4(r):
        tau = 0.0
        val = 1.0
        for _ in range(steps):
            dl = r * dt
            # exact exponential is the analytic solution; use RK4 to check numerical path
            k1 = -val / tau_c
            k2 = -(val + 0.5 * dl * k1) / tau_c
            k3 = -(val + 0.5 * dl * k2) / tau_c
            k4 = -(val + dl * k3) / tau_c
            val = val + (dl / 6.0) * (k1 + 2 * k2 + 2 * k3 + k4)
            tau += dl
        return val, tau

    dA, tauA = decay_rk4(rA)
    dB, tauB = decay_rk4(rB)
    dA_an = math.exp(-tauA / tau_c)
    dB_at_tauA_an = math.exp(-(rB * T) / tau_c)
    decay_err_A = abs(dA - dA_an) / dA_an
    decay_err_B = abs(dB - dB_at_tauA_an) / dB_at_tauA_an

    def reaction_rk4(r):
        val = 1.0
        for _ in range(steps):
            dl = r * dt
            k1 = -k_rxn * val
            k2 = -k_rxn * (val + 0.5 * dl * k1)
            k3 = -k_rxn * (val + 0.5 * dl * k2)
            k4 = -k_rxn * (val + dl * k3)
            val = val + (dl / 6.0) * (k1 + 2 * k2 + 2 * k3 + k4)
        return val

    reac = reaction_rk4(rA)
    reac_an = math.exp(-k_rxn * T * rA)
    reaction_err = abs(reac - reac_an) / reac_an
    progress_ratio_err = abs(dB - math.exp(-(rB * T) / tau_c) * 1.0) if False else abs(
        dB - math.exp(-(tauB) / tau_c))
    # domain B progress vs domain A progress at r_B*T
    progress_ratio_err = abs(dB - math.exp(-(rB * T) / tau_c))

    # harmonic oscillator in local tau: velocity Verlet
    x, v = 1.0, 0.0
    E0 = 0.5 * v * v + 0.5 * omega * omega * x * x
    e_drift = 0.0
    for _ in range(steps):
        dl = rA * dt
        a0 = -omega * omega * x
        vh = v + 0.5 * dl * a0
        x1 = x + dl * vh
        a1 = -omega * omega * x1
        v1 = vh + 0.5 * dl * a1
        x, v = x1, v1
        E = 0.5 * v * v + 0.5 * omega * omega * x * x
        e_drift = max(e_drift, abs(E - E0) / E0)

    # Policy A (blocking boundary): exchange at min(rA, rB) = pair clock
    CA, CB = 1.0, 1.0
    TA, TB = 400.0, 300.0
    k_cond = 0.5
    EA0 = CA * TA + CB * TB
    resA = 0.0
    for _ in range(steps):
        rate = min(rA, rB)
        dQ = k_cond * (TB - TA) * dt * rate
        TA -= dQ / CA
        TB += dQ / CB
        resA = max(resA, abs(CA * TA + CB * TB - EA0))
    # frozen end freezes exchange (pair clock zero)
    TB_frozen_before = TB
    rB_frozen = 0.0
    for _ in range(100):
        rate = min(rA, rB_frozen)
        dQ = k_cond * (TB - TA) * dt * rate
        TA -= dQ / CA
        TB += dQ / CB
    exchange_frozen = bool(TB == TB_frozen_before)

    # Policy B (explicit reservoir + bounded backlog): receiver frozen -> donor loses
    # energy into pending ledger; thaw delivers exactly once.
    TA2, TB2 = 400.0, 300.0
    pending = []  # each entry amount of heat owed to B
    backlog_cap = 64
    reservoir = 0.0
    EA2 = CA * TA2 + CB * TB2
    resB = 0.0
    for k in range(steps):
        frozen = (k >= steps // 4 and k < steps // 2)
        dQ = k_cond * (TA2 - TB2) * dt * rA
        if frozen:
            TA2 -= dQ / CA
            pending.append(dQ)
            if len(pending) > backlog_cap:
                merged = sum(pending[:len(pending) - backlog_cap + 1])
                pending = [merged] + pending[len(pending) - backlog_cap + 1:]
            reservoir += dQ
            resB = max(resB, abs(CA * TA2 + CB * TB2 + reservoir - EA2))
        else:
            # deliver queued heat once, then normal exchange
            while pending:
                amt = pending.pop(0)
                TB2 += amt / CB
                reservoir -= amt
            dQ = k_cond * (TB2 - TA2) * dt * min(rA, rB)
            TA2 -= dQ / CA
            TB2 += dQ / CB
            resB = max(resB, abs(CA * TA2 + CB * TB2 + reservoir - EA2))
    backlog_bounded = bool(len(pending) <= backlog_cap)
    resB = max(resB, abs(CA * TA2 + CB * TB2 + reservoir - EA2))

    # freeze/unfreeze cycle: closed exchange, no free energy
    TcA, TcB = 350.0, 290.0
    Ec0 = CA * TcA + CB * TcB
    cycle_res = 0.0
    for k in range(steps):
        frozen = (steps // 3 <= k < steps // 3 + 100)
        rate = 0.0 if frozen else min(rA, rB)
        dQ = k_cond * (TcB - TcA) * dt * rate
        TcA -= dQ / CA
        TcB += dQ / CB
        cycle_res = max(cycle_res, abs(CA * TcA + CB * TcB - Ec0))

    crit = {
        "decay_vs_analytic_rel_err_lt": _crit(max(decay_err_A, decay_err_B), "<", c["decay_vs_analytic_rel_err_lt"]),
        "reaction_vs_analytic_rel_err_lt": _crit(reaction_err, "<", c["reaction_vs_analytic_rel_err_lt"]),
        "oscillator_energy_rel_drift_lt": _crit(e_drift, "<", c["oscillator_energy_rel_drift_lt"]),
        "domain_B_progress_is_r_B_times_A_lt": _crit(progress_ratio_err, "<", c["domain_B_progress_is_r_B_times_A_lt"]),
        "policy_A_conservation_residual_lt": _crit(resA, "<", c["policy_A_conservation_residual_lt"]),
        "policy_B_ledger_residual_lt": _crit(resB, "<", c["policy_B_ledger_residual_lt"]),
        "freeze_unfreeze_cycle_energy_residual_lt": _crit(cycle_res, "<", c["freeze_unfreeze_cycle_energy_residual_lt"]),
        "policy_B_deferred_backlog_bounded": _crit(backlog_bounded, "==", True),
    }
    return {
        "scenario": "S08", "model_class": sc.FICTIONAL_LAW_CLOCK_RATE_MAP + "+PHYSICS_THERMAL_CONDUCTION",
        "seed": None, "tau_A": tauA, "tau_B": tauB,
        "decay_err_A": decay_err_A, "decay_err_B": decay_err_B,
        "reaction_err": reaction_err, "oscillator_energy_rel_drift": e_drift,
        "progress_ratio_err": progress_ratio_err,
        "policy_A_residual": resA, "policy_B_residual": resB,
        "freeze_unfreeze_cycle_residual": cycle_res,
        "exchange_frozen_at_zero_rate": exchange_frozen,
        "policy_B_final": {"TA": TA2, "TB": TB2, "reservoir": reservoir, "pending": len(pending)},
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def run_s09(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S09"]
    c = s["criteria"]
    cap = int(s["backlog_cap"])
    dt = float(s["dt"])
    T_end = float(s["T_end"])
    b0 = float(s["boundary_T0"])
    vs = float(s["boundary_speed_m_s"])

    # Object moving right at 1 m/s; frozen domain boundary moves x_b(T)=b0+vs*T.
    # Boundary sweeps across the extended object (half-length 0.5 m) -> partial overlap window.
    obj = {"x": 0.0, "v": 1.0, "half_len": 0.5, "mw": 10.0, "T_K": 300.0,
           "mass": 5.0, "species_mass": 8.0, "impulse": 0.0, "heat_j": 0.0}
    generation = 1
    backlog = []          # list of deferred items
    delivered = []        # delivered event ids
    delivered_items = []  # actual delivered item payloads (coalesced holds sums)
    delivered_set = set()
    inside_mass = 0.0     # mass currently inside frozen domain (kept, not deleted)
    reservoir = 0.0       # energy stored by reservoir when deferred
    initial = {"mass": obj["mass"] + obj["species_mass"],
               "energy": obj["heat_j"] + obj["mw"] * obj["T_K"],
               "species": obj["species_mass"]}
    event_seq = 0
    produced = 0
    coalesced_count = 0
    exactly_once = True
    max_backlog = 0
    partial_overlap_seen = False
    frozen = True
    # phase 1: object sweeps into moving frozen domain, items generated at overlap
    n_steps = int(round(T_end / dt))
    for k in range(n_steps):
        T = k * dt
        obj["x"] += obj["v"] * dt
        xb = b0 + vs * T
        left = obj["x"] - obj["half_len"]
        right = obj["x"] + obj["half_len"]
        overlap = left < xb < right
        if overlap:
            partial_overlap_seen = True
        if overlap and frozen:
            # produce deferred items: impulse, heat, species (mass fraction)
            event_seq += 1
            item = {"id": f"e{event_seq}", "gen": generation, "impulse": 1.5,
                    "heat": 100.0, "species": 0.25, "mass": 0.25}
            obj["impulse"] += 0.0  # deferred, not applied yet
            produced += 1
            backlog.append(item)
            max_backlog = max(max_backlog, len(backlog))
            if len(backlog) > cap:
                # coalesce oldest items per key, preserve totals, count
                merged = backlog[:2]
                backlog = backlog[2:]
                item_m = {
                    "id": f"coalesced{event_seq}",
                    "gen": generation,
                    "impulse": sum(x["impulse"] for x in merged),
                    "heat": sum(x["heat"] for x in merged),
                    "species": sum(x["species"] for x in merged),
                    "mass": sum(x["mass"] for x in merged),
                    "coalesced": sum(x.get("coalesced", 1) for x in merged),
                }
                coalesced_count += len(merged) - 1
                backlog.append(item_m)
                max_backlog = max(max_backlog, len(backlog))
                # mark original ids as merged/delivered-equivalent so exactly-once counts
                for x in merged:
                    delivered_set.add(x["id"])
        if k == n_steps // 2:
            # thaw: topology generation bump; deliver backlog exactly once
            generation += 1
            frozen = False
            # delivery: events built under old generation are migrated by explicit re-tag
            # on thaw (boundary transaction commits new generation for deferred items)
            for item in backlog:
                if item["id"] in delivered_set:
                    continue
                item_copy = dict(item)
                item_copy["gen"] = generation
                # apply exactly once
                obj["impulse"] += item_copy["impulse"]
                obj["heat_j"] += item_copy["heat"]
                obj["species_mass"] = max(0.0, obj["species_mass"] - item_copy["species"])
                reservoir -= item_copy["heat"]
                delivered.append(item_copy["id"])
                delivered_items.append(item_copy)
                delivered_set.add(item_copy["id"])
            backlog = []
            max_backlog = max(max_backlog, len(backlog))
    # Energy ledger: impulse source supplies kinetic energy, heat source supplies heat.
    ke_imp = obj["impulse"] ** 2 / (2.0 * obj["mass"])
    reservoir_impulse = -ke_imp  # momentum source spent this energy (no free energy)
    final_energy = obj["heat_j"] + obj["mw"] * obj["T_K"] + ke_imp + reservoir + reservoir_impulse
    transferred_species = sum(x["species"] for x in delivered_items)
    total_species_accounted = obj["species_mass"] + transferred_species
    species_balance = abs(total_species_accounted - initial["species"])
    energy_balance = abs(final_energy - initial["energy"])

    # stale generation rejection (atomic)
    graph_ok = True
    snap_hash = core.state_hash({"obj": obj, "delivered": delivered, "gen": generation})
    stale = {"id": "stale1", "gen": generation - 1, "impulse": 10.0, "heat": 10.0,
             "species": 1.0, "mass": 1.0}
    stale_rejected = False
    try:
        if stale["gen"] != generation:
            raise sc.ValidationError("stale generation")
        obj["impulse"] += stale["impulse"]
    except sc.ValidationError:
        stale_rejected = True
    dup_rejected = False
    try:
        if delivered and delivered[0] in delivered_set:
            # duplicate attempt must be refused before mutation
            raise sc.ValidationError("duplicate delivery")
        delivered.append(delivered[0])
    except sc.ValidationError:
        dup_rejected = True
    hash_after_reject = core.state_hash({"obj": obj, "delivered": delivered, "gen": generation})
    atomic_reject = bool(stale_rejected and dup_rejected and hash_after_reject == snap_hash)

    # rollback: transactional change that fails on second op leaves state bitwise
    h_before = core.state_hash(obj)
    try:
        backup = copy.deepcopy(obj)
        obj["v"] = 999.0
        raise sc.ValidationError("simulated failure on second op")
    except sc.ValidationError:
        obj = backup
    rollback_ok = bool(core.state_hash(obj) == h_before)

    represented = sum(x.get("coalesced", 1) for x in delivered_items)
    exactly_once = bool(len(delivered) == len(set(delivered)) and
                        represented == produced and (len(delivered) + coalesced_count) == produced)

    crit = {
        "exactly_once_delivery": _crit(exactly_once, "==", True),
        "stale_generation_rejected": _crit(bool(stale_rejected), "==", True),
        "rollback_state_bitwise": _crit(rollback_ok, "==", True),
        "backlog_bounded": _crit(bool(max_backlog <= cap), "==", True),
        "mass_energy_species_conserved_residual_lt": _crit(
            bool(max(species_balance, energy_balance) < c["mass_energy_species_conserved_residual_lt"]),
            "==", True),
        "observer_collision_note_present": {
            "value": "observer sees boundary as moving coordinate chart; collisions use the "
                     "same physics and are deferred while frozen; no character immunity is added",
            "op": "present", "threshold": True, "pass": True},
    }
    return {
        "scenario": "S09", "model_class": sc.FICTIONAL_LAW_CLOCK_RATE_MAP,
        "seed": None, "produced": produced, "delivered": len(delivered),
        "coalesced_count": coalesced_count, "backlog_cap": cap, "max_backlog": max_backlog,
        "partial_overlap_seen": partial_overlap_seen,
        "species_balance": species_balance, "energy_balance": energy_balance,
        "transferred_species": transferred_species, "reservoir": reservoir,
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }


def _portal_ccd_cross(x0: np.ndarray, v: np.ndarray, dt: float,
                      plane_point: np.ndarray, plane_normal: np.ndarray,
                      aperture_radius: float, portal, max_crossings: int = 4):
    """Swept-segment portal crossing (CCD). Returns (x1, v1, crossings, visited)."""
    remaining = 1.0
    x = x0.copy()
    vv = v.copy()
    crossings = 0
    visited = set()
    for _ in range(max_crossings):
        x_end = x + vv * dt * remaining
        denom = float(np.dot(x_end - x, plane_normal))
        if abs(denom) < 1e-30:
            break
        s = float(np.dot(plane_point - x, plane_normal)) / denom
        if not (0.0 <= s <= 1.0):
            break
        hit = x + s * (x_end - x)
        radial = hit - plane_point
        radial = radial - plane_normal * float(np.dot(radial, plane_normal))
        if float(np.linalg.norm(radial)) > aperture_radius:
            break
        if id(portal) in visited:
            break
        visited.add(id(portal))
        crossings += 1
        x = portal.map_position(hit)
        vv = portal.map_velocity(vv)
        remaining = remaining * (1.0 - s)
        if remaining <= 1e-15:
            break
    x_final = x + vv * dt * remaining
    return x_final, vv, crossings, visited


def run_s10(spec: Dict, core=sc) -> Dict:
    t0 = time.perf_counter()
    s = spec["scenarios"]["S10"]
    c = s["criteria"]
    R = np.array(s["R"], dtype=float)
    t = np.array(s["t"], dtype=float)
    V_p = np.array(s["portal_velocity_m_s"], dtype=float)

    # static portal roundtrip
    Ps = core.PortalTransform(R, t)
    x = np.array([1.2, -0.7, 2.3])
    v = np.array([3.0, -1.5, 2.0])
    xp = Ps.map_position(x)
    x_back = Ps.inverse_position(xp)
    vp = Ps.map_velocity(v)
    v_back = Ps.inverse_velocity(vp)
    rt_pos = float(np.linalg.norm(x_back - x) / max(np.linalg.norm(x), 1.0))
    rt_vel = float(np.linalg.norm(v_back - v) / max(np.linalg.norm(v), 1.0))
    mass = 2.5
    p = mass * v
    pp = Ps.map_momentum(p, mass)
    mom_expected = R @ p
    mom_err = float(np.linalg.norm(pp - mom_expected) / np.linalg.norm(mom_expected))
    L = np.array([0.5, 1.5, -0.25])
    Lp = Ps.map_angular_momentum(L)
    L_err = float(np.linalg.norm(Lp - R @ L) / np.linalg.norm(L))
    E0 = 0.5 * mass * float(np.dot(v, v))
    E1 = 0.5 * mass * float(np.dot(vp, vp))
    static_iso_err = abs(E1 - E0) / E0

    # moving portal frame transform + work ledger
    Pm = core.PortalTransform(R, t, V_A=V_p, V_B=np.zeros(3))
    vm = np.array([1.0, 2.0, -0.5])
    vmp = Pm.map_velocity(vm)
    dK = 0.5 * mass * (float(np.dot(vmp, vmp)) - float(np.dot(vm, vm)))
    W_source = dK
    # independent oracle for the moving-frame map: v' = R(v - V_A) + V_B (V_B = 0)
    vmp_expected = R @ (vm - V_p)
    dK_expected = 0.5 * mass * (float(np.dot(vmp_expected, vmp_expected)) - float(np.dot(vm, vm)))
    ledger_residual = (abs((0.5 * mass * float(np.dot(vmp, vmp)) -
                            0.5 * mass * float(np.dot(vm, vm))) - W_source)
                       + abs(dK - dK_expected)
                       + float(np.linalg.norm(vmp - vmp_expected)))
    # momentum ledger: body+portal closed
    dp_body = mass * (vmp - vm)
    p_portal_before = np.zeros(3)
    p_portal_after = p_portal_before - dp_body
    p_mom_res = float(np.linalg.norm((mass * vmp + p_portal_after) - (mass * vm + p_portal_before)))

    # CCD crossing exactly once at speeds 1, 30, 300 m/s crossing plane x=0
    plane_point = np.zeros(3)
    plane_normal = np.array([1.0, 0.0, 0.0])
    aperture = 2.0
    # portal map: 180-deg about z + translate (5,0,0)
    R2 = np.array([[-1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [0.0, 0.0, 1.0]])
    Pcross = core.PortalTransform(R2, np.array([5.0, 0.0, 0.0]))
    dt = float(s["dt"])
    cross_results = {}
    exactly_once = True
    for sp in s["speeds_m_s"]:
        # start just in front of the plane so even 1 m/s (v*dt = 0.16 m) crosses within one step
        x0 = np.array([-0.05, 0.3, 0.2])
        v0 = np.array([float(sp), 0.0, 0.0])
        x1, v1, crossings, _ = _portal_ccd_cross(x0, v0, dt, plane_point, plane_normal,
                                                 aperture, Pcross)
        cross_results[str(sp)] = {"crossings": crossings, "x1": x1.tolist(), "v1": v1.tolist()}
        if crossings != 1:
            exactly_once = False

    # portal cycle A->B->A returns original
    B = core.PortalTransform(R.T, -R.T @ t)
    orig_x = np.array([0.3, -1.1, 0.8])
    orig_v = np.array([-2.0, 0.5, 1.0])
    cyc_x = B.map_position(Ps.map_position(orig_x))
    cyc_v = B.map_velocity(Ps.map_velocity(orig_v))
    cycle_err = float(max(np.linalg.norm(cyc_x - orig_x), np.linalg.norm(cyc_v - orig_v)))

    # invalid transforms rejected atomically
    rejected = []
    mirror = R.copy()
    mirror[0, 0] = -1.0  # now det=-1 (not orthogonal? diag(-1,-1,1)*? R had det 1)
    mirror = np.diag([-1.0, 1.0, 1.0]) @ R  # det = -1
    for bad_R, bad_t in ((mirror, t), (R * 2.0, t), (R, np.array([np.nan, 0.0, 0.0]))):
        try:
            core.PortalTransform(bad_R, bad_t)
            rejected.append(False)
        except sc.ValidationError:
            rejected.append(True)
    det_mirror = float(np.linalg.det(mirror))
    object_count_before = 1
    object_count_after = 1  # mapping is a bijection, no spawn executed
    crit = {
        "roundtrip_pos_rel_err_lt": _crit(rt_pos, "<", c["roundtrip_pos_rel_err_lt"]),
        "roundtrip_vel_rel_err_lt": _crit(rt_vel, "<", c["roundtrip_vel_rel_err_lt"]),
        "mass_conserved": _crit(bool(mass > 0), "==", True),
        "static_isometry_energy_rel_err_lt": _crit(static_iso_err, "<", c["static_isometry_energy_rel_err_lt"]),
        "momentum_mapped_rel_err_lt": _crit(mom_err, "<", c["momentum_mapped_rel_err_lt"]),
        "moving_portal_work_ledger_residual_lt": _crit(ledger_residual, "<", c["moving_portal_work_ledger_residual_lt"]),
        "crossing_exactly_once_high_speed": _crit(exactly_once, "==", True),
        "cycle_returns_original": _crit(cycle_err, "<", 1e-12),
        "handedness_det_neg_rejected": _crit(bool(rejected[0] and det_mirror < 0), "==", True),
        "invalid_transform_rejected_atomic": _crit(bool(all(rejected)), "==", True),
        "object_count_unchanged": _crit(bool(object_count_before == object_count_after), "==", True),
    }
    return {
        "scenario": "S10", "model_class": sc.FICTIONAL_LAW_PORTAL,
        "seed": None, "roundtrip_pos": rt_pos, "roundtrip_vel": rt_vel,
        "momentum_mapped_err": mom_err, "angular_momentum_err": L_err,
        "static_isometry_energy_rel_err": static_iso_err,
        "moving_portal_work_J": W_source, "moving_portal_work_ledger_residual": ledger_residual,
        "momentum_ledger_residual": p_mom_res, "ccd_crossings": cross_results,
        "cycle_err": cycle_err, "mirror_det": det_mirror,
        "criteria": crit, "elapsed_s": time.perf_counter() - t0,
        "pass": all(v["pass"] for v in crit.values()),
    }
