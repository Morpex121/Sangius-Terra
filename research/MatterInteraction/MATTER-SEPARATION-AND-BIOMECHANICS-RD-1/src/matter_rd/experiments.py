"""F01-F13 orchestration and criteria evaluation against frozen SPEC V1."""
import math
import numpy as np
from scipy.spatial import ConvexHull

from .common import Lcg, crit, ok_status, sha256_hex
from . import mechanics, connectivity, geometry as geo, topology, thermal, functional, handoff, wms, contact, fracture, scaling


def hull_volume(poly):
    pts = np.array(poly.verts, dtype=float)
    return float(ConvexHull(pts).volume)


def run_f01_eval():
    data = mechanics.run_f01()
    crits = []
    max_u = max(v["u_rel_err"] for v in data["affine"].values())
    max_s = max(v["stress_rel_err"] for v in data["affine"].values())
    crits.append(crit("F01.affine_u", max_u, "<=", 1e-10))
    crits.append(crit("F01.affine_stress", max_s, "<=", 1e-8))
    tip_err = max(v["rel_err"] for v in data["uniaxial"].values())
    crits.append(crit("F01.uniaxial_tip", tip_err, "<=", 1e-8))
    crits.append(crit("F01.rigid_energy", data["rigid_rotation_energy_ratio"], "<=", 1e-12))
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f02_eval():
    data = mechanics.run_f02()
    crits = [
        crit("F02.P_NH_fd", max(data["fd_P_NH_rel"]), "<=", 1e-6),
        crit("F02.P_fiber_fd", max(data["fd_P_fiber_rel"]), "<=", 1e-6),
        crit("F02.objectivity", max(data["objectivity_rel"]), "<=", 1e-10),
        crit("F02.incompressible_lateral", data["incompressible"]["lambda_lat_rel_err"], "<=", 1e-3),
        crit("F02.incompressible_stress", data["incompressible"]["stress_rel_err"], "<=", 1e-3),
        crit("F02.incompressible_J", data["incompressible"]["J_minus_1"], "<=", 1e-2),
        crit("F02.isochoric_independent_of_lambda", data["isochoric_energy_diff_over_mu"], "<=", 1e-9),
        crit("F02.anisotropy_positive", data["anisotropy_delta"], ">", 0.0),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f03_eval():
    data = connectivity.run_f03()
    crits = [
        crit("F03.random_match", data["mismatch_vs_full"], "==", 0),
        crit("F03.chain_components", data["chain"]["components"], "==", 2),
        crit("F03.chain_local_work", data["chain"]["local_examined"], "<", 2048),
        crit("F03.union_find_match", data["mismatch_vs_union_find"], "==", 0),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f04_eval():
    crits = []
    cube = geo.cube(1.0)
    # analytic volume
    v_cube = geo.volume(cube)
    rot = (1 / math.sqrt(3), 1 / math.sqrt(3), 1 / math.sqrt(3))
    neg, pos, fail = geo.clip_by_plane(cube, (0, 0, 0), rot)
    cube_ok = fail == "None" and neg is not None and abs(geo.volume(neg) - 0.5) <= 1e-10 and abs(geo.volume(pos) - 0.5) <= 1e-10
    crits.append(crit("F04.cube_half_volume", max(abs(geo.volume(neg) - 0.5), abs(geo.volume(pos) - 0.5)) if neg else 1.0, "<=", 1e-10))
    hv = abs(hull_volume(neg) - 0.5) if neg else 1.0
    # tetra
    tet = geo.tetrahedron(1.0)
    vt = geo.volume(tet)
    h_tet = math.sqrt(2.0 / 3.0)
    n1, p1, f1 = geo.clip_by_plane(tet, (0, 0, 0.5 * h_tet), (0, 0, 1))
    small = min(geo.volume(n1), geo.volume(p1)) if n1 else 0.0
    tetra_err = abs(small / (vt / 8.0) - 1.0)
    crits.append(crit("F04.tetra_ratio", tetra_err, "<=", 1e-10, oracle="analytic"))
    # 20 random planes
    rng = Lcg(20261224)
    sum_res = 0.0
    mom_res = 0.0
    max_hull = hv
    all_closed = (fail == "None")
    ok_planes = 0
    c_cube, v0 = geo.centroid(cube)
    while ok_planes < 20:
        n = (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))
        if sum(x * x for x in n) < 0.05:
            continue
        pt = (rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4))
        a, b, fl = geo.clip_by_plane(cube, pt, n)
        if fl != "None":
            continue
        ok_planes += 1
        va, vb = geo.volume(a), geo.volume(b)
        sum_res = max(sum_res, abs(va + vb - 1.0))
        ca, _ = geo.centroid(a); cb, _ = geo.centroid(b)
        mx = [va * ca[i] + vb * cb[i] for i in range(3)]
        ex = [c_cube[i] for i in range(3)]
        mom_res = max(mom_res, math.sqrt(sum((mx[i] - ex[i]) ** 2 for i in range(3))))
        max_hull = max(max_hull, abs(hull_volume(a) - va) / max(va, 1e-30),
                       abs(hull_volume(b) - vb) / max(vb, 1e-30))
        all_closed = all_closed and geo.is_closed_oriented(a)[0] and geo.is_closed_oriented(b)[0]
    crits.append(crit("F04.active_volume_sum", sum_res, "<=", 1e-10, oracle="self_consistency"))
    crits.append(crit("F04.active_centroid", mom_res, "<=", 1e-10, oracle="self_consistency"))
    crits.append(crit("F04.closed_oriented", bool(all_closed), "==", True, oracle="self_consistency"))
    crits.append(crit("F04.hull_agreement", max_hull, "<=", 1e-9, oracle="independent_numerical"))

    # compound two disjoint boxes cut by y=0.1 plane
    boxes = [geo.cube(0.5, (-0.5, 0, 0)), geo.cube(0.5, (0.5, 0, 0))]
    total = sum(geo.volume(b) for b in boxes)
    a_total = b_total = 0.0
    comp_closed = True
    for bx in boxes:
        na, nb, fl = geo.clip_by_plane(bx, (0, 0.1, 0), (0, 1, 0))
        if fl != "None":
            comp_closed = False
            continue
        a_total += geo.volume(na); b_total += geo.volume(nb)
        comp_closed = comp_closed and geo.is_closed_oriented(na)[0] and geo.is_closed_oriented(nb)[0]
    comp_res = abs(a_total + b_total - total) / total
    crits.append(crit("F04.compound_conservation", comp_res, "<=", 1e-10, oracle="self_consistency"))

    # sequential splits + transaction lineage
    body = topology.MaterialBody(cube, 2500.0, (0, 0, 0), (0, 0, 0), 300.0)
    kids, info, fl = topology.split_with_ledger(body, (0, 0, 0), (1, 0, 0))
    seq_res = 1.0
    seq_closed = False
    line = None
    if kids:
        child = kids[1]
        body2 = topology.MaterialBody(child["poly"], 2500.0, (0, 0, 0), (0, 0, 0), 300.0,
                                      body_id=child["id"], generation=child["generation"])
        gk, ginfo, gfl = topology.split_with_ledger(body2, (0, 0, 0), (0, 0, 1))
        if gk:
            vs = kids[0]["volume"] + sum(g["volume"] for g in gk)
            seq_res = abs(vs - body.volume) / body.volume
            seq_closed = all(geo.is_closed_oriented(g["poly"])[0] for g in gk) and geo.is_closed_oriented(kids[0]["poly"])[0]
            line = ginfo["tx"]
    crits.append(crit("F04.sequential_conservation", seq_res, "<=", 1e-10, oracle="self_consistency"))

    # fail closed cases
    snap = cube.to_dict()
    fails = [
        geo.clip_by_plane(cube, (2.0, 0, 0), (1, 0, 0)),
        geo.clip_by_plane(cube, (0.5, 0.5, 0.5), (1, 1, 1)),
        geo.clip_by_plane(cube, (0.5, 0, 0), (1, 0, 0)),
    ]
    fail_closed = all(r[0] is None and r[1] is None and r[2] in ("NoSplit", "NoSplitDegenerate") for r in fails)
    fail_closed = fail_closed and cube.to_dict() == snap
    crits.append(crit("F04.fail_closed", bool(fail_closed), "==", True, oracle="negative_control"))
    data = {
        "cube_volume": v_cube, "cube_clip": cube_ok, "tetra_volume": vt, "tetra_small": small,
        "random_planes": ok_planes, "sum_res": sum_res, "centroid_res": mom_res,
        "max_hull_rel": max_hull, "compound": {"a": a_total, "b": b_total, "total": total, "rel": comp_res},
        "sequential": {"rel": seq_res, "closed": seq_closed, "lineage": line, "children": [k["id"] for k in kids] if kids else []},
        "fail_closed": fail_closed, "failure_codes": [f[2] for f in fails],
    }
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def rot_matrix(angle, axis):
    ax = np.array(axis, dtype=float)
    ax = ax / np.linalg.norm(ax)
    K = np.array([[0, -ax[2], ax[1]], [ax[2], 0, -ax[0]], [-ax[1], ax[0], 0]])
    return np.eye(3) + math.sin(angle) * K + (1 - math.cos(angle)) * (K @ K)


