"""F13 real source mutations (textual patch of module source, fresh exec) + negative controls."""
import sys
import types
from pathlib import Path

from . import geometry, topology, thermal, functional, contact, wms, handoff, fracture, connectivity, mechanics
from .common import crit, ok_status

BASE = Path(__file__).resolve().parent


def load_mutated(filename, old, new):
    src = (BASE / filename).read_text(encoding="utf-8")
    count = src.count(old)
    if count != 1:
        raise RuntimeError(f"mutation anchor count={count} in {filename}: {old[:60]!r}")
    mutated = src.replace(old, new, 1)
    name = f"matter_rd._mut_{filename.replace('.', '_')}_{abs(hash((filename, old, new))) & 0xffff:x}"
    mod = types.ModuleType(name)
    mod.__package__ = "matter_rd"
    mod.__file__ = str(BASE / filename) + ":mutated"
    sys.modules[name] = mod
    try:
        exec(compile(mutated, mod.__file__, "exec"), mod.__dict__)
    finally:
        pass
    return mod


def _pred_m01(mod):
    return abs(mod.volume(mod.cube(1.0)) - 1.0) <= 1e-10


def _pred_m02(mod):
    p = topology.MaterialBody(geometry.cube(1.0), 2500.0, (1, 0, 0), (0, 0, 0), 300.0)
    kids, info, fl = mod.split_with_ledger(p, (0.1, 0, 0), (1, 0, 0))
    return fl == "None" and kids is not None and info["diag"]["mass_rel"] <= 1e-12


def _pred_m03(mod):
    p = topology.MaterialBody(geometry.cube(1.0), 2500.0, (1, -2, 0.5), (0.2, -0.1, 0.3), 300.0)
    kids, info, fl = mod.split_with_ledger(p, (0.1, 0, 0), (1, 0, 0))
    return fl == "None" and kids is not None and info["diag"]["angular_residual"] <= 1e-9


def _pred_m04(mod):
    mat = mod.PhaseMaterial()
    b = mod.EnthalpyBody(mat, 1.0, 260.0)
    h_target = mat.h_melt0 + 0.3 * mod.PhaseMaterial().lf
    # build expected fraction from the unmutated analytic definition
    h_start = mat.cp_s * 260.0
    b.add_heat((h_target - h_start) * 1.0)
    T, ph, sf = mat.from_enthalpy(b.h)
    return abs((1.0 - sf) - 0.3) <= 1e-12 and abs(T - mat.tm) <= 1e-12


def _pred_m05(mod):
    org = mod.Organism()
    org.remove_edge(mod.SUPPORT, "core", "left_support")
    av = mod.tick(org)
    return av["left_act"] is False


def _pred_m06(mod):
    data = mod.run_f11()
    return data["KE_loss_rel_err"] <= 1e-12 and data["duplicate_rejected"]


def _pred_m07(mod):
    return mod.run_f10()["stale_rejected"]


def _pred_m08(mod):
    data = mod.run_f09()
    return data["conservation"]["p_res"] <= 1e-10


def _pred_m09(mod):
    r = mod.run_resolution(6, 6, 0.10)
    return abs(r["G_f_nominal_J_per_m2"] - r["E_frac_J"] / r["A_nominal_m2"]) <= 1e-9


def _pred_m10(mod):
    adj, edges = connectivity.chain_graph(16)
    labels, broken, _ = mod.build_and_delete(adj, edges, [7])
    full_lab, _, _ = connectivity.full_components(adj, broken)
    return labels == full_lab


def _pred_m11(mod):
    cube = geometry.cube(1.0)
    a, b, fl = mod.clip_by_plane(cube, (0.5, 0.5, 0.5), (1, 1, 1))
    return fl in ("NoSplit", "NoSplitDegenerate") and a is None and b is None


def _pred_m12(mod):
    data = mod.run_f02()
    return max(data["fd_P_NH_rel"]) <= 1e-6


