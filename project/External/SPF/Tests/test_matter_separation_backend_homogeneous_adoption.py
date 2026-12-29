"""Tests for SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1 (bounded opt-in adoption readiness)."""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

from spf import matter_separation_backend_boundary as bnd  # noqa: E402
from spf.matter_separation_backend_boundary import (  # noqa: E402
    BUDGETS, TOL, BackendRefusal, LocalReferenceLedger, backend_capabilities, general_mass_properties,
    probe_backend, validate_general_mesh,
)
import build_matter_separation_backend_corpus as cg  # noqa: E402
import run_matter_separation_backend_gate as old_gate  # noqa: E402

SPEC = ROOT / "Data/Reference/matter_separation_backend_homogeneous_adoption_spec.json"
CORPUS = ROOT / "Data/Reference/matter_separation_backend_corpus.json"
CORE_CORPUS = ROOT / "Data/Reference/matter_separation_core_corpus.json"
REF_SPEC = ROOT / "Data/Reference/matter_separation_spec.json"
CORE_SPEC = ROOT / "Data/Reference/matter_separation_core_port_spec.json"
BACKEND_SPEC = ROOT / "Data/Reference/matter_separation_backend_boundary_spec.json"
BUILD_EVIDENCE = ROOT / "Evidence/matter-separation-backend-adoption-build.json"
SAN_EVIDENCE = ROOT / "Evidence/matter-separation-backend-sanitizers.json"
EVIDENCE = ROOT / "Evidence/matter-separation-backend-homogeneous-adoption.json"
BENCH = ROOT / "Evidence/matter-separation-backend-adoption-benchmark-raw.json"
ISSUES = ROOT / "Evidence/matter-separation-backend-adoption-issues.json"
HEADER = ROOT / "Core/include/spf/MatterSeparationBackend.h"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def integrated_driver() -> Path | None:
    if not BUILD_EVIDENCE.exists():
        return None
    b = json.loads(BUILD_EVIDENCE.read_text(encoding="utf-8"))
    p = Path(b.get("optional_build", {}).get("configs", {}).get("Release", {}).get("driver_exe", ""))
    return p if p.is_file() else None


def known_materials() -> set[str]:
    out = set()
    with (ROOT / "Data/Materials/materials.csv").open("r", encoding="utf-8-sig") as f:
        f.readline()
        for line in f:
            if line.strip():
                out.add(line.split(",", 1)[0])
    return out


