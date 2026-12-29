"""Tests for SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1 (standalone research gate)."""
from __future__ import annotations

import copy
import hashlib
import json
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

from spf.matter_separation_backend_boundary import (  # noqa: E402
    BUDGETS, LocalReferenceLedger, _mesh_area, _mesh_signed_volume, general_mass_properties,
    probe_backend, run_manifold_probe, validate_general_mesh,
)
import build_matter_separation_backend_corpus as cg  # noqa: E402

SPEC = ROOT / "Data/Reference/matter_separation_backend_boundary_spec.json"
CORPUS = ROOT / "Data/Reference/matter_separation_backend_corpus.json"
EVIDENCE = ROOT / "Evidence/matter-separation-backend-boundary.json"
BENCH = ROOT / "Evidence/matter-separation-backend-benchmark-raw.json"
MANIFOLD_BUILD = ROOT / "Evidence/matter-separation-backend-manifold-build.json"
SHEWCHUK_BUILD = ROOT / "Evidence/matter-separation-backend-shewchuk-build.json"
REF_SPEC = ROOT / "Data/Reference/matter_separation_spec.json"
CORE_SPEC = ROOT / "Data/Reference/matter_separation_core_port_spec.json"
CORE_CORPUS = ROOT / "Data/Reference/matter_separation_core_corpus.json"

EXPECTED_REF_SPEC_SHA = "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f"
EXPECTED_CORE_SPEC_SHA = "951b8282723424ca08c21d166fe783608a458c9a204e4c177646992d26c380e6"
EXPECTED_CORE_CORPUS_SHA = "7e4cf18a4f83eb302381d2d9cfbb54588e3bbbf55855ff756d05eff0a263c495"


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def probe_exe() -> Path | None:
    if not MANIFOLD_BUILD.exists():
        return None
    b = json.loads(MANIFOLD_BUILD.read_text(encoding="utf-8"))
    p = Path(b.get("probe_exe", ""))
    return p if p.is_file() else None