MUTATIONS = [
    ("M01", "geometry.py", "total += dot(a, cross(v[f[k]], v[f[k + 1]])) / 6.0",
     "total += dot(a, cross(v[f[k]], v[f[k + 1]])) / 6.0 * 0.98", _pred_m01, "volume omits 2% per triangle"),
    ("M02", "topology.py", "mass = parent.density * vol",
     "mass = 0.99 * parent.density * vol", _pred_m02, "state transfer loses 1% mass"),
    ("M03", "topology.py", "v_child = _add(v_parent, _cross(w_parent, r))",
     "v_child = _sub(v_parent, _cross(w_parent, r))", _pred_m03, "angular velocity field sign flipped"),
    ("M04", "thermal.py", "self.h_melt1 = self.h_melt0 + lf",
     "self.h_melt1 = self.h_melt0 + 0.0 * lf", _pred_m04, "latent heat fusion dropped"),
    ("M05", "functional.py",
     "    comp = component_of(node, edges)\n    if \"core\" not in comp:\n        return False\n"
     "    reach, _ = signal_reachable(node, nodes, edges)\n    if not reach:\n        return False\n"
     "    # resource: reservoir must be in the same structural component and have resource\n"
     "    if \"reservoir\" not in comp:\n        return False",
     "    comp = component_of(node, edges)\n"
     "    reach, _ = signal_reachable(node, nodes, edges)\n    if not reach:\n        return False",
     _pred_m05, "ignores structural support and resource connectivity loss"),
    ("M06", "contact.py",
     "    world.bodies[a][\"velocity\"] -= J / ma\n    world.bodies[b][\"velocity\"] += J / mb",
     "    world.bodies[a][\"velocity\"] -= J / ma\n    world.bodies[b][\"velocity\"] += J / mb\n"
     "    world.bodies[a][\"velocity\"] -= J / ma\n    world.bodies[b][\"velocity\"] += J / mb",
     _pred_m06, "applies contact impulse twice"),
    ("M07", "wms.py",
     "        if b[\"generation\"] != gen_expected:\n            return None, EWmsFailure.StaleGeneration\n        Q = event.get(\"Q_j\")",
     "        if False and b[\"generation\"] != gen_expected:\n            return None, EWmsFailure.StaleGeneration\n        Q = event.get(\"Q_j\")",
     _pred_m07, "skips stale generation check"),
    ("M08", "handoff.py", "\"com_vel\": float(np.mean(v)),\n        \"momentum\": float(MASS * np.sum(v)),",
     "\"com_vel\": float(np.mean(v)),\n        \"momentum\": float(0.99 * MASS * np.sum(v)),",
     _pred_m08, "drops 1% momentum on coarsen"),
    ("M09", "fracture.py", "G_f_nom = E_frac / A_NOMINAL",
     "G_f_nom = E_frac / (0.9 * A_NOMINAL)", _pred_m09, "post-hoc fracture area normalization"),
    ("M10", "connectivity.py",
     "    if old in seen:\n        rest = [i for i, l in enumerate(labels) if l == old and i not in seen]\n"
     "        new_label = min(rest)\n        for m in rest:\n            labels[m] = new_label\n"
     "    else:\n        new_label = min(seen)\n        for m in seen:\n            labels[m] = new_label",
     "    if old in seen:\n        new_label = old\n    else:\n        new_label = old",
     _pred_m10, "local component relabel skipped"),
    ("M11", "geometry.py", "if not (has_pos and has_neg):\n        return None, None, EFailure.NoSplit",
     "if not (has_pos and has_neg):\n        return None, None, EFailure.None_", _pred_m11, "accepts no-split/tangent as valid"),
    ("M12", "mechanics.py", "return mu * (F - FinvT) + lam * math.log(J) * FinvT",
     "return mu * (F - FinvT) - lam * math.log(J) * FinvT", _pred_m12, "wrong sign in pressure term"),
]