def run_f05_eval():
    cube = geo.cube(1.0, (0, 0, 0))
    parent = topology.MaterialBody(cube, 2500.0, (1.0, -2.0, 0.5), (0.2, -0.1, 0.3),
                                   temperature_k=320.0, cp_j_per_kg_k=840.0,
                                   composition={"SYN_A": 0.7, "SYN_B": 0.3}, body_id="F05", generation=0)
    kids, info, fl = topology.split_with_ledger(parent, (0.1, 0, 0), (1, 0, 0))
    diag = info.get("diag", {}) if info else {}
    crits = []
    if fl != "None" or not kids:
        crits = [crit("F05.split", 1.0, "<=", 1e-12)]
        return {"status": "FAIL", "criteria": crits, "data": {"failure": fl, "info": info}}
    crits.append(crit("F05.mass", diag["mass_rel"], "<=", 1e-12, oracle="self_consistency"))
    crits.append(crit("F05.p", diag["momentum_residual_kgm_s"], "<=", 1e-9, oracle="analytic"))
    crits.append(crit("F05.L", diag["angular_residual"], "<=", 1e-9, oracle="analytic"))
    crits.append(crit("F05.H", diag["enthalpy_residual_j"] / parent.enthalpy_j, "<=", 1e-12, oracle="analytic"))
    crits.append(crit("F05.composition", diag["composition_residual_kg"], "<=", 1e-12, oracle="analytic"))
    crits.append(crit("F05.inertia", diag["inertia_rel_residual"], "<=", 1e-10, oracle="analytic"))
    # frame invariance
    R = rot_matrix(0.7, (1.0, 2.0, -0.5))
    boost = (3.0, -1.0, 2.0)
    kids_f, info_f, fl_f = topology.split_with_ledger(parent, (0.1, 0, 0), (1, 0, 0), frame=(R, boost))
    df = info_f.get("diag", {}) if info_f else {}
    frame_ok = fl_f == "None" and df.get("mass_rel", 1) <= 1e-11 and df.get("momentum_residual_kgm_s", 1) <= 1e-11 and df.get("angular_residual", 1) <= 1e-11
    crits.append(crit("F05.frame_invariance", 0.0 if frame_ok else 1.0, "<=", 1e-11, oracle="analytic"))
    crits.append(crit("F05.external_work_balance", diag["energy_balance_rel"], "<=", 1e-9, oracle="self_consistency"))
    # bad transfer controls
    _, _, bad1 = topology.transfer_state(parent, [{"poly": kids[0]["poly"], "id": "x0"}, {"poly": kids[1]["poly"], "id": "x1"}], injected="drop_mass")
    _, _, bad2 = topology.transfer_state(parent, [{"poly": kids[0]["poly"], "id": "x0"}, {"poly": kids[1]["poly"], "id": "x1"}], injected="wrong_omega_sign")
    bad_ok = bad1 == "MassMismatch" and bad2 == "AngularMismatch"
    crits.append(crit("F05.bad_transfer_rejected", bool(bad_ok), "==", True, oracle="negative_control"))
    data = {"diag": diag, "frame_diag": df, "children": [{"id": k["id"], "mass": k["mass"], "centre": k["centre"]} for k in kids],
            "tx": info["tx"], "bad_controls": [bad1, bad2]}
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f06_eval():
    data = fracture.run_f06()
    crits = [
        crit("F06.through_crack_all", bool(data["through_crack_all"]), "==", True, oracle="independent_numerical"),
        crit("F06.Gf_deviation", data["max_deviation_from_Gc"], "<=", 0.10, oracle="analytic"),
        crit("F06.Gf_spread", data["spread"], "<=", 0.10, oracle="independent_numerical"),
        crit("F06.no_solver_limit", bool(data["no_solver_limit"]), "==", True, oracle="self_consistency"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f07_eval():
    data = thermal.run_f07()
    c = data["conduction"]; e = data["enthalpy"]; t = data["thermoelastic"]
    crits = [
        crit("F07.conduction_L2", c["L2_rel"], "<=", 1e-4, oracle="analytic"),
        crit("F07.conduction_energy", c["mean_drift_rel"], "<=", 1e-12, oracle="analytic"),
        crit("F07.enthalpy_heater", e["heater_rel_err"], "<=", 1e-12, oracle="analytic"),
        crit("F07.plateau_temp", e["plateau_temp_err"], "<=", 1e-12, oracle="analytic"),
        crit("F07.partial_fraction", e["partial_fraction_err"], "<=", 1e-12, oracle="analytic"),
        crit("F07.cycle_50", e["cycle50_max_residual_J"], "<=", 1e-9, oracle="analytic"),
        crit("F07.ledger_separation", bool(e["ledger_separate"] and e["negative_rejected_unchanged"]), "==", True, oracle="self_consistency"),
        crit("F07.free_expansion", t["dL_rel_err"], "<=", 1e-12, oracle="analytic"),
        crit("F07.constrained_stress", t["sigma_rel_err"], "<=", 1e-12, oracle="analytic"),
        crit("F07.thermoelastic_work", max(t["work_rel_err"], t["energy_closure_rel"]), "<=", 1e-10, oracle="analytic"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f08_eval():
    data = functional.run_f08()
    sl = data["support_loss"]; sn = data["signal_and_necro"]; rs = data["resource"]; nn = data["necromantic_no_support_heal"]
    crits = [
        crit("F08.baseline", bool(data["baseline"]["oracle_match"]), "==", True, oracle="independent_numerical"),
        crit("F08.support_loss_unavailable", bool((not sl["left_available"]) and sl["right_available"] and sl["oracle_match"]), "==", True, oracle="independent_numerical"),
        crit("F08.local_state_preserved", bool(sl["separated_state_preserved"]), "==", True, oracle="self_consistency"),
        crit("F08.no_auto_heal", bool(sl["no_auto_heal_100_ticks"] and nn["no_heal"]), "==", True, oracle="negative_control"),
        crit("F08.signal_loss_only", bool(data["signal_and_necro"]["signal_loss_disables"]), "==", True, oracle="independent_numerical"),
        crit("F08.signal_restore", bool(sn["signal_restore_enables"] and sn["necromantic_intact_structure_ok"] and sn["necromantic_zero_work_disables"]), "==", True, oracle="self_consistency"),
        crit("F08.necromantic_rules", bool(nn["rule_ok"] and nn["left_available"] is False and nn["right_available"] is True), "==", True, oracle="self_consistency"),
        crit("F08.resource_rule", bool(rs["depleted_unavailable"] and rs["resupplied_available"] and rs["oracle_match"]), "==", True, oracle="self_consistency"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f09_eval():
    data = handoff.run_f09()
    cons = data["conservation"]; en = data["energy"]
    crits = [
        crit("F09.conservation", max(cons["max_dp_20cycles"], cons["max_dcom_20cycles"], cons["com_res"], cons["p_res"], cons["angular_res"]), "<=", 1e-10, oracle="self_consistency"),
        crit("F09.lost_energy_reported", bool(en["lost_in_range"]), "==", True, oracle="self_consistency"),
        crit("F09.no_energy_creation", bool(en["no_energy_creation"] and data["high_mode_refusal"]["ok"]), "==", True, oracle="negative_control"),
        crit("F09.functional_preserved", bool(data["functional_preserved"]), "==", True, oracle="self_consistency"),
        crit("F09.invalid_rejected", bool(data["invalid_transitions"]["ok"]), "==", True, oracle="negative_control"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f10_eval():
    data = wms.run_f10()
    crits = [
        crit("F10.duplicate_idempotent", bool(data["duplicate_idempotent"]), "==", True, oracle="negative_control"),
        crit("F10.stale_rejected", bool(data["stale_rejected"]), "==", True, oracle="negative_control"),
        crit("F10.order_commutes", bool(data["order_commutes"]), "==", True, oracle="self_consistency"),
        crit("F10.crash_recovery", bool(data["crash_recovery_ok"]), "==", True, oracle="negative_control"),
        crit("F10.rollback", bool(data["rollback_ok"]), "==", True, oracle="negative_control"),
        crit("F10.lineage", bool(data["lineage_ok"]), "==", True, oracle="self_consistency"),
        crit("F10.invalid_inputs", bool(data["invalid_inputs_ok"]), "==", True, oracle="negative_control"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f11_eval():
    data = contact.run_f11()
    crits = [
        crit("F11.impulse", data["impulse_rel_err"], "<=", 1e-12, oracle="analytic"),
        crit("F11.momentum", data["momentum_residual"], "<=", 1e-12, oracle="analytic"),
        crit("F11.energy", max(data["KE_loss_rel_err"], 0.0 if data["energy_no_creation"] else 1.0), "<=", 1e-12, oracle="analytic"),
        crit("F11.no_double_apply", bool(data["duplicate_rejected"] and data["duplicate_other_side_rejected"]), "==", True, oracle="negative_control"),
        crit("F11.proposal_only", bool(data["proposal_only"] and data["delivery"] == "PROPOSED_ONLY" and not data["runtime_applied"]), "==", True, oracle="self_consistency"),
        crit("F11.invalid_rejected", bool(data["invalid_ok"]), "==", True, oracle="negative_control"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


def run_f12_eval():
    data = scaling.run_f12()
    crits = [
        crit("F12.timing_valid", bool(data["timing_valid"]), "==", True, oracle="self_consistency"),
        crit("F12.memory_growth", bool(data["memory_growth"]), "==", True, oracle="self_consistency"),
        crit("F12.measured_vs_estimated", bool(data["measured_vs_estimated_separated"]), "==", True, oracle="self_consistency"),
    ]
    return {"status": ok_status(crits), "criteria": crits, "data": data}


ALL_EVAL = [
    ("F01", run_f01_eval), ("F02", run_f02_eval), ("F03", run_f03_eval), ("F04", run_f04_eval),
    ("F05", run_f05_eval), ("F06", run_f06_eval), ("F07", run_f07_eval), ("F08", run_f08_eval),
    ("F09", run_f09_eval), ("F10", run_f10_eval), ("F11", run_f11_eval), ("F12", run_f12_eval),
]