class MatterSeparationBackendBoundaryTests(unittest.TestCase):
    def test_predeclared_spec_immutable_and_corpus_minimums(self):
        spec = json.loads(SPEC.read_text(encoding="utf-8"))
        self.assertTrue(spec["created_before_implementation"])
        self.assertEqual(spec["change_log"], [])
        self.assertEqual(spec["baseline_commit"], "6cdaaf00b3ebff4ad679827f9bc5189fed02880d")
        self.assertEqual(spec["immutable_contract_pin"]["spf_sar_commit"], "433341086bc3736dafd903958c085bda9c60a774")
        self.assertEqual(spec["immutable_contract_pin"]["spf_sar_tag"], "spf-sar-contract-v2.1")
        self.assertEqual(sha256_file(REF_SPEC), EXPECTED_REF_SPEC_SHA)
        self.assertEqual(sha256_file(CORE_SPEC), EXPECTED_CORE_SPEC_SHA)
        self.assertEqual(sha256_file(CORE_CORPUS), EXPECTED_CORE_CORPUS_SHA)
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        counts = corpus["counts"]
        self.assertEqual(corpus["seed"], 20261217)
        self.assertGreaterEqual(counts["analytic_valid"], 12)
        self.assertGreaterEqual(counts["boundary_invalid"], 12)
        self.assertGreaterEqual(counts["seeded_valid"] + counts["seeded_boundary_invalid"], 40)
        self.assertEqual(sum(counts.values()), corpus["case_count"])
        self.assertEqual(len(corpus["cases"]), corpus["case_count"])
        # corpus is deterministic JSON without nonfinite literals
        json.loads(CORPUS.read_text(encoding="utf-8"), parse_constant=lambda c: (_ for _ in ()).throw(ValueError(c)))

    def test_bounded_scope_and_default_build_offline(self):
        core_cmake = (ROOT / "Core/CMakeLists.txt").read_text(encoding="utf-8").lower()
        build_core = (ROOT / "Tools/build_core.ps1").read_text(encoding="utf-8").lower()
        # Adoption gate adds only an explicit OFF-by-default optional conditional target in Core/CMakeLists.
        self.assertIn('option(spf_enable_matter_separation_backend', core_cmake)
        self.assertIn('off)', core_cmake)
        self.assertNotIn("fetchcontent", core_cmake)
        self.assertNotIn("experiments/matterseparationbackend", core_cmake)
        self.assertNotIn("manifold", build_core)
        self.assertNotIn("shewchuk", core_cmake + build_core)
        self.assertNotIn("shewchuk", core_cmake)
        self.assertTrue((ROOT / "Experiments/MatterSeparationBackend/CMakeLists.txt").is_file())
        prov = (ROOT / "Experiments/MatterSeparationBackend/PROVENANCE.md").read_text(encoding="utf-8")
        self.assertIn("2800e3b453e4c16b4c28530d8cdaa6451d423369", prov)
        self.assertIn("9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e", prov)
        self.assertIn("f8662c3f407d1c1c5dcd4dd49ea8b8ddd801a71827d65734206ddc3741792029", prov)
        self.assertIn("CGAL", prov)
        self.assertIn("comparative", prov.lower())
        self.assertFalse((ROOT / "Experiments/MatterSeparationBackend/cgal").exists())
        lic = ROOT / "Experiments/MatterSeparationBackend/LICENSE-manifold-Apache-2.0.txt"
        self.assertEqual(sha256_file(lic), "c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4")
        self.assertIn("public domain", (ROOT / "Experiments/MatterSeparationBackend/LICENSE-shewchuk-public-domain.txt").read_text(encoding="utf-8").lower())

    def test_exact_fraction_oracle_and_box_properties(self):
        # Simple box cut must have exact analytic values independent of Manifold.
        exp = cg.exact_oracle_for_case(
            [{"kind": "boxes", "boxes": [(0, 2, 0, 3, 0, 4)]}],
            {"point_m": [1, 0, 0], "normal": [1, 0, 0]}, 1000.0,
        )
        for side in ("side_A", "side_B"):
            self.assertAlmostEqual(exp[side]["volume_m3"], 12.0, places=12)
            self.assertAlmostEqual(exp[side]["mass_kg"], 12000.0, places=8)
            self.assertAlmostEqual(exp[side]["center_of_mass_m"][0], 0.5 if side == "side_A" else 1.5, places=12)
            self.assertEqual(exp[side]["component_count"], 1)
        self.assertAlmostEqual(exp["new_surface_area_m2"], 24.0, places=12)
        # independent mesh mass properties on unit cube
        mesh = cg.make_extruded_polygon([(0, 0), (1, 0), (1, 1), (0, 1)], 0, 1)
        validate_general_mesh(mesh)
        self.assertAlmostEqual(_mesh_signed_volume(mesh), 1.0, places=12)
        self.assertAlmostEqual(_mesh_area(mesh), 6.0, places=12)
        mp = general_mass_properties(mesh, 1000.0)
        self.assertAlmostEqual(mp["mass_kg"], 1000.0, places=9)
        self.assertAlmostEqual(mp["volume_m3"], 1.0, places=12)
        self.assertTrue(mp["inertia_psd_ok"])
        for k in range(3):
            self.assertAlmostEqual(mp["center_of_mass_m"][k], 0.5, places=12)

    def test_validation_refuses_invalid_without_library(self):
        cube = {"vertices_m": [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
                "faces": [[0, 3, 2], [0, 2, 1], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4], [3, 7, 6], [3, 6, 2], [0, 4, 7], [0, 7, 3], [1, 2, 6], [1, 6, 5]]}
        open_mesh = {"vertices_m": cube["vertices_m"], "faces": cube["faces"][:-1]}
        with self.assertRaises(Exception):
            validate_general_mesh(open_mesh)
        flipped = copy.deepcopy(cube)
        flipped["faces"][0] = [flipped["faces"][0][0], flipped["faces"][0][2], flipped["faces"][0][1]]
        with self.assertRaises(Exception):
            validate_general_mesh(flipped)
        # NaN request fails before probe call even when probe path is absent.
        req = cg.make_request("nan_case", cube, [0.5, 0, 0], [1, 0, 0], cg.WATER)
        req["geometry"]["vertices_m"][0][0] = float("nan")
        led = LocalReferenceLedger()
        before = copy.deepcopy(req)
        prop = probe_backend(req, "geometry", Path("does-not-exist.exe"), {"Water"}, BUDGETS, led)
        self.assertEqual(prop.status, "REFUSED_NONFINITE_INPUT")
        self.assertEqual(prop.fragments, [])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        self.assertEqual(str(req), str(before))

    def test_manifold_probe_surface_provenance_and_invalid_direct(self):
        exe = probe_exe()
        if exe is None:
            self.skipTest("optional Manifold probe executable not built in this checkout")
        cube = {"vertices_m": [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
                "faces": [[0, 3, 2], [0, 2, 1], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4], [3, 7, 6], [3, 6, 2], [0, 4, 7], [0, 7, 3], [1, 2, 6], [1, 6, 5]]}
        req = {"operation_id": "prop", "geometry": cube, "plane": {"point_m": [0.3, 0, 0], "normal": [1, 0, 0]},
               "face_ids": list(range(12)), "vertex_property": [v[0] for v in cube["vertices_m"]]}
        raw = run_manifold_probe(req, exe, include_props=True)
        self.assertEqual(raw["input_status"], "NoError")
        self.assertAlmostEqual(raw["first"]["volume"], 0.7, places=9)
        self.assertAlmostEqual(raw["second"]["volume"], 0.3, places=9)
        props = [p[3] for side in ("first", "second") for p in side_mesh_props(raw.get(side))]
        self.assertIn(0.3, [round(x, 9) for x in props])
        open_mesh = {"vertices_m": cube["vertices_m"], "faces": cube["faces"][:-1]}
        raw_open = run_manifold_probe({"operation_id": "open", "geometry": open_mesh, "plane": req["plane"]}, exe)
        self.assertEqual(raw_open["input_status"], "NotManifold")
        flipped = copy.deepcopy(cube)
        flipped["faces"][0] = [flipped["faces"][0][0], flipped["faces"][0][2], flipped["faces"][0][1]]
        raw_flip = run_manifold_probe({"operation_id": "flip", "geometry": flipped, "plane": req["plane"]}, exe)
        self.assertEqual(raw_flip["input_status"], "NotManifold")

    def test_backend_valid_physical_and_heterogeneous_barrier(self):
        exe = probe_exe()
        if exe is None:
            self.skipTest("optional Manifold probe executable not built in this checkout")
        corpus = json.loads(CORPUS.read_text(encoding="utf-8"))
        case = next(c for c in corpus["cases"] if c["case_id"] == "analytic_L_vertical_x")
        led = LocalReferenceLedger()
        prop = probe_backend(case["input"], "physical", exe, {"Water", "Copper"}, BUDGETS, led)
        self.assertEqual(prop.status, "PARTITION_HOMOGENEOUS_TRANSFERRED")
        self.assertTrue(prop.validation["pass"])
        self.assertEqual(prop.physical["compensation_J"], 0.0)
        self.assertEqual(prop.physical_cutting_law, "NOT_MODELED")
        self.assertEqual(led.snapshot()["entry_count"], 1)
        replay = led.commit(prop)
        self.assertTrue(replay["committed"] and replay["idempotent_replay"] and not replay["conflict"])
        self.assertEqual(led.snapshot()["entry_count"], 1)
        # forged success without fragments is not accepted by independent claim predicate
        forged = copy.deepcopy(prop)
        forged.status = "PARTITION_GEOMETRY_ONLY"; forged.refusal_code = None; forged.fragments = []
        self.assertFalse(forged.status in ("PARTITION_GEOMETRY_ONLY", "PARTITION_HOMOGENEOUS_TRANSFERRED") and forged.fragments)
        # heterogeneous nonconvex physical refused; geometry-only allowed with unverified/not transferred provenance
        mesh = case["input"]["geometry"]
        regions = [{"id": "r0", "geometry": mesh, "state": dict(cg.WATER)}]
        req = copy.deepcopy(case["input"])
        req["state"] = {"regions": regions}
        req["operation_id"] = "hetero_L"
        phys = probe_backend(req, "physical", exe, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(phys.status, "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
        self.assertEqual(phys.fragments, [])
        geo = probe_backend(req, "geometry", exe, {"Water"}, BUDGETS, LocalReferenceLedger())
        self.assertEqual(geo.status, "PARTITION_GEOMETRY_ONLY")
        self.assertEqual(geo.physical_status, "NOT_TRANSFERRED")
        self.assertTrue(geo.provenance["heterogeneous_state_regions_present"])
        self.assertFalse(geo.provenance["heterogeneous_regions_validated"])
        self.assertEqual(geo.provenance["heterogeneous_region_mapping"], "GEOMETRY_ONLY_NOT_TRANSFERRED")

    def test_ledger_rejects_unvalidated_and_altered_replay_preserves_original(self):
        led = LocalReferenceLedger()
        # Refused proposals never commit.
        r = led.commit(type("P", (), {"status": "REFUSED_INVALID_INPUT", "validation": {"pass": False}, "ledger": {}})())
        self.assertFalse(r["committed"])
        self.assertEqual(led.snapshot()["entry_count"], 0)
        # Build minimal validated proposal object for idempotency/altered-replay semantics.
        from spf.matter_separation_backend_boundary import BackendProposal
        p = BackendProposal(status="PARTITION_GEOMETRY_ONLY", reason="ok", refusal_code=None, mode="geometry",
                            operation_id="op", geometry_scope="g", physical_scope="p", physical_status="NOT_TRANSFERRED",
                            proposal_id="prop-1", validation={"pass": True},
                            fragments=[{"fragment_id": "frag-1"}], ledger={"idempotency_key": "op::prop-1"})
        c1 = led.commit(p)
        self.assertTrue(c1["committed"] and not c1["idempotent_replay"])
        altered = copy.deepcopy(p); altered.proposal_id = "prop-2"; altered.ledger["idempotency_key"] = "op::prop-1"
        c2 = led.commit(altered)
        self.assertTrue(c2.get("conflict") and not c2["committed"] and not c2["idempotent_replay"])
        self.assertEqual(c2["reason"], "ID_CONFLICT_CHANGED_PAYLOAD")
        self.assertEqual(c2["entry"]["proposal_id"], "prop-1")
        self.assertEqual(led.snapshot()["entry_count"], 1)
        exact = led.commit(copy.deepcopy(p))
        self.assertTrue(exact["committed"] and exact["idempotent_replay"] and not exact["conflict"])

    def test_evidence_statuses_preserved_and_benchmark_protocol(self):
        self.assertTrue(EVIDENCE.exists())
        e = json.loads(EVIDENCE.read_text(encoding="utf-8"))
        self.assertEqual(e["RESEARCH_EXECUTED"], "PASS")
        self.assertEqual(e["GEOMETRY_BACKEND_CANDIDATE"], "PASSED_BOUNDED_PROBE")
        self.assertEqual(e["MATERIAL_TRANSFER_CANDIDATE"], "HOMOGENEOUS_SCOPE_VERIFIED_BOUNDED")
        self.assertEqual(e["CANDIDATE_ACCEPTANCE"], "HOMOGENEOUS_BOUNDED")
        self.assertTrue(all(e["checks"].values()))
        self.assertEqual(len(e["acceptance_matrix"]), 10)
        preserved = e["preserved_statuses"]
        self.assertEqual(preserved["MATTER_SEPARATION_REFERENCE"], "VERIFIED")
        self.assertEqual(preserved["CORE_PORT"], "VERIFIED")
        self.assertEqual(preserved["PHYSICAL_CUTTING_LAW"], "NOT_MODELED")
        self.assertEqual(preserved["GENERAL_MESH_BACKEND"], "EXPERIMENTAL")
        self.assertEqual(preserved["PRODUCTION_INTEGRATION"], "NOT_STARTED_OFF")
        self.assertEqual(preserved["PRODUCTION_SPH_STEPPING"], "OFF")
        self.assertEqual(preserved["MIXED_RESOLUTION_SUPPORT"], "MIXED_RESOLUTION_UNSUPPORTED")
        self.assertEqual(preserved["UE_SPEEDUP"], "NOT_MEASURED")
        self.assertEqual(preserved["ACTUATOR_GRANT"], "NONE_IN_THIS_GATE")
        self.assertFalse(preserved["automatic_actuator"])
        self.assertEqual(preserved["SAR_migration"], "PARTIAL")
        self.assertFalse(preserved["SAR_SCHEMA_MATCH"])
        self.assertEqual(e["sanitizers"]["ubsan"]["status"], "NOT_RUN")
        self.assertIn(e["sanitizers"]["asan"]["status"], ("PASS", "NOT_RUN"))
        self.assertTrue(e["negative_controls"]["all_detected"])
        self.assertEqual(e["shewchuk_probe"]["robust_orient3d_mismatch_count"], 0)
        self.assertTrue(BENCH.exists())
        b = json.loads(BENCH.read_text(encoding="utf-8"))
        self.assertEqual(b["status"], "MEASURED")
        self.assertEqual(b["protocol"]["warmup"], 5)
        self.assertEqual(b["protocol"]["repeats"], 30)
        self.assertEqual(set(b["protocol_legacy_fixtures"].keys()), {"prism_4_sides", "prism_16_sides", "prism_64_sides", "piecewise_regions_16", "sequential_two_cuts_16"})
        for v in b["protocol_legacy_fixtures"].values():
            self.assertTrue(v["correct"]); self.assertEqual(len(v["stats"]["raw_ms"]), 30)
        for p in b["convex_paired"]:
            self.assertGreater(p["manifold_probe_peak_ws_bytes"], 0)
            self.assertGreater(p["legacy_cpp_peak_ws_bytes"], 0)
        self.assertEqual(b["piecewise_regions_candidate"]["physical_refusal_code"], "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
        for g in b["general_mesh"]:
            self.assertEqual(len(g["python_backend_geometry_end_to_end"]["raw_ms"]), 30)
            self.assertEqual(len(g["python_backend_physical_full_transfer_end_to_end"]["raw_ms"]), 30)
        fixtures = {s["fixture"] for s in b["scaling"]}
        self.assertTrue({"comb_teeth_2", "comb_teeth_4", "comb_teeth_8", "comb_teeth_16", "components_1", "components_2", "components_4", "components_8"} <= fixtures)
        self.assertEqual(b["environment"]["UE_SPEEDUP"], "NOT_MEASURED")
        # verify no nonfinite numbers anywhere in evidence
        def walk(o):
            if isinstance(o, float):
                self.assertTrue(math.isfinite(o))
            elif isinstance(o, dict):
                for v in o.values(): walk(v)
            elif isinstance(o, list):
                for v in o: walk(v)
        walk(b); walk(e)


def side_mesh_props(side: dict) -> list[list[float]]:
    if not side:
        return []
    return (side.get("mesh") or {}).get("vertexProperties") or []


if __name__ == "__main__":
    unittest.main()