class AdoptionTests(unittest.TestCase):
    def test_spec_baseline_and_immutable_artifacts(self):
        spec = json.loads(SPEC.read_text(encoding="utf-8"))
        self.assertTrue(spec["created_before_implementation"])
        self.assertEqual(spec["change_log"], [])
        self.assertEqual(spec["baseline"]["expected_baseline_commit"], "24e374c61c820c9981347816f2cad64aa5a8f73e")
        self.assertEqual(spec["baseline"]["dependency_A_gate"]["status"], "BLOCKED_OWNER_DECISION")
        self.assertEqual(sha(REF_SPEC), spec["baseline"]["reference_spec_sha256"])
        self.assertEqual(sha(CORE_SPEC), spec["baseline"]["core_port_spec_sha256"])
        self.assertEqual(sha(CORE_CORPUS), spec["baseline"]["core_corpus_sha256"])
        self.assertEqual(sha(BACKEND_SPEC), spec["baseline"]["backend_boundary_spec_sha256"])
        self.assertEqual(sha(CORPUS), spec["baseline"]["backend_boundary_corpus_sha256"])
        self.assertEqual(len(json.loads(CORPUS.read_text(encoding="utf-8"))["cases"]), 82)
        self.assertEqual(len(json.loads(CORE_CORPUS.read_text(encoding="utf-8"))["cases"]), 176)

    def test_capability_metadata_and_optional_build_contract(self):
        caps = backend_capabilities()
        self.assertEqual(caps["gate"], "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1")
        self.assertEqual(caps["backend_id"], "manifold_v4.0.0")
        self.assertEqual(caps["dependency_commit"], "2800e3b453e4c16b4c28530d8cdaa6451d423369")
        self.assertEqual(caps["dependency_license"], "Apache-2.0")
        self.assertTrue(caps["geometry_only_supported"] and caps["homogeneous_physical_supported"])
        self.assertFalse(caps["heterogeneous_nonconvex_physical_supported"])
        self.assertEqual(caps["heterogeneous_physical_refusal"], "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
        self.assertEqual(caps["physical_cutting_law"], "NOT_MODELED")
        self.assertEqual(caps["compensation_J"], 0.0)
        self.assertFalse(caps["production_integration"] or caps["automatic_actuator"])
        self.assertEqual(caps["ue_speedup"], "NOT_MEASURED")
        self.assertEqual(caps["budgets"]["max_vertices"], 2000)
        header = HEADER.read_text(encoding="utf-8")
        for token in ("RefusalCode", "RequestedScope", "HomogeneousConstantPhysical",
                      "HeterogeneousVolumeTransferUnproven", "GetBackendMetadata", "SplitClosedMeshByPlane",
                      "kDependencyCommit", "kPhysicalCuttingLaw", "NOT_MODELED", "kCompensationJ", "kAutomaticActuator", "kUeSpeedup"):
            self.assertIn(token, header)
        spec = json.loads(SPEC.read_text(encoding="utf-8"))
        self.assertEqual(spec["optional_build_contract"]["default"], "OFF")
        cmake = (ROOT / "Core/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("SPF_ENABLE_MATTER_SEPARATION_BACKEND", cmake)
        self.assertIn("OFF", cmake)
        self.assertNotIn("FetchContent", cmake)
        self.assertTrue(BUILD_EVIDENCE.exists())
        b = json.loads(BUILD_EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(b["status"], "BUILT_VERIFIED")
        self.assertTrue(all(b["checks"].values()), b["checks"])
        self.assertTrue(b["default_build_offline"]["status"] == "PASS")
        self.assertFalse(b["network_used"])
        self.assertFalse(b["global_install"])
        self.assertEqual(b["optional_build"]["missing_dependency_failure"]["status"], "PASS")
        self.assertEqual(b["optional_build"]["invalid_dependency_failure"]["status"], "PASS")
        self.assertEqual(b["optional_build"]["configs"]["Release"]["status"], "BUILT")
        self.assertEqual(b["optional_build"]["configs"]["Debug"]["status"], "BUILT")

    def test_integrated_driver_all_82_corpus_and_oracles(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        known = old_gate.load_known_materials()
        rep = old_gate.evaluate_corpus(corpus, driver, known)
        self.assertEqual(rep["status"], "PASS")
        self.assertEqual(rep["case_count"], 82)
        self.assertEqual(rep["valid_cases_passed"], 53)
        self.assertEqual(rep["refusal_cases_passed"], 29)
        self.assertEqual(rep["mismatch_count"], 0)
        self.assertEqual(rep["ledger_replay_passed"], 53)
        self.assertEqual(rep["atomic_refusals_passed"], 29)
        self.assertLessEqual(rep["max_error_to_tolerance_ratio"], 1.0)
        self.assertLess(rep["max_error_to_tolerance_ratio"], 0.001)

    def test_integrated_driver_seeded_metamorphic_cases(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        by_id = {c["case_id"]: c for c in corpus["cases"]}
        bases = ["analytic_L_vertical_x", "analytic_U_vertical_y_two_fragments", "analytic_frame_vertical_x",
                 "analytic_hollow_box_cavity_vertical", "analytic_two_disjoint_L_prisms", "analytic_comb_vertical"]
        rng = random.Random(20261219)
        def tr_pt(p, s, rot, t):
            x, y = p[0], p[1]
            for _ in range(rot % 4):
                x, y = -y, x
            return [x * s + t[0], y * s + t[1], p[2] * s + t[2]]
        def tr_vec(v, rot):
            x, y = v[0], v[1]
            for _ in range(rot % 4):
                x, y = -y, x
            return [x, y, v[2]]
        def tr_mat(M, rot, s):
            # R (z-axis 90deg multiples) * M * R^T, scaled s^5
            R = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
            for _ in range(rot % 4):
                R = [[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]]
                # compose: new R = Rz @ old R? simpler derive rotation of vectors via tr_vec on basis
            # build rotation matrix columns via tr_vec of unit axes
            cols = [tr_vec([1.0, 0, 0], rot), tr_vec([0, 1.0, 0], rot), tr_vec([0, 0, 1.0], rot)]
            R = [[cols[j][i] for j in range(3)] for i in range(3)]
            RM = [[sum(R[i][k] * M[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
            RMT = [[sum(RM[i][k] * R[j][k] for k in range(3)) * (s ** 5) for j in range(3)] for i in range(3)]
            return RMT
        checked = 0
        for idx in range(12):
            cid = bases[idx % len(bases)]
            case = by_id[cid]
            req = copy.deepcopy(case["input"])
            exp = copy.deepcopy(case["expected"])
            translate = (rng.choice([-50, -7, 3, 100]), rng.choice([-20, -1, 4, 40]), rng.choice([-5, 2, 9])) if idx % 2 == 0 else (0, 0, 0)
            rot = rng.choice([0, 1, 2, 3]) if idx % 3 == 0 else 0
            scale = 2 if idx % 4 == 1 else 1
            reverse = (idx % 5 == 4)
            mesh = cg.transform_mesh(req["geometry"], translate=translate, scale=scale, rot90=rot)
            p0 = req["plane"]["point_m"]; n0 = req["plane"]["normal"]
            pt = tr_pt(p0, scale, rot, translate)
            nv = tr_vec([n0[0] * scale, n0[1] * scale, n0[2] * scale], rot)
            if reverse:
                nv = [-x for x in nv]
            req2 = cg.make_request(f"seed_20261219_{idx:02d}_{cid}", mesh, pt, nv, req["state"]["homogeneous"])
            for side_key, sides in (("side_A", "A"), ("side_B", "B")):
                e = exp[side_key]
                e["volume_m3"] *= scale ** 3
                e["mass_kg"] *= scale ** 3
                e["center_of_mass_m"] = tr_pt(e["center_of_mass_m"], scale, rot, translate)
                e["inertia_tensor_com_kg_m2"] = tr_mat(e["inertia_tensor_com_kg_m2"], rot, scale)
            if reverse:
                exp["side_A"], exp["side_B"] = exp["side_B"], exp["side_A"]
            prop = probe_backend(req2, "physical", driver, {"Water", "Copper"}, BUDGETS, LocalReferenceLedger())
            self.assertIn(prop.status, ("PARTITION_HOMOGENEOUS_TRANSFERRED",), f"{cid} seed{idx}: {prop.status} {prop.refusal_code}")
            self.assertTrue(prop.validation["pass"])
            for side_key, side in (("side_A", "A"), ("side_B", "B")):
                e = exp[side_key]
                frags = [f for f in prop.fragments if f["side"] == side]
                vol = math.fsum(f["volume_m3"] for f in frags)
                tol_v = max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * max(1.0, abs(e["volume_m3"])))
                self.assertLess(abs(vol - e["volume_m3"]), tol_v, f"{cid} seed{idx} {side} volume")
                self.assertEqual(len(frags), e["component_count"])
                mass = math.fsum(f["mass_kg"] for f in frags)
                self.assertLess(abs(mass - e["mass_kg"]), max(TOL["mass_abs_tol_kg"], TOL["mass_rel_tol"] * max(1.0, e["mass_kg"])))
                com = [math.fsum(f["mass_kg"] * f["center_of_mass_m"][k] for f in frags) / mass for k in range(3)]
                self.assertLess(max(abs(com[k] - e["center_of_mass_m"][k]) for k in range(3)), TOL["com_abs_tol_m"])
                I = [[0.0] * 3 for _ in range(3)]
                for f in frags:
                    d = [f["center_of_mass_m"][k] - com[k] for k in range(3)]
                    d2 = sum(x * x for x in d)
                    for a in range(3):
                        for b in range(3):
                            I[a][b] += f["inertia_tensor_com_kg_m2"][a][b] + f["mass_kg"] * ((d2 if a == b else 0.0) - d[a] * d[b])
                scale_i = max([1.0] + [abs(x) for row in e["inertia_tensor_com_kg_m2"] for x in row])
                for a in range(3):
                    for b in range(3):
                        self.assertLess(abs(I[a][b] - e["inertia_tensor_com_kg_m2"][a][b]), max(TOL["inertia_abs_tol_kg_m2"], TOL["inertia_rel_tol"] * scale_i))
            checked += 1
        self.assertEqual(checked, 12)

    def test_physical_barriers_rotation_origin_cavity_repeated_and_reversed(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        by_id = {c["case_id"]: c for c in corpus["cases"]}
        # L prism with nonzero rigid rotation, shifted origin, nonzero velocities; independent recheck.
        c = by_id["analytic_L_vertical_x"]
        req = copy.deepcopy(c["input"])
        req.update({"linear_velocity_m_s": [0.3, -0.2, 0.15], "angular_velocity_rad_s": [0.4, -0.5, 0.6], "origin_m": [2.0, -1.0, 0.5]})
        led = LocalReferenceLedger()
        p = probe_backend(req, "physical", driver, {"Water", "Copper"}, BUDGETS, led)
        self.assertEqual(p.status, "PARTITION_HOMOGENEOUS_TRANSFERRED")
        errs = old_gate.recheck_physical(p, req, c["expected"])
        self.assertEqual(errs, [], errs)
        self.assertEqual(p.physical["compensation_J"], 0.0)
        self.assertEqual(p.physical["physical_cutting_law"], "NOT_MODELED")
        # Cavity homogeneous physical transfer.
        cav = by_id["analytic_hollow_box_cavity_vertical"]
        reqc = copy.deepcopy(cav["input"])
        reqc.update({"linear_velocity_m_s": [0.0, 0.2, -0.1], "angular_velocity_rad_s": [0.1, 0.2, -0.3], "origin_m": [-3.0, 1.0, 2.0]})
        pc = probe_backend(reqc, "physical", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(pc.status, "PARTITION_HOMOGENEOUS_TRANSFERRED")
        self.assertEqual(old_gate.recheck_physical(pc, reqc, cav["expected"]), [])
        # Repeated split of one fragment preserves total volume and passes independent parent checks.
        frag = next(f for f in p.fragments if f["side"] == "A")
        req2 = cg.make_request("repeat_cut", frag["geometry"], [0.0, 0.0, 0.5], [0.0, 0.0, 1.0], c["input"]["state"]["homogeneous"])
        req2.update({"linear_velocity_m_s": frag["linear_velocity_m_s"], "angular_velocity_rad_s": frag["angular_velocity_rad_s"], "origin_m": req["origin_m"]})
        pr = probe_backend(req2, "physical", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(pr.status, "PARTITION_HOMOGENEOUS_TRANSFERRED")
        self.assertLess(abs(pr.metrics["children_volume_sum_m3"] - frag["volume_m3"]), max(TOL["volume_abs_tol_m3"], TOL["volume_rel_tol"] * frag["volume_m3"]))
        # Reversed plane swaps side A/B totals.
        reqr = copy.deepcopy(c["input"])
        reqr["operation_id"] = "reversed_plane"
        reqr["plane"]["normal"] = [-x for x in reqr["plane"]["normal"]]
        prg = probe_backend(reqr, "geometry", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        p0 = probe_backend(c["input"], "geometry", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertAlmostEqual(prg.metrics["volume_A_m3"], p0.metrics["volume_B_m3"], places=9)
        self.assertAlmostEqual(prg.metrics["volume_B_m3"], p0.metrics["volume_A_m3"], places=9)
        # Deterministic same-toolchain repeat (exact field equality).
        p1 = probe_backend(c["input"], "physical", driver, {"Water", "Copper"}, BUDGETS, LocalReferenceLedger())
        p2 = probe_backend(c["input"], "physical", driver, {"Water", "Copper"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual([f["fragment_id"] for f in p1.fragments], [f["fragment_id"] for f in p2.fragments])
        self.assertEqual(p1.fragments[0]["geometry"], p2.fragments[0]["geometry"])
        self.assertEqual(p1.physical, p2.physical)

    def test_refusals_atomicity_unavailable_budget_output_failure_hetero(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        by_id = {c["case_id"]: c for c in corpus["cases"]}
        # Heterogeneous nonconvex physical refused; geometry-only distinct with provenance.
        c = by_id["analytic_L_vertical_x"]
        req = copy.deepcopy(c["input"])
        req["state"] = {"regions": [{"id": "r0", "geometry": req["geometry"], "state": dict(cg.WATER)}]}
        req["operation_id"] = "hetero_L"
        phys = probe_backend(req, "physical", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(phys.status, "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
        self.assertEqual(phys.fragments, [])
        geo = probe_backend(req, "geometry", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(geo.status, "PARTITION_GEOMETRY_ONLY")
        self.assertEqual(geo.physical_status, "NOT_TRANSFERRED")
        self.assertEqual(geo.fragments[0]["material_id"] if "material_id" in geo.fragments[0] else None, None)
        self.assertTrue(geo.provenance["heterogeneous_state_regions_present"])
        self.assertFalse(geo.provenance["heterogeneous_regions_validated"])
        # Invalid topology (open mesh).
        open_req = copy.deepcopy(c["input"])
        open_req["geometry"]["faces"] = open_req["geometry"]["faces"][:-1]
        before = copy.deepcopy(open_req)
        led = LocalReferenceLedger()
        po = probe_backend(open_req, "geometry", driver, {"Water"}, BUDGETS, led)
        self.assertTrue(po.status.startswith("REFUSED_"))
        self.assertEqual(po.fragments, [])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        self.assertEqual(open_req, before)
        # Unavailable dependency fails closed typed refusal, input/ledger unchanged.
        available_req = copy.deepcopy(c["input"])
        before = copy.deepcopy(available_req)
        led = LocalReferenceLedger()
        pu = probe_backend(available_req, "geometry", Path("definitely-missing-backend-driver.exe"), {"Water"}, BUDGETS, led)
        self.assertEqual(pu.status, "REFUSED_BACKEND_UNAVAILABLE")
        self.assertEqual(pu.fragments, [])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        self.assertEqual(available_req, before)
        # Resource limit output fragment budget: U case has 2 fragments on side B; budget max_output_fragments=1.
        u = by_id["analytic_U_vertical_y_two_fragments"]
        bud = copy.deepcopy(BUDGETS); bud["max_output_fragments"] = 1
        led = LocalReferenceLedger()
        u_req = copy.deepcopy(u["input"]); before = copy.deepcopy(u_req)
        pb = probe_backend(u_req, "physical", driver, {"Water"}, bud, led)
        self.assertEqual(pb.status, "REFUSED_OUTPUT_BUDGET_EXCEEDED")
        self.assertEqual(pb.fragments, [])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        self.assertEqual(u_req, before)
        # Output validation failure injection: atomic refusal, no fragments/ledger mutation/input mutation.
        led = LocalReferenceLedger()
        inj_req = copy.deepcopy(c["input"]); before = copy.deepcopy(inj_req)
        with mock.patch.object(bnd, "_validate_side_mesh", side_effect=BackendRefusal("REFUSED_SIDE_OR_CAP_VALIDATION", "injected output validation failure")):
            pv = probe_backend(inj_req, "physical", driver, {"Water"}, BUDGETS, led)
        self.assertEqual(pv.status, "REFUSED_SIDE_OR_CAP_VALIDATION")
        self.assertEqual(pv.fragments, [])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        self.assertEqual(inj_req, before)
        # Malformed driver protocol lines: no crash, structured JSON line per malformed probe.
        for bad in ("GARBAGE\n", "BEGIN\n", "BEGIN bad 3 0\nOP 1 0 0 0.3\nNV 1\nV nan 0 0\nNT 0\nEND\n"):
            sp = subprocess.run([str(driver)], input=bad.encode("utf-8"), capture_output=True, timeout=30)
            self.assertEqual(sp.returncode, 0)
            self.assertTrue(sp.stdout.strip(), bad)
            if sp.stdout.strip():
                json.loads(sp.stdout.decode("utf-8", "replace").splitlines()[0])

    def test_valid_64_sided_prism_no_false_self_intersection(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        from spf.matter_separation import make_prism
        g = make_prism(64, 1.0, 0.0, 1.0)
        mesh = {"vertices_m": g["vertices_m"], "faces": g["faces"]}
        req = cg.make_request("prism64_regression", mesh, [0.0, 0.0, 0.5], [0.3, 0.4, 0.5], cg.WATER)
        p = probe_backend(req, "physical", driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(p.status, "PARTITION_HOMOGENEOUS_TRANSFERRED", p.reason)
        self.assertTrue(p.validation["pass"])
        # Overlap/self-intersection refusal must still work (corpus boundary case).
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        ov = next(c for c in corpus["cases"] if c["family"] == "boundary_invalid" and c["expected"].get("status") == "REFUSED_SELF_INTERSECTION")
        po = probe_backend(ov["input"], ov["mode"], driver, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(po.status, "REFUSED_SELF_INTERSECTION")
        self.assertEqual(po.refusal_code, "REFUSED_SELF_INTERSECTION")

    def test_ledger_conflict_and_monotonic_evidence(self):
        driver = integrated_driver()
        if driver is None:
            self.skipTest("optional integrated driver not built in this environment")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        c = next(x for x in corpus["cases"] if x["case_id"] == "analytic_L_vertical_x")
        led = LocalReferenceLedger()
        p = probe_backend(c["input"], "physical", driver, {"Water", "Copper"}, BUDGETS, led)
        self.assertTrue(p.validation["pass"])
        exact = led.commit(p)
        self.assertTrue(exact["committed"] and exact["idempotent_replay"] and not exact["conflict"])
        altered = copy.deepcopy(p); altered.proposal_id = "changed-payload-id"
        conflict = led.commit(altered)
        self.assertTrue(conflict["conflict"] and not conflict["committed"] and not conflict["idempotent_replay"])
        self.assertEqual(conflict["reason"], "ID_CONFLICT_CHANGED_PAYLOAD")
        self.assertEqual(conflict["entry"]["proposal_id"], p.proposal_id)
        self.assertEqual(led.snapshot()["entry_count"], 1)
        # Sanitizer and adoption evidence presence/status.
        self.assertTrue(SAN_EVIDENCE.exists())
        san = json.loads(SAN_EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(san["status"], "PASS")
        for k, v in san["targets"].items():
            self.assertEqual(v["status"], "PASS", k)
        self.assertTrue(EVIDENCE.exists())
        ev = json.loads(EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL")
        self.assertTrue(all(ev["checks"].values()), ev.get("checks_failed"))
        self.assertEqual(ev["preserved_statuses"]["GENERAL_MESH_BACKEND"], "EXPERIMENTAL")
        self.assertEqual(ev["preserved_statuses"]["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(ev["preserved_statuses"]["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(ev["preserved_statuses"]["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(ev["preserved_statuses"]["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(ev["preserved_statuses"]["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(ev["preserved_statuses"]["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(ev["preserved_statuses"]["automatic_actuator"])
        self.assertEqual(ev["preserved_statuses"]["SAR_SCHEMA_MATCH"], False)
        self.assertEqual(ev["preserved_statuses"]["SAR_migration"], "PARTIAL")
        self.assertFalse(ev["preserved_statuses"]["runtime_integration"])
        self.assertTrue(ISSUES.exists())
        issues = json.loads(ISSUES.read_text(encoding="utf-8"))
        ids = {i["id"] for i in issues["issues"]}
        self.assertTrue({"B-ISSUE-01", "B-ISSUE-02", "B-ISSUE-03", "B-ISSUE-04", "B-ISSUE-05", "B-ISSUE-06"} <= ids)
        self.assertTrue(BENCH.exists())
        raw = json.loads(BENCH.read_text(encoding="utf-8"))
        self.assertEqual(raw["status"], "MEASURED")
        self.assertEqual(raw["protocol"]["warmup"], 5)
        self.assertEqual(raw["protocol"]["repeats"], 30)
        for g in raw["general_mesh"]:
            self.assertEqual(len(g["adoption_boundary_geometry_end_to_end"]["raw_ms"]), 30)
            self.assertEqual(len(g["adoption_boundary_homogeneous_physical_end_to_end"]["raw_ms"]), 30)
            self.assertEqual(len(g["validation_only_input_and_mass_properties"]["raw_ms"]), 30)
            self.assertEqual(len(g["cpp_integrated_split_core"]["raw_ms"]), 30)
        self.assertEqual(raw["protocol"]["environment"]["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertIn(raw["protocol"]["performance_nonregression"]["verdict"], ("PASS_NONREGRESSION", "INCONCLUSIVE_NOISE"))


if __name__ == "__main__":
    unittest.main()
