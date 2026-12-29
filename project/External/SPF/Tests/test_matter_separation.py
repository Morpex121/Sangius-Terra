from __future__ import annotations

import copy
import hashlib
import json
import math
import sys
import unittest
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.experiments import run_allowlisted_test  # noqa: E402
from spf.matter_separation import (  # noqa: E402
    GEOMETRY_SCOPE,
    SPEC_PATH,
    ReferenceLedger,
    compute_cut,
    make_box,
    make_concave_l_prism,
    make_tetra,
    mass_properties,
    run_matter_separation_suite,
    validate_convex_mesh,
    validate_proposal,
)


def _snap(geometry, state=None, vel=(0, 0, 0), omega=(0, 0, 0), body="b", sid="s", origin=(0, 0, 0), **extra):
    d = {
        "schema_version": "1.0", "body_id": body, "snapshot_id": sid, "origin_m": list(origin),
        "geometry": geometry,
        "state": state or {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0}},
        "linear_velocity_m_s": list(vel), "angular_velocity_rad_s": list(omega), "lineage": [],
    }
    d.update(extra)
    return d


def _rot_z(v, a):
    return [v[0] * math.cos(a) - v[1] * math.sin(a), v[0] * math.sin(a) + v[1] * math.cos(a), v[2]]


def _det3(a, b, c):
    return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])


class MatterSeparationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
        cls.result = run_matter_separation_suite()

    def test_spec_predeclared_and_scope(self) -> None:
        self.assertEqual(self.spec["gate"], "SPF-MATTER-SEPARATION-1")
        self.assertTrue(self.spec["created_before_implementation"])
        self.assertEqual(self.spec["change_log"], [])
        ids = [x["id"] for x in self.spec["fixtures_acceptance_matrix"]]
        self.assertEqual(len(ids), 11)
        self.assertEqual(ids[0], "A_cube_central_offcenter")
        self.assertEqual(ids[-1], "K_sar_boundary_and_regressions")
        self.assertIn("CLOSED_CONVEX_POLYHEDRON_FLAT_PLANE_NO_KERF", GEOMETRY_SCOPE)
        self.assertIn("NOT_MODELED", self.spec["scope"]["cut_semantics"])
        self.assertTrue(any("kerf" in x for x in self.spec["scope"]["out_of_scope"]))

    def test_full_suite_verified_statuses(self) -> None:
        r = self.result
        self.assertEqual(r["MATTER_SEPARATION_REFERENCE"], "VERIFIED", r["checks"])
        self.assertEqual(r["status"], "VERIFIED")
        self.assertEqual(r["GEOMETRY_SCOPE"], GEOMETRY_SCOPE)
        self.assertEqual(r["MATERIAL_STATE_TRANSFER"], "VERIFIED_IN_DECLARED_SCOPE")
        self.assertEqual(r["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(r["TECHNOLOGY_SCOUT"], "EXECUTED")
        self.assertIn(r["GENERAL_MESH_BACKEND"], ("EXPERIMENTAL", "VERIFIED_IN_DECLARED_SCOPE", "UNSUPPORTED", "NOT_TESTED"))
        self.assertEqual(r["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(r["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(r["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(r["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(r["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(r["automatic_actuator"])
        self.assertEqual(r["SAR_migration"], "PARTIAL")
        self.assertFalse(r["SAR_SCHEMA_MATCH"])
        self.assertTrue(all(r["checks"].values()), [k for k, v in r["checks"].items() if not v])
        self.assertEqual(len(r["acceptance_matrix"]), 11)
        self.assertTrue(all(x["passed"] for x in r["acceptance_matrix"]))
        self.assertEqual(r["spec_sha256"], hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest())
        audit = r["workspace_read_only_audit"]
        self.assertTrue(audit["Game"]["read_only"] and audit["SAR"]["read_only"])
        self.assertFalse(audit["Game"]["spf_modified"] or audit["SAR"]["spf_modified"])
        self.assertTrue(audit["Game"]["head"] and audit["SAR"]["head"])
        json.dumps(r, allow_nan=False)

    def test_cube_analytic_mass_inertia_and_partition(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        props = mass_properties(cube, 1000.0)
        self.assertAlmostEqual(props["volume_m3"], 1.0, places=12)
        self.assertAlmostEqual(props["mass_kg"], 1000.0, places=9)
        for k in range(3):
            self.assertAlmostEqual(props["center_of_mass_m"][k], 0.5, places=12)
        m = 1000.0
        I = props["inertia_tensor_com_kg_m2"]
        self.assertAlmostEqual(I[0][0], m / 6.0, places=9)
        self.assertAlmostEqual(I[1][1], m / 6.0, places=9)
        self.assertAlmostEqual(I[2][2], m / 6.0, places=9)
        self.assertAlmostEqual(I[0][1], 0.0, places=12)
        self.assertTrue(props["inertia_psd_ok"])
        snap = _snap(cube, body="cube", sid="cube1")
        # central cut analytic
        res = compute_cut(snap, {"operation_id": "c", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(res["status"], "PARTITION_OK")
        self.assertTrue(validate_proposal(snap, res)["pass"])
        self.assertEqual(sorted(round(p["volume_m3"], 12) for p in res["parts"]), [0.5, 0.5])
        # off-center x=0.3 analytic: side A dims .3x1x1, side B dims .7x1x1
        res_off = compute_cut(snap, {"operation_id": "o", "plane": {"point_m": [0.3, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(res_off["status"], "PARTITION_OK")
        parts_by_side = {p["side"]: p for p in res_off["parts"]}
        self.assertAlmostEqual(parts_by_side["A"]["mass_kg"], 300.0, places=9)
        self.assertAlmostEqual(parts_by_side["B"]["mass_kg"], 700.0, places=9)
        self.assertAlmostEqual(parts_by_side["A"]["center_of_mass_m"][0], 0.15, places=10)
        self.assertAlmostEqual(parts_by_side["B"]["center_of_mass_m"][0], 0.65, places=10)
        IA = parts_by_side["A"]["inertia_tensor_com_kg_m2"]
        IB = parts_by_side["B"]["inertia_tensor_com_kg_m2"]
        self.assertAlmostEqual(IA[0][0], 300.0 / 12.0 * 2.0, places=8)
        self.assertAlmostEqual(IA[1][1], 300.0 / 12.0 * (0.3 ** 2 + 1.0 ** 2), places=8)
        self.assertAlmostEqual(IA[2][2], IA[1][1], places=8)
        self.assertAlmostEqual(IB[0][0], 700.0 / 12.0 * 2.0, places=8)
        self.assertAlmostEqual(IB[1][1], 700.0 / 12.0 * (0.7 ** 2 + 1.0 ** 2), places=8)
        # central cap area 1; new surface area 2
        self.assertAlmostEqual(res["diagnostics"]["cap_area_A_m2"], 1.0, places=9)
        self.assertAlmostEqual(res["diagnostics"]["cap_area_B_m2"], 1.0, places=9)
        self.assertAlmostEqual(res["diagnostics"]["new_surface_area_m2"], 2.0, places=9)
        self.assertEqual(res["energy_accounting"]["physical_cutting_law"], "NOT_MODELED")
        self.assertEqual(res["energy_accounting"]["compensation_J"], 0.0)

    def test_oblique_tetra_independent_fraction_oracle(self) -> None:
        # Right tetra vertices rational: P0=(1,1,1), P1=(1,-1,-1), P2=(-1,1,-1), P3=(-1,-1,1);
        # plane x+y+z=1/2: d0=3/2-1/2=1 >0, d1=d2=d3=-3/2-1/2=-2 <0; t = (d0-0)/(d0-di)=? from P0: t = d0/(d0 - (-2)) = 1/3? Wait d0=1, di=-2 => t=1/3; check P0=(1,1,1) sum3 -> d=2.5 >0, di sum -1 -> d=-1.5, t=2.5/(2.5+1.5)=5/8. Use exact points/plane in Fraction.
        # Use plane with normal (1,1,1) and offset c=Fraction(1,2): points exactly P0..P3.
        P0 = [Fraction(1), Fraction(1), Fraction(1)]
        P1 = [Fraction(1), Fraction(-1), Fraction(-1)]
        P2 = [Fraction(-1), Fraction(1), Fraction(-1)]
        P3 = [Fraction(-1), Fraction(-1), Fraction(1)]
        c = Fraction(1, 2)
        def d(p):
            return sum(p) - c
        d0, d1, d2, d3 = d(P0), d(P1), d(P2), d(P3)
        self.assertGreater(d0, 0)
        self.assertLess(d1, 0); self.assertLess(d2, 0); self.assertLess(d3, 0)
        t = d0 / (d0 - d1)
        Q1 = [P0[k] + t * (P1[k] - P0[k]) for k in range(3)]
        Q2 = [P0[k] + t * (P2[k] - P0[k]) for k in range(3)]
        Q3 = [P0[k] + t * (P3[k] - P0[k]) for k in range(3)]
        V_full = abs(_det3([P1[k] - P0[k] for k in range(3)], [P2[k] - P0[k] for k in range(3)], [P3[k] - P0[k] for k in range(3)])) / 6
        V_small = abs(_det3([Q1[k] - P0[k] for k in range(3)], [Q2[k] - P0[k] for k in range(3)], [Q3[k] - P0[k] for k in range(3)])) / 6
        self.assertLess(V_small, V_full)
        # independent float module on same tetra (vertices scaled as regular ±1 and plane x+y+z=1/2)
        tetra = make_tetra(1.0, (0.0, 0.0, 0.0))
        snap = _snap(tetra, body="tet", sid="tet1")
        # plane normal (1,1,1) point (1/6,1/6,1/6) => dot(unit n, x-p)= (sum x - 1/2)/sqrt3
        res = compute_cut(snap, {"operation_id": "tet", "plane": {"point_m": [1 / 6, 1 / 6, 1 / 6], "normal": [1, 1, 1]}})
        self.assertEqual(res["status"], "PARTITION_OK", res.get("reason"))
        parts = {p["side"]: p for p in res["parts"]}
        # normal points +n; side B d>=0 contains positive vertex P0 (small tetra)
        self.assertAlmostEqual(parts["B"]["volume_m3"], float(V_small), places=9)
        self.assertAlmostEqual(parts["A"]["volume_m3"], float(V_full - V_small), places=9)
        # independent centroid of small tetra = mean of P0,Q1,Q2,Q3
        exp_com = [float(sum(p[k] for p in (P0, Q1, Q2, Q3)) / 4) for k in range(3)]
        for k in range(3):
            self.assertAlmostEqual(parts["B"]["center_of_mass_m"][k], exp_com[k], places=8)
        self.assertLessEqual(abs(res["diagnostics"]["geometric_remainder_m3"]), 1e-12)
        self.assertAlmostEqual(res["diagnostics"]["cap_area_A_m2"], res["diagnostics"]["cap_area_B_m2"], places=9)

    def test_plane_edge_cases_nonzero_mass_never_lost(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        snap = _snap(cube, body="cube", sid="cube_edge")
        def cut(pp, nn=(1, 0, 0), op="e"):
            return compute_cut(snap, {"operation_id": op, "plane": {"point_m": list(pp), "normal": list(nn)}})
        for pp, nn in (([2, 0, 0], (1, 0, 0)), ([-1, 0, 0], (1, 0, 0)), ([0, 0, 0], (1, 0, 0)),
                       ([1, 0, 0], (1, 0, 0)), ([0, 0, 0], (1, 1, 1)), ([0, 0, 0], (1, 1, 0)),
                       ([1 + 1e-9, 0, 0], (1, 0, 0)), ([1 - 5e-13, 0, 0], (1, 0, 0))):
            r = cut(pp, nn)
            self.assertEqual(r["status"], "NO_OP_PLANE_OUTSIDE_OR_TANGENT", (pp, nn, r.get("reason")))
            self.assertEqual(r["parts"], [])
            self.assertTrue(r["parent_unchanged"])
        # thin valid cut keeps nonzero mass
        r_valid = cut([1 - 1e-6, 0, 0], op="thin")
        self.assertEqual(r_valid["status"], "PARTITION_OK")
        self.assertAlmostEqual(sum(p["mass_kg"] for p in r_valid["parts"]), 1000.0, places=8)
        self.assertGreater(min(p["mass_kg"] for p in r_valid["parts"]), 0.0)
        # extreme thin -> explicit refusal, no children, no matter loss/partial
        r_ext = cut([1 - 1e-10, 0, 0], op="ext")
        self.assertEqual(r_ext["status"], "REFUSED_THIN_PART")
        self.assertEqual(r_ext["parts"], [])
        self.assertTrue(r_ext["parent_unchanged"])

    def test_piecewise_regions_local_distribution_and_swap_counterexample(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        r1 = make_box(0, 0.5, 0, 1, 0, 1); r2 = make_box(0.5, 1, 0, 1, 0, 1)
        regions = [
            {"id": "w", "geometry": r1, "state": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0, "specific_charge_C_per_kg": 0.002}},
            {"id": "c", "geometry": r2, "state": {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0, "temperature_K": 350.0, "specific_internal_energy_J_per_kg": 200.0, "specific_charge_C_per_kg": 0.001}},
        ]
        snap = _snap(cube, state={"regions": regions}, body="mixed", sid="mixed1")
        res = compute_cut(snap, {"operation_id": "y04", "plane": {"point_m": [0, 0.4, 0], "normal": [0, 1, 0]}})
        self.assertEqual(res["status"], "PARTITION_OK", res.get("reason"))
        self.assertTrue(validate_proposal(snap, res)["pass"])
        for p in res["parts"]:
            frac = 0.4 if p["side"] == "A" else 0.6
            v_each = 0.5 * frac
            self.assertAlmostEqual(p["mass_by_material"]["Water"], 1000.0 * v_each, places=8)
            self.assertAlmostEqual(p["mass_by_material"]["Copper"], 8960.0 * v_each, places=6)
            self.assertEqual(len(p["temperature_by_region"]), 2)
            self.assertAlmostEqual(p["internal_energy_J"], 1000.0 * v_each * 100.0 + 8960.0 * v_each * 200.0, places=5)
            self.assertAlmostEqual(p["charge_C"], 1000.0 * v_each * 0.002 + 8960.0 * v_each * 0.001, places=8)
        # cut along region boundary: pure material per side
        rb = compute_cut(snap, {"operation_id": "xb", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(rb["status"], "PARTITION_OK")
        mats = [sorted(p["mass_by_material"].keys()) for p in rb["parts"]]
        self.assertIn(["Water"], mats); self.assertIn(["Copper"], mats)
        # explicit wrong-swap counterexample: global totals same but local assignment wrong
        a, b = rb["parts"]
        glob_orig = {k: a["mass_by_material"].get(k, 0.0) + b["mass_by_material"].get(k, 0.0) for k in ("Water", "Copper")}
        swap_a, swap_b = b["mass_by_material"], a["mass_by_material"]
        glob_swap = {k: swap_a.get(k, 0.0) + swap_b.get(k, 0.0) for k in ("Water", "Copper")}
        for k in glob_orig:
            self.assertAlmostEqual(glob_orig[k], glob_swap[k], places=8)
        self.assertGreater(abs(swap_a.get("Water", 0.0) - a["mass_by_material"].get("Water", 0.0)), 1.0)

    def test_rigid_motion_energy_and_origin(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        snap = _snap(cube, body="r", sid="r1", vel=(0.4, -0.2, 0.3), omega=(0.5, 0.1, -0.3), origin=(10, -5, 2))
        res = compute_cut(snap, {"operation_id": "ob", "plane": {"point_m": [0.4, 0.6, 0.5], "normal": [0.3, -0.5, 0.7]}})
        self.assertEqual(res["status"], "PARTITION_OK")
        err = res["diagnostics"]["conservation_errors"]
        self.assertLessEqual(max(abs(x) for x in err["linear_momentum_error"]), 1e-9)
        self.assertLessEqual(max(abs(x) for x in err["angular_momentum_error"]), 1e-9)
        self.assertLessEqual(abs(err["kinetic_energy_error_J"]), 1e-9)
        self.assertLessEqual(abs(err["internal_energy_error_J"]), 1e-9)
        self.assertLessEqual(abs(err["mass_remainder_kg"]), 1e-12)
        self.assertLessEqual(err["inertia_reconstruction_error_kg_m2"], 1e-8)
        parent_com = res["parent_properties"]["center_of_mass_m"]
        for p in res["parts"]:
            exp_v = [snap["linear_velocity_m_s"][k] + (snap["angular_velocity_rad_s"][1] * (p["center_of_mass_m"][2] - parent_com[2]) - snap["angular_velocity_rad_s"][2] * (p["center_of_mass_m"][1] - parent_com[1])) if k == 0 else
                     snap["linear_velocity_m_s"][k] + (snap["angular_velocity_rad_s"][2] * (p["center_of_mass_m"][0] - parent_com[0]) - snap["angular_velocity_rad_s"][0] * (p["center_of_mass_m"][2] - parent_com[2])) if k == 1 else
                     snap["linear_velocity_m_s"][k] + (snap["angular_velocity_rad_s"][0] * (p["center_of_mass_m"][1] - parent_com[1]) - snap["angular_velocity_rad_s"][1] * (p["center_of_mass_m"][0] - parent_com[0])) for k in range(3)]
            self.assertLessEqual(max(abs(p["linear_velocity_m_s"][k] - exp_v[k]) for k in range(3)), 1e-12)
            self.assertEqual(p["angular_velocity_rad_s"], list(snap["angular_velocity_rad_s"]))
        self.assertEqual(res["energy_accounting"]["new_surface_energy"], "NOT_MODELED")
        self.assertEqual(res["energy_accounting"]["physical_cutting_work"], "NOT_MODELED")
        self.assertEqual(res["energy_accounting"]["compensation_J"], 0.0)

    def test_sequential_replay_ledger_and_lineage(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        snap = _snap(cube, body="cube", sid="cube_seq")
        op1 = {"operation_id": "one", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}}
        p1 = compute_cut(snap, op1)
        p2 = compute_cut(snap, op1)
        self.assertEqual(p1["status"], "PARTITION_OK")
        self.assertEqual(p1["proposal_id"], p2["proposal_id"])
        self.assertEqual(p1["ledger"]["child_ids"], p2["ledger"]["child_ids"])
        ledger = ReferenceLedger()
        c1 = ledger.commit(p1); c2 = ledger.commit(p2)
        self.assertTrue(c1["committed"]); self.assertFalse(c1["idempotent_replay"])
        self.assertTrue(c2["idempotent_replay"]); self.assertEqual(len(ledger.entries), 1)
        self.assertEqual(ledger.commit({"status": "REFUSED_THIN_PART"})["committed"], False)
        child = p1["parts"][0]
        child_snap = _snap(child["geometry"], body=child["child_id"], sid="child_snap", vel=child["linear_velocity_m_s"], omega=child["angular_velocity_rad_s"], lineage=child["lineage"])
        p3 = compute_cut(child_snap, {"operation_id": "two", "plane": {"point_m": [0, 0.3, 0], "normal": [0, 1, 0]}})
        self.assertEqual(p3["status"], "PARTITION_OK")
        for gc in p3["parts"]:
            self.assertEqual(gc["lineage"][-1]["parent_body_id"], child["child_id"])
            self.assertNotIn(gc["child_id"], child["lineage"][-1]["body_id"])
        p_diffop = compute_cut(snap, {"operation_id": "different", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertNotEqual(set(p_diffop["ledger"]["child_ids"]), set(p1["ledger"]["child_ids"]))
        self.assertEqual(snap["geometry"], cube)
        self.assertEqual(snap["snapshot_id"], "cube_seq")

    def test_invalid_inputs_atomic_refusals_and_distinct_reasons(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        st = {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0}}
        cases = []
        open_mesh = copy.deepcopy(cube); open_mesh["faces"] = open_mesh["faces"][:-1]
        cases.append(("open", _snap(open_mesh, st), "INVALID_MESH"))
        cases.append(("neg_density", _snap(cube, {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": -1, "temperature_K": 300, "specific_internal_energy_J_per_kg": 100}}), "INVALID_STATE"))
        cases.append(("unknown_material", _snap(cube, {"homogeneous": {"material_id": "UnobtainiumXYZ", "phase": "Liquid", "density_kg_m3": 1000, "temperature_K": 300, "specific_internal_energy_J_per_kg": 100}}), "UNKNOWN_MATERIAL"))
        cases.append(("nan_coord", _snap({"vertices_m": [[float("nan"), 0, 0], [1, 0, 0], [0, 1, 0]], "faces": [[0, 1, 2]]}, st), "NONFINITE"))
        cases.append(("lost_state", _snap(cube, st, local_state_complete=False), "INSUFFICIENT_LOCAL_STATE_DATA"))
        cases.append(("deformed", _snap(cube, st, deformation="plastic"), "UNSUPPORTED_DEFORMED_STATE"))
        no_motion = _snap(cube, st); no_motion.pop("linear_velocity_m_s"); no_motion.pop("angular_velocity_rad_s")
        cases.append(("no_motion", no_motion, "INSUFFICIENT_RIGID_MOTION_DATA"))
        for name, snap, expected_fragment in cases:
            before = copy.deepcopy(snap)
            r = compute_cut(snap, {"operation_id": "x", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
            self.assertTrue(r["status"].startswith("REFUSED_"), (name, r["status"]))
            self.assertEqual(r["parts"], [], name)
            self.assertTrue(r["parent_unchanged"], name)
            self.assertIn(expected_fragment, r["reason"], (name, r["reason"]))
            self.assertEqual(snap, before, name)
        bad_plane = compute_cut(_snap(cube, st), {"operation_id": "x", "plane": {"point_m": [0, 0, 0], "normal": [0, 0, 0]}})
        self.assertEqual(bad_plane["status"], "REFUSED_INVALID_PLANE_NORMAL")
        kerf = compute_cut(_snap(cube, st), {"operation_id": "x", "kerf_m": 0.01, "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(kerf["status"], "REFUSED_KERF_NOT_IN_SCOPE")

    def test_concave_multicomponent_and_probes(self) -> None:
        st = {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0}}
        concave = make_concave_l_prism()
        r_concave = compute_cut(_snap(concave, st), {"operation_id": "x", "plane": {"point_m": [0.5, 0, 0.5], "normal": [1, 0, 0]}})
        self.assertEqual(r_concave["status"], "REFUSED_UNSUPPORTED_CONCAVE_GEOMETRY")
        self.assertIn("unsupported", r_concave["reason"].lower())
        a = make_box(0, 1, 0, 1, 0, 1); b = make_box(2, 3, 0, 1, 0, 1)
        multi = {"vertices_m": a["vertices_m"] + b["vertices_m"], "faces": a["faces"] + [[i + 8 for i in f] for f in b["faces"]]}
        r_multi = compute_cut(_snap(multi, st), {"operation_id": "x", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(r_multi["status"], "REFUSED_UNSUPPORTED_MULTI_COMPONENT_GEOMETRY")
        comp = self.result["technology_scout"]["component_probe"]
        self.assertEqual(comp["status"], "EXECUTED")
        self.assertEqual(comp["component_count"], 2)
        self.assertEqual(comp["piece_count"], 3)
        self.assertTrue(comp["caps_valid"])
        self.assertAlmostEqual(comp["total_volume_m3"], 2.0, places=9)

    def test_metamorphic_translation_rotation_scale_sign_permutation(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        st = {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0}}
        base_snap = _snap(cube, st, body="m", sid="m0", vel=(0.2, -0.1, 0.05), omega=(0.1, 0.2, -0.15))
        base = compute_cut(base_snap, {"operation_id": "base", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(base["status"], "PARTITION_OK")
        # translation
        t = [3.0, -2.0, 5.0]
        cube_t = {"vertices_m": [[v[k] + t[k] for k in range(3)] for v in cube["vertices_m"]], "faces": [list(f) for f in cube["faces"]]}
        r_t = compute_cut(_snap(cube_t, st, body="t", sid="t0"), {"operation_id": "t", "plane": {"point_m": [0.5 + t[0], t[1], t[2]], "normal": [1, 0, 0]}})
        self.assertEqual(r_t["status"], "PARTITION_OK")
        self.assertEqual(sorted(round(p["volume_m3"], 12) for p in r_t["parts"]), [0.5, 0.5])
        # rotation around z
        ang = 0.7
        R = [[math.cos(ang), -math.sin(ang), 0], [math.sin(ang), math.cos(ang), 0], [0, 0, 1]]
        def rot(v): return [sum(R[r][c] * v[c] for c in range(3)) for r in range(3)]
        cube_r = {"vertices_m": [rot(v) for v in cube["vertices_m"]], "faces": [list(f) for f in cube["faces"]]}
        r_rot = compute_cut(_snap(cube_r, st, body="rot", sid="rot0", vel=rot((0.2, -0.1, 0.05)), omega=rot((0.1, 0.2, -0.15))),
                            {"operation_id": "rot", "plane": {"point_m": rot([0.5, 0, 0]), "normal": rot([1, 0, 0])}})
        self.assertEqual(r_rot["status"], "PARTITION_OK")
        self.assertEqual(sorted(round(p["volume_m3"], 12) for p in r_rot["parts"]), [0.5, 0.5])
        for side in ("A", "B"):
            pb = next(p for p in base["parts"] if p["side"] == side)
            pr = next(p for p in r_rot["parts"] if p["side"] == side)
            exp = rot(pb["center_of_mass_m"])
            for k in range(3):
                self.assertAlmostEqual(pr["center_of_mass_m"][k], exp[k], places=8)
        # scale s=2: volume*8, mass*8, inertia*32
        s = 2.0
        cube_s = make_box(0, s, 0, s, 0, s)
        r_s = compute_cut(_snap(cube_s, st, body="s", sid="s0"), {"operation_id": "s", "plane": {"point_m": [s * 0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(r_s["status"], "PARTITION_OK")
        self.assertAlmostEqual(r_s["parent_properties"]["volume_m3"], 8.0, places=9)
        self.assertAlmostEqual(r_s["parent_properties"]["mass_kg"], 8000.0, places=6)
        # plane sign flip swaps side volumes; input face permutation yields same volumes
        r_flip = compute_cut(base_snap, {"operation_id": "flip", "plane": {"point_m": [0.5, 0, 0], "normal": [-1, 0, 0]}})
        self.assertEqual(r_flip["status"], "PARTITION_OK")
        self.assertEqual(sorted(round(p["volume_m3"], 12) for p in r_flip["parts"]), [0.5, 0.5])
        snap_perm = copy.deepcopy(base_snap); snap_perm["geometry"]["faces"] = list(reversed(snap_perm["geometry"]["faces"]))
        r_perm = compute_cut(snap_perm, {"operation_id": "perm", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(r_perm["status"], "PARTITION_OK")
        self.assertEqual(sorted(round(p["volume_m3"], 12) for p in r_perm["parts"]), [0.5, 0.5])

    def test_negative_controls_and_backend_probe(self) -> None:
        cube = make_box(0, 1, 0, 1, 0, 1)
        snap = _snap(cube, body="neg", sid="neg1")
        prop = compute_cut(snap, {"operation_id": "c", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertEqual(prop["status"], "PARTITION_OK")
        self.assertTrue(validate_proposal(snap, prop)["pass"])
        mutations = []
        m = copy.deepcopy(prop); m["parts"] = m["parts"][:1]; mutations.append(("missing_part", m))
        m = copy.deepcopy(prop); m["parts"][0]["inertia_tensor_com_kg_m2"][0][0] += 1.0; mutations.append(("wrong_inertia", m))
        m = copy.deepcopy(prop); m["parts"][0]["mass_kg"] *= 0.5; mutations.append(("mass_loss", m))
        m = copy.deepcopy(prop); m["parts"][0]["volume_m3"] = 0.4; mutations.append(("wrong_volume", m))
        m = copy.deepcopy(prop); m["parts"][0]["geometry"]["faces"] = m["parts"][0]["geometry"]["faces"][:-2]; mutations.append(("invalid_cap_open_mesh", m))
        m = copy.deepcopy(prop); m["parts"][0]["center_of_mass_m"][0] += 0.1; mutations.append(("wrong_com", m))
        for name, mut in mutations:
            self.assertFalse(validate_proposal(snap, mut)["pass"], name)
        scout = self.result["technology_scout"]
        self.assertEqual(scout["status"], "EXECUTED")
        self.assertIn("EXACT_RATIONAL_CUBE_CUT_ORACLE", scout["probes_executed"])
        self.assertIn("MULTI_COMPONENT_CONNECTED_COMPONENT_PROBE", scout["probes_executed"])
        self.assertIn("SIGNED_TETRAHEDRA_MASS_PROPERTIES_VS_ANALYTIC_CUBE", scout["probes_executed"])
        self.assertEqual(scout["external_dependencies_added"], [])
        self.assertEqual(scout["UE_SPEEDUP"], "NOT_MEASURED")
        matrix = scout["technology_matrix"]
        self.assertGreaterEqual(len(matrix), 7)
        required_fields = ("supported_geometry_state", "correctness_failures", "topology_guarantees", "tolerances",
                           "material_transfer", "determinism", "latency", "peak_memory_allocations",
                           "dependencies_license", "windows_availability", "cpp_ue_port_risk", "status")
        for row in matrix:
            for k in required_fields:
                self.assertIn(k, row)
        self.assertIn("EXECUTED", scout["rational_oracle_probe"]["status"])
        self.assertLessEqual(scout["rational_oracle_probe"]["volume_error_a_m3"], 1e-12)
        self.assertLessEqual(scout["rational_oracle_probe"]["com_error_a_m"], 1e-12)
        self.assertEqual(len(scout["benchmarks"]), 3)
        for b in scout["benchmarks"]:
            self.assertGreater(b["wall_ms_median"], 0.0)
            self.assertGreater(b["wall_ms_p95"], 0.0)
            self.assertGreater(b["peak_python_tracemalloc_bytes_approx"], 0)
            self.assertEqual(b["status"], "PARTITION_OK")
        self.assertIn("i5", scout["environment"]["note"])

    def test_sar_boundary_and_regressions(self) -> None:
        packet = json.loads((ROOT / "Integration/SAR/spf-sar-migration-packet.json").read_text(encoding="utf-8"))
        schema_path = ROOT / "Integration/SAR/spf-sar-contract.v2.schema.json"
        self.assertEqual(packet["spf_artifacts"]["v2_schema"]["sha256"], hashlib.sha256(schema_path.read_bytes()).hexdigest())
        self.assertEqual(packet["status"], "PARTIAL")
        self.assertFalse(packet["sar_schema_match"])
        self.assertFalse(packet["runtime_integration"])
        self.assertEqual(packet["actuator_grant"], "NONE_IN_THIS_GATE")
        cube = make_box(0, 1, 0, 1, 0, 1)
        prop = compute_cut(_snap(cube, body="sar", sid="sar1"), {"operation_id": "c", "plane": {"point_m": [0.5, 0, 0], "normal": [1, 0, 0]}})
        self.assertFalse(prop["canonical_sar_payload_created"])
        self.assertEqual(prop["actuator_grant"], "NONE_IN_THIS_GATE")
        self.assertFalse(prop["automatic_actuator"])
        self.assertEqual(prop["cost_measurement"]["status"], "NOT_MEASURED")
        self.assertIsNone(prop["cost_measurement"]["value"])
        self.assertEqual(prop["cost_measurement"]["environment"], "UNKNOWN")
        # prior gates preserved
        mixed_ev = json.loads((ROOT / "Evidence/sph-mixed-resolution.json").read_text(encoding="utf-8"))
        self.assertEqual(mixed_ev["mixed_resolution_support"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(mixed_ev["production_integration"], "NOT_STARTED_OFF")
        policy_ev = json.loads((ROOT / "Evidence/sph-uniform-patch-policy.json").read_text(encoding="utf-8"))
        self.assertEqual(policy_ev["UNIFORM_PATCH_REFERENCE_POLICY"], "VERIFIED")
        self.assertEqual(policy_ev["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        known = json.loads((ROOT / "Data/Knowledge/known_issues.json").read_text(encoding="utf-8"))
        issues = {i["id"]: i for i in known["issues"]}
        self.assertEqual(issues["SPH-PRESSURE-SI-1"]["status"], "BLOCKED")
        self.assertEqual(issues["SPH-SLEEP-CRITERION"]["status"], "KNOWN_RED")

    def test_allowlisted_suite_and_mcp_enum_additive(self) -> None:
        res = run_allowlisted_test("matter_separation")
        self.assertEqual(res["status"], "OK")
        self.assertTrue(res["passed"], res)
        check = res["checks"][0]
        self.assertEqual(check["MATTER_SEPARATION_REFERENCE"], "VERIFIED")
        self.assertEqual(check["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(check["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(check["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(check["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(check["automatic_actuator"])
        server_text = (ROOT / "MCP/Server/server.py").read_text(encoding="utf-8")
        self.assertIn("matter_separation", server_text)
        self.assertEqual(server_text.count("matter_separation"), 2)


if __name__ == "__main__":
    unittest.main()
