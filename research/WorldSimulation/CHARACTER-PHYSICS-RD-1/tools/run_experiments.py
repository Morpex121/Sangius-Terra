"""Run all CHARACTER-PHYSICS-RD-1 offline scenarios and evaluate frozen SPEC criteria.

Usage (from package root or repo root):
  python -B tools/run_experiments.py --out raw/results.json [--spec SPEC.json]
Exit code 0 if all criteria pass, 2 if any criterion fails, 1 on internal error.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import platform
import random
import sys
import time
from pathlib import Path

THIS = Path(__file__).resolve()
PKG = THIS.parent.parent
if str(THIS.parent) not in sys.path:
    sys.path.insert(0, str(THIS.parent))

import cp_model as M  # noqa: E402


def measure_s1():
    L, m, g = 0.8, 1.5, M.G0
    # linear small-angle analytic oracle
    theta0_lin = 0.02
    dt = 1e-3
    duration = 5.0
    traj_lin = M.simulate_pendulum(theta0_lin, 0.0, L, m, dt, duration, g)
    omega = math.sqrt(g / L)
    max_err_lin = max(abs(th - theta0_lin * math.cos(omega * t)) for t, th, _ in traj_lin)
    # period from zero crossing (positive to negative) near T/2
    zero_t = None
    for i in range(1, len(traj_lin)):
        t0, th0, _ = traj_lin[i - 1]
        t1, th1, _ = traj_lin[i]
        if th0 >= 0.0 > th1:
            zero_t = t0 + (t1 - t0) * (th0 / (th0 - th1))
            break
    # theta(t)=theta0*cos(omega*t) crosses zero from + to - at t=T/4, so T=4*zero_t
    period_meas = 4.0 * zero_t if zero_t is not None else float("nan")
    period_analytic = 2.0 * math.pi * math.sqrt(L / g)
    period_rel = abs(period_meas - period_analytic) / period_analytic
    # nonlinear energy drift
    theta0_nl = 1.2
    traj_nl = M.simulate_pendulum(theta0_nl, 0.0, L, m, dt, duration, g)
    e0 = M.pendulum_energy(theta0_nl, 0.0, m, L, g)
    e_vals = [M.pendulum_energy(th, w, m, L, g) for _, th, w in traj_nl]
    energy_rel = max(abs(e - e0) for e in e_vals) / abs(e0)
    # high-resolution oracle dt=1e-5
    dt_hr = 1e-5
    traj_hr = M.simulate_pendulum(theta0_nl, 0.0, L, m, dt_hr, duration, g)
    stride = int(round(dt / dt_hr))
    max_err_hr = max(abs(traj_nl[i][1] - traj_hr[i * stride][1]) for i in range(len(traj_nl)))
    return {
        "max_abs_theta_error_linear_vs_analytic_rad": max_err_lin,
        "period_rel_error_vs_2pi_sqrt_L_over_g": period_rel,
        "nonlinear_energy_relative_drift": energy_rel,
        "nonlinear_state_error_vs_highres_oracle_rad": max_err_hr,
        "period_measured_s": period_meas,
        "period_analytic_s": period_analytic,
        "e0_J": e0,
    }


def measure_s2():
    m1, m2, l1, l2, g = 1.2, 0.8, 0.45, 0.35, M.G0
    y0 = (1.1, 0.0, 0.4, 0.0)
    dt = 1e-3
    duration = 3.0
    params = {"m1": m1, "m2": m2, "l1": l1, "l2": l2, "g": g}
    traj_closed = M.simulate_double(M.double_pendulum_rhs_closed, y0, params, dt, duration)
    traj_lagr = M.simulate_double(M.double_pendulum_rhs_lagrangian, y0, params, dt, duration)
    max_state_err_lagr = max(
        max(abs(a[i] - b[i]) for i in range(4)) for a, b in zip(traj_closed, traj_lagr)
    )
    dt_hr = 1e-5
    traj_hr = M.simulate_double(M.double_pendulum_rhs_closed, y0, params, dt_hr, duration)
    stride = int(round(dt / dt_hr))
    max_state_err_hr = max(
        max(abs(traj_closed[i][j] - traj_hr[i * stride][j]) for j in range(4))
        for i in range(len(traj_closed))
    )
    e0 = M.double_pendulum_energy(y0, m1, m2, l1, l2, g)
    e_vals = [M.double_pendulum_energy(y, m1, m2, l1, l2, g) for y in traj_closed]
    energy_rel = max(abs(e - e0) for e in e_vals) / max(1e-12, abs(e0))
    # static limb: start away from target so PD transient must reject the offset
    sm1, sm2, sl1, sl2 = 2.0, 1.5, 0.4, 0.35
    th1_des, th2_des = -0.35, 0.6
    static_res = M.simulate_static_limb(th1_des, th2_des, sm1, sm2, sl1, sl2, g=g,
                                        initial_offset=(0.15, -0.10))
    tau1_an, tau2_an = M.static_limb_torques(th1_des, th2_des, sm1, sm2, sl1, sl2, g)
    final_angle_err = max(abs(static_res["theta1"] - th1_des), abs(static_res["theta2"] - th2_des))
    return {
        "double_pendulum_state_error_vs_independent_lagrangian_rad": max_state_err_lagr,
        "double_pendulum_state_error_vs_highres_rad": max_state_err_hr,
        "double_pendulum_energy_relative_drift": energy_rel,
        "static_hold_torque_error_shoulder_Nm": abs(static_res["tau1_final"] - tau1_an),
        "static_hold_torque_error_elbow_Nm": abs(static_res["tau2_final"] - tau2_an),
        "static_hold_angle_error_rad": final_angle_err,
        "_ik": _measure_ik(sl1, sl2),
        "_static": {"final_theta1": static_res["theta1"], "final_theta2": static_res["theta2"],
                    "max_transient_angle_error_rad": static_res["max_angle_error"],
                    "initial_offset": [0.15, -0.10], "tau1_final": static_res["tau1_final"],
                    "tau2_final": static_res["tau2_final"], "tau1_analytic": tau1_an,
                    "tau2_analytic": tau2_an},
    }


def _measure_ik(l1=0.4, l2=0.35):
    # 8 distinct targets: 4 generic reachable, 1 boundary/singular, 2 genuinely unreachable
    # (far radius 0.9 > l1+l2=0.75; near radius 0.01 < |l1-l2|=0.05), 1 arbitrary reachable
    targets = [(0.3, 0.2), (-0.2, 0.4), (0.0, 0.5), (0.1, -0.3),
               (l1 + l2, 0.0), (0.6, 0.3), (0.9, 0.0), (0.01, 0.0)]
    assert len(set(targets)) == 8
    max_reach_err = 0.0
    max_clamp_err = 0.0
    singular_any = False
    clamped_count = 0
    details = []
    for x, y in targets:
        r = math.hypot(x, y)
        res = M.analytic_ik_2link(x, y, l1, l2)
        details.append({"target": [x, y], "res": res})
        if res["singular"]:
            singular_any = True
        if res["clamped"]:
            clamped_count += 1
        if res["reachable"] and not res["clamped"]:
            err = math.hypot(res["x_eff"] - x, res["y_eff"] - y)
            max_reach_err = max(max_reach_err, err)
        if res["clamped"]:
            r_eff = math.hypot(res["x_eff"], res["y_eff"])
            expected_eff = min(max(r, abs(l1 - l2)), l1 + l2)
            max_clamp_err = max(max_clamp_err, abs(r_eff - expected_eff))
    assert clamped_count == 2
    return {
        "ik_reachable_max_position_error_m": max_reach_err,
        "ik_unreachable_clamped_residual_error_m": max_clamp_err,
        "ik_singular_flagged": singular_any,
        "details": details,
        "clamped_count": clamped_count,
    }


def measure_s3():
    masses = [0.2, 1.0, 5.0, 20.0]
    dts = [1.0 / 240.0, 1.0 / 120.0, 1.0 / 60.0, 1.0 / 30.0]
    L = 0.3
    wn, zeta = 20.0, 0.7
    theta0 = 0.5
    duration = 4.0
    trajectories = {}
    all_bounded = True
    max_final = 0.0
    max_mass_diff = 0.0
    for dt in dts:
        per_mass = {}
        for m in masses:
            J = m * L * L
            Kp = J * wn * wn
            Kd = 2.0 * zeta * J * wn
            res = M.simulate_pd_joint(theta0, 0.0, J, Kp, Kd, dt, duration)
            per_mass[m] = res
            if res["max_abs_theta"] > theta0 + 1e-12 or res["diverged"]:
                all_bounded = False
            max_final = max(max_final, res["final_abs_theta"])
        base = per_mass[masses[0]]
        for m in masses[1:]:
            r = per_mass[m]
            max_mass_diff = max(max_mass_diff, abs(r["theta"] - base["theta"]),
                                abs(r["omega"] - base["omega"]))
        trajectories[str(dt)] = {str(m): per_mass[m] for m in masses}
    # dt=0.25 must diverge
    J = 1.0 * L * L
    r_big = M.simulate_pd_joint(theta0, 0.0, J, J * wn * wn, 2.0 * zeta * J * wn, 0.25, duration)
    # fixed gains tuned for J=1
    Kp_fix, Kd_fix = 400.0, 28.0
    r_j20 = M.simulate_pd_joint(theta0, 0.0, 20.0, Kp_fix, Kd_fix, 1.0 / 60.0, 1.0)
    r_j1 = M.simulate_pd_joint(theta0, 0.0, 1.0, Kp_fix, Kd_fix, 1.0 / 60.0, 1.0)
    spread = abs(r_j20["max_abs_theta"] - r_j1["max_abs_theta"])
    spread = max(spread, abs(r_j20["theta"] - r_j1["theta"]))
    r_low = M.simulate_pd_joint(theta0, 0.0, 0.2, Kp_fix, Kd_fix, 1.0 / 60.0, 1.0)
    # zero damping
    r_zero = M.simulate_pd_joint(theta0, 0.0, J, J * wn * wn, 0.0, 1.0 / 60.0, duration)
    return {
        "nominal_grid_max_abs_theta_never_exceeds_initial": all_bounded,
        "nominal_grid_final_abs_theta_rad": max_final,
        "nominal_grid_max_mass_response_difference_rad": max_mass_diff,
        "dt_0_25_nominal_diverges": bool(r_big["diverged"]),
        "fixed_gain_mass_response_spread_rad": spread,
        "fixed_gain_low_mass_dt_1_60_unstable": bool(r_low["diverged"]),
        "zero_damping_final_theta_abs_rad": r_zero["final_abs_theta"],
        "_details": {
            "r_big": r_big, "r_j20": r_j20, "r_j1": r_j1, "r_low": r_low, "r_zero": r_zero,
        },
    }


def measure_s4():
    m1, m2 = 70.0, 15.0
    max_mom = 0.0
    max_en = 0.0
    cases = []
    for e in [0.0, 0.2, 0.5, 1.0]:
        c = M.collision_1d(m1, m2, 6.0, 0.0, e)
        max_mom = max(max_mom, c["momentum_error"])
        max_en = max(max_en, c["energy_change_error"])
        c["e"] = e
        cases.append(c)
    eq = M.collision_1d(70.0, 70.0, 6.0, 0.0, 1.0)
    eq_err = max(abs(eq["v1"] - 0.0), abs(eq["v2"] - 6.0))
    oc_rest = M.offcenter_impulse_ledger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0)
    oc_moving = M.offcenter_impulse_ledger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0,
                                           vx=1.2, vy=-0.4, omega=0.5)
    return {
        "collision_momentum_error_kg_m_s": max_mom,
        "collision_energy_change_error_J": max_en,
        "equal_mass_elastic_velocity_exchange_error_m_s": eq_err,
        "offcenter_linear_momentum_error_kg_m_s": max(oc_rest["linear_momentum_error"], oc_moving["linear_momentum_error"]),
        "offcenter_angular_momentum_error_kg_m2_s": max(oc_rest["angular_momentum_error"], oc_moving["angular_momentum_error"]),
        "offcenter_energy_ledger_error_J": max(oc_rest["energy_ledger_error"], oc_moving["energy_ledger_error"]),
        "_details": {"collisions": cases, "equal_mass": eq, "offcenter_rest": oc_rest, "offcenter_moving": oc_moving},
    }


def measure_s5():
    m, h, g = 75.0, 0.95, M.G0
    I = m * h * h
    Kp, Kd, tau_max = 25.0 * I, 9.0 * I, 300.0
    dt, duration = 1.0 / 240.0, 4.0
    nominal = M.simulate_balance(m, h, g, Kp, Kd, tau_max, 20.0, dt, duration)
    grid = {}
    all_recover = True
    for Jp in [5.0, 10.0, 20.0]:
        r = M.simulate_balance(m, h, g, Kp, Kd, tau_max, Jp, dt, duration)
        grid[str(Jp)] = r
        rec = (r["final_abs_theta"] <= 0.01 and r["max_abs_theta"] <= 0.35 and r["min_N"] >= 0.0
               and r["max_friction_ratio"] <= 0.8)
        all_recover = all_recover and rec
    big = M.simulate_balance(m, h, g, Kp, Kd, tau_max, 250.0, dt, duration)
    unrecoverable = not (big["final_abs_theta"] <= 0.01 and big["max_abs_theta"] <= 0.35)
    passive = M.simulate_balance(m, h, g, Kp, Kd, tau_max, 20.0, dt, duration, passive=True)
    # kinematic candidate: prescribed pose trajectory has no momentum/impulse state
    kin_res = M.simulate_kinematic_push(20.0)
    kin_momentum_error = kin_res["momentum_ledger_error"]
    return {
        "nominal_push_recovers_abs_theta_max_rad": nominal["max_abs_theta"],
        "nominal_push_final_abs_theta_rad_at_4s": nominal["final_abs_theta"],
        "nominal_push_com_horizontal_excursion_m": nominal["com_excursion"],
        "contact_min_normal_force_N": nominal["min_N"],
        "contact_friction_ratio_max": nominal["max_friction_ratio"],
        "accepted_grid_all_recover": all_recover,
        "oversize_push_250_unrecoverable": unrecoverable,
        "passive_falls_abs_theta_at_4s_rad": passive["final_abs_theta"],
        "kinematic_push_momentum_error_kg_m_s": kin_momentum_error,
        "_details": {"nominal": nominal, "grid": grid, "oversize": big, "passive": passive,
                     "kinematic": kin_res},
    }


def measure_s6():
    m = 70.0
    t_s = 0.37
    dt = 1.0 / 240.0
    horizon = 0.1
    good = M.transition_handoff(m, t_s, dt, horizon, naive_zero=False)
    naive = M.transition_handoff(m, t_s, dt, horizon, naive_zero=True)
    bad_pose = M.transition_handoff(m, t_s, dt, horizon, pose_capture_offset=0.1)
    reverse = M.reverse_transition_handoff(m, x_phys=0.25, v_phys=1.0,
                                           clip_start_x=0.25, clip_end_x=0.4)
    bad_rev_pose = M.reverse_transition_handoff(m, x_phys=0.25, v_phys=1.0,
                                                clip_start_x=0.40, clip_end_x=0.4,
                                                missing_pose_capture=True)
    bad_rev_impulse = M.reverse_transition_handoff(m, x_phys=0.25, v_phys=1.0,
                                                   clip_start_x=0.25, clip_end_x=0.4,
                                                   inject_visual_impulse=5.0)
    return {
        "correct_handoff_velocity_jump_m_s": good["velocity_jump"],
        "correct_handoff_position_jump_m": good["position_jump"],
        "correct_handoff_initial_momentum_error_kg_m_s": good["initial_momentum_error"],
        "naive_handoff_velocity_jump_m_s": naive["velocity_jump"],
        "reverse_handoff_visual_position_jump_m": reverse["visual_position_jump"],
        "reverse_handoff_authoritative_momentum_change_kg_m_s": reverse["authoritative_momentum_change"],
        "reverse_handoff_blend_endpoint_error_m": reverse["blend_endpoint_error"],
        "_details": {"good": good, "naive": naive, "bad_pose": bad_pose, "reverse": reverse,
                     "bad_reverse_pose": bad_rev_pose, "bad_reverse_impulse": bad_rev_impulse,
                     "clip_speed_at_switch_m_s": M.clip_v(t_s)},
    }


def measure_s7():
    ug = M.verlet_uniform_gravity(70.0, M.G0, 1e-3, 2.0, v0=0.0, y0=10.0)
    tb = M.verlet_two_body_gravity(70.0, 50.0, 10.0, 1e-3, 10.0)
    dash = M.dash_double_jump_ledger()
    field = M.local_field_ledger()
    return {
        "uniform_gravity_momentum_error_kg_m_s": ug["momentum_error"],
        "uniform_gravity_energy_relative_error": ug["energy_relative_error"],
        "two_body_com_momentum_drift_kg_m_s": tb["com_momentum_drift"],
        "two_body_energy_relative_drift": tb["energy_relative_drift"],
        "dash_impulse_momentum_error_kg_m_s": dash["dash_momentum_error"],
        "dash_energy_ledger_error_J": dash["dash_energy_ledger_error"],
        "recoil_total_momentum_error_kg_m_s": dash["recoil_total_momentum_error"],
        "dashes_allowed_in_air_episode": dash["dashes_allowed"],
        "air_jumps_allowed_in_air_episode": dash["air_jumps_allowed"],
        "third_dash_and_jump_refused_by_count": dash["third_refused_count"] == 2,
        "stamina_resource_present": dash["stamina_resource_present"],
        "local_field_ledger_momentum_error_kg_m_s": field["momentum_change"],
        "_details": {"uniform_gravity": ug, "two_body": tb, "dash": dash, "local_field": field,
                     "relative_accel_error": tb.get("relative_accel_error")},
    }


def measure_s8():
    contacts = {}
    max_pen = 0.0
    max_force_err = 0.0
    max_speed = 0.0
    for dt in [1.0 / 60.0, 1.0 / 120.0, 1.0 / 240.0]:
        c = M.simulate_contact_1d_tracked(dt=dt)
        contacts[str(dt)] = c
        max_pen = max(max_pen, c["max_penetration"])
        max_force_err = max(max_force_err, c["resting_normal_relative_error"])
        max_speed = max(max_speed, c["resting_speed_rms"])
    rng = random.Random(M.SEED)
    speeds = [rng.uniform(1.0, 100.0) for _ in range(40)]
    tun = M.tunneling_run(speeds)
    lim = M.joint_limit_run(clamp=True)
    mut = M.joint_limit_run(clamp=False)
    return {
        "contact_max_penetration_m": max_pen,
        "contact_resting_normal_force_relative_error": max_force_err,
        "contact_resting_speed_rms_m_s": max_speed,
        "tunnel_swept_missed_count": tun["swept_missed"],
        "tunnel_naive_missed_count": tun["naive_missed"],
        "joint_limit_max_exceedance_rad": max(0.0, lim["max_abs_theta"] - math.pi / 2.0),
        "joint_limit_impulse_nonnegative": lim["limit_impulse"] >= 0.0 and lim["limit_impulse"] > 0.0,
        "joint_limit_mutation_violates_limit": mut["max_abs_theta"] > math.pi / 2.0 + 1e-3,
        "_details": {"contacts": contacts, "tunneling": tun, "limit": lim, "mutation": mut,
                     "speeds": speeds},
    }


def measure_s9():
    measurements = {}
    t_by_n = {}
    for n in [1, 10, 50]:
        res = M.measure_cost(n)
        measurements[str(n)] = res
        t_by_n[n] = res["per_step_ms_p50"]
    exponent = math.log(t_by_n[50] / t_by_n[1]) / math.log(50.0)
    h1 = M.state_hash(M.cost_simulate(10))
    h2 = M.state_hash(M.cost_simulate(10))
    all_fin = all(math.isfinite(v) for res in measurements.values()
                  for v in [res["per_step_ms_p50"], res["per_step_ms_p95"], res["tracemalloc_peak_bytes"]])
    return {
        "scaling_exponent_p50_1_to_50": exponent,
        "deterministic_state_hash_equal": h1 == h2,
        "all_measurements_finite": all_fin,
        "_details": {"measurements": measurements, "state_hash_10": h1},
    }


def measure_s10():
    wall = M.wall_run()
    kin = M.wall_kinematic_ledger_check()
    rng = random.Random(M.SEED)
    seeds = [1.2, 1.4, math.pi / 2.0]
    recovery_runs = []
    passive_runs = []
    all_standing = True
    max_pen = 0.0
    max_final_theta = 0.0
    for th0 in seeds:
        w0 = rng.uniform(-0.1, 0.1)
        r = M.recovery_run(th0, w0)
        recovery_runs.append({"theta0": th0, "omega0": w0, **r})
        all_standing = all_standing and r["reached_standing"]
        max_pen = max(max_pen, r["max_penetration"])
        max_final_theta = max(max_final_theta, r["final_abs_theta"])
        p = M.recovery_run(th0, w0, passive=True)
        passive_runs.append({"theta0": th0, "omega0": w0, **p})
    passive_ok = all(p["stays_lying"] for p in passive_runs)
    return {
        "wall_max_penetration_m": wall["max_penetration"],
        "wall_contact_normal_force_positive": wall["contact_normal_positive"],
        "wall_friction_ratio_max": wall["friction_ratio_max"],
        "wall_height_gain_m": wall["height_gain"],
        "wall_detach_no_penetration": wall["detach_penetration"] <= 1e-4,
        "wall_kinematic_zero_reaction_fails_ledger": kin["ledger_error"] >= 1.0,
        "recovery_all_runs_reach_standing": all_standing,
        "recovery_max_ground_penetration_m": max_pen,
        "recovery_final_abs_theta_rad": max_final_theta,
        "recovery_passive_stays_lying": passive_ok,
        "_details": {"wall": wall, "wall_kinematic": kin, "recovery": recovery_runs,
                     "passive": passive_runs},
    }


def measure_s11(s1, s3, s5, s6, s8, s10, s7):
    # Ten deliberate mutations/negative controls; each must be detected by its invariant check.
    m9_err = abs(s4_energy_mismatch())
    m10 = M.dash_without_source_ledger()
    detections = {
        "m1_fixed_gain_mass_normalization": s3["fixed_gain_mass_response_spread_rad"] >= 0.05,
        "m2_zero_damping_settle": s3["zero_damping_final_theta_abs_rad"] >= 0.05,
        "m3_pd_dt_0_25": s3["dt_0_25_nominal_diverges"],
        "m4_naive_zero_velocity_handoff": s6["naive_handoff_velocity_jump_m_s"] >= 1.0,
        "m5_naive_discrete_collision": s8["tunnel_naive_missed_count"] >= 10,
        "m6_joint_no_limit_clamp": s8["joint_limit_mutation_violates_limit"],
        "m7_kinematic_ignores_push": s5["kinematic_push_momentum_error_kg_m_s"] >= 1.0,
        "m8_passive_balance_no_recovery": s5["passive_falls_abs_theta_at_4s_rad"] >= 0.5,
        "m9_impact_without_energy_ledger": m9_err > 1e-9,
        "m10_dash_without_explicit_source_event": m10["momentum_ledger_error"] > 1e-9,
    }
    detected = sum(1 for v in detections.values() if v)
    return {"mutations_detected": detected, "mutations_total": len(detections),
            "_details": {"detections": detections, "m9_energy_ledger_error_J": m9_err,
                         "m10_dash_without_source": m10}}


def s4_energy_mismatch():
    # impact energy ledger omitted: predicts zero loss while inelastic impact loses energy
    c = M.collision_1d(70.0, 15.0, 6.0, 0.0, 0.0)
    measured_loss = c["ke_loss_measured"]
    ledger_loss_without_energy_term = 0.0
    return ledger_loss_without_energy_term - measured_loss


def evaluate_criteria(spec, scenario_id, metrics):
    scenario = next(s for s in spec["scenarios"] if s["id"] == scenario_id)
    results = []
    ok_all = True
    for crit in scenario["criteria"]:
        key = crit["metric"]
        op = crit["op"]
        target = crit["value"]
        actual = metrics.get(key)
        if actual is None:
            ok = False
            actual = None
        elif isinstance(target, bool):
            ok = (bool(actual) is target) if op == "==" else False
        else:
            if isinstance(actual, bool):
                actual = 1.0 if actual else 0.0
            if op == "<=":
                ok = actual <= target
            elif op == ">=":
                ok = actual >= target
            elif op == "==":
                ok = abs(actual - target) <= 1e-12
            else:
                ok = False
        results.append({"metric": key, "op": op, "target": target, "actual": actual, "pass": bool(ok)})
        ok_all = ok_all and ok
    return {"scenario": scenario_id, "pass": ok_all, "criteria": results}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(PKG / "raw" / "results.json"))
    ap.add_argument("--spec", default=str(PKG / "SPEC.json"))
    args = ap.parse_args()
    spec = json.loads(Path(args.spec).read_text(encoding="utf-8"))
    t_start = time.perf_counter()
    raw = {}
    raw["S1_PENDULUM"] = measure_s1()
    raw["S2_TWO_LINK"] = measure_s2()
    raw["S3_PD_STABILITY"] = measure_s3()
    raw["S4_IMPACT"] = measure_s4()
    raw["S5_BALANCE"] = measure_s5()
    raw["S6_TRANSITION"] = measure_s6()
    raw["S7_LOCAL_GRAVITY_DASH"] = measure_s7()
    raw["S8_CONTACT_TUNNEL_LIMITS"] = measure_s8()
    raw["S9_COST"] = measure_s9()
    raw["S10_WALL_RECOVERY"] = measure_s10()
    raw["S11_MUTATIONS"] = measure_s11(raw["S1_PENDULUM"], raw["S3_PD_STABILITY"], raw["S5_BALANCE"],
                                       raw["S6_TRANSITION"], raw["S8_CONTACT_TUNNEL_LIMITS"],
                                       raw["S10_WALL_RECOVERY"], raw["S7_LOCAL_GRAVITY_DASH"])
    # explode nested ik metrics for S2 criteria
    if "_ik" in raw["S2_TWO_LINK"]:
        raw["S2_TWO_LINK"].update(raw["S2_TWO_LINK"].pop("_ik"))
    evaluations = {}
    for sid in ["S1_PENDULUM", "S2_TWO_LINK", "S3_PD_STABILITY", "S4_IMPACT", "S5_BALANCE",
                "S6_TRANSITION", "S7_LOCAL_GRAVITY_DASH", "S8_CONTACT_TUNNEL_LIMITS",
                "S9_COST", "S10_WALL_RECOVERY", "S11_MUTATIONS"]:
        evaluations[sid] = evaluate_criteria(spec, sid, raw[sid])
    all_pass = all(e["pass"] for e in evaluations.values())
    out = {
        "gate": "CHARACTER-PHYSICS-RD-1/C",
        "spec_version": spec["version"],
        "spec_sha256": hashlib.sha256(Path(args.spec).read_bytes()).hexdigest(),
        "environment": {
            "python": sys.version.split()[0],
            "platform": platform.platform(),
            "machine": platform.machine(),
            "processor": platform.processor(),
        },
        "elapsed_s": time.perf_counter() - t_start,
        "all_pass": all_pass,
        "evaluations": evaluations,
        "raw": raw,
    }
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(out, ensure_ascii=False, indent=2, sort_keys=False) + "\n", encoding="utf-8")
    for sid, ev in evaluations.items():
        print(f"{sid}: {'PASS' if ev['pass'] else 'FAIL'}")
        for c in ev["criteria"]:
            if not c["pass"]:
                print(f"  FAIL {c['metric']}: actual={c['actual']} target={c['op']} {c['target']}")
    print("ALL_PASS" if all_pass else "SOME_FAIL")
    return 0 if all_pass else 2


if __name__ == "__main__":
    raise SystemExit(main())