def run_negative_controls():
    neg = []
    # geometry invalid/zero/degenerate inputs
    a, b, fl = geometry.clip_by_plane(geometry.Poly([], []), (0, 0, 0), (1, 0, 0))
    neg.append({"id": "N01_geometry_invalid", "rejected": fl == "InvalidInput" and a is None})
    bad = geometry.Poly([(0, 0, 0), (float("nan"), 0, 0), (0, 1, 0), (0, 0, 1)],
                        [[0, 1, 2], [0, 2, 3], [0, 3, 1], [1, 3, 2]])
    a, b, fl2 = geometry.clip_by_plane(bad, (0, 0, 0), (1, 0, 0))
    neg.append({"id": "N02_geometry_nan", "rejected": fl2 in ("InvalidInput", "NoSplit", "NoSplitDegenerate", "OpenOutput")})
    # topology: NaN parent / mass drop / no-split rollback
    p = topology.MaterialBody(geometry.cube(1.0), 2500.0, (1, 0, 0), (0, 0, 0), 300.0)
    p.velocity = (float("nan"), 0, 0)
    kids, diag, fl3 = topology.transfer_state(p, [{"poly": geometry.cube(0.5), "id": "x"}])
    neg.append({"id": "N03_topology_nan", "rejected": kids is None and fl3 == "NonFinite"})
    p2 = topology.MaterialBody(geometry.cube(1.0), 2500.0, (1, 0, 0), (0, 0, 0), 300.0)
    snap = p2.snapshot_hash()
    kids, diag, fl4 = topology.split_with_ledger(p2, (2.0, 0, 0), (1, 0, 0))
    neg.append({"id": "N04_topology_nosplit_rollback",
                "rejected": kids is None and diag.get("rolled_back") is True and p2.snapshot_hash() == snap})
    # thermal negative enthalpy
    mat = thermal.PhaseMaterial()
    body = thermal.EnthalpyBody(mat, 1.0, 260.0)
    h0 = body.h
    ok_neg, why = body.add_heat(-1e12)
    neg.append({"id": "N05_thermal_negative_enthalpy",
                "rejected": (not ok_neg) and why == "NegativeEnthalpy" and body.h == h0})
    # wms duplicate/stale/negative mass
    st = wms.new_state()
    ev = {"event_id": "E1", "type": "heat", "body_id": "B0", "generation": 1, "Q_j": -1e12}
    res, fl5 = wms.plan_event(st, ev)  # enthalpy goes negative -> rejected
    neg.append({"id": "N06_wms_negative_energy_rejected", "rejected": res is None and fl5 == "InvalidInput"})
    # contact negative mass / wrong sign impulse
    w = contact.ContactWorld({"a": {"mass": -1.0, "velocity": 2.0}, "b": {"mass": 1.0, "velocity": -2.0}})
    prop, fl6 = contact.make_proposal("X", "a", "b", w.bodies["a"], w.bodies["b"], 0.5)
    neg.append({"id": "N07_contact_negative_mass", "rejected": prop is None and fl6 == "InvalidMass"})
    ok_apply, fl7 = contact.apply_proposal(w, {"event_id": "N", "a": "a", "b": "b", "J": -5.0})
    neg.append({"id": "N08_contact_negative_energy", "rejected": (not ok_apply) and fl7 == "NonFinite"})
    # handoff nan
    phi, w2 = handoff.analytic_modes()
    fine = handoff.fine_state([1, 2, 3, 4, 5, 6, 7, 8], [0] * 8)
    fine["x"][0] = float("nan")
    red, fl8 = handoff.coarsen(fine, phi, w2)
    neg.append({"id": "N09_handoff_nan", "rejected": red is None and fl8 == "NonFinite"})
    return neg


def run_f13_eval():
    results = []
    caught = 0
    for mid, fname, old, new, pred, desc in MUTATIONS:
        rec = {"id": mid, "file": fname, "description": desc}
        try:
            mod = load_mutated(fname, old, new)
            try:
                holds = bool(pred(mod))
                rec["status"] = "NOT_CAUGHT" if holds else "CAUGHT"
            except Exception as exc:
                rec["status"] = "CAUGHT"
                rec["caught_by_exception"] = type(exc).__name__ + ": " + str(exc)[:120]
        except Exception as exc:
            rec["status"] = "MUTATION_LOAD_ERROR"
            rec["error"] = str(exc)[:200]
        if rec["status"] == "CAUGHT":
            caught += 1
        results.append(rec)
    negatives = run_negative_controls()
    neg_ok = all(n["rejected"] for n in negatives)
    crits = [
        crit("F13.mutations_caught", caught, "==", 12, oracle="negative_control"),
        crit("F13.negative_controls", bool(neg_ok), "==", True, oracle="negative_control"),
    ]
    return {"status": ok_status(crits), "criteria": crits,
            "data": {"mutations": results, "caught": caught, "total": len(MUTATIONS),
                     "negative_controls": negatives, "negative_ok": neg_ok}}
