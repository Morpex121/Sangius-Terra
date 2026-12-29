from __future__ import annotations

import csv
import hashlib
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.catalog import get_catalog  # noqa: E402
from spf.knowledge import SpfError  # noqa: E402
from spf.material_functions import (  # noqa: E402
    FUNCTIONS_PATH,
    evaluate_material_property,
    list_property_functions,
)
from spf.material_functions_oracle import evaluate_property_oracle  # noqa: E402

FIXTURE = ROOT / "Tests" / "fixtures" / "material-functions-fixture.json"
BAD_SCHEMA = ROOT / "Tests" / "fixtures" / "material-functions-bad-schema.json"


class MaterialFunctionsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.cat = get_catalog()
        cls.prod_doc = json.loads(FUNCTIONS_PATH.read_text(encoding="utf-8"))
        cls.fixture_doc = json.loads(FIXTURE.read_text(encoding="utf-8"))
        cls.csv_path = ROOT / "Data" / "Materials" / "materials.csv"
        with cls.csv_path.open("r", encoding="utf-8-sig", newline="") as f:
            cls.rows = list(csv.DictReader(f))

    def test_catalog_backward_compatibility_and_boolean_values(self) -> None:
        raw = self.csv_path.read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(), "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69")
        self.assertEqual(len(self.cat.rows()), len(self.rows))
        self.assertEqual(len(self.cat.columns), 38)
        self.assertEqual(self.cat.metadata["row_count"], len(self.rows))
        # Existing boolean parsing and flags are unchanged.
        flammable_values = {r["flammable"].strip() for r in self.rows}
        self.assertIn("0", flammable_values)
        self.assertTrue(any(v.lower() in {"1", "true", "yes"} for v in flammable_values))
        for rec in self.cat.rows():
            self.assertIsInstance(rec["flammable"], bool)
            self.assertIsInstance(rec["flags"], list)
        # Existing catalog query/capability path remains functional.
        res = self.cat.search(id_exact="Water")
        self.assertEqual(res["total"], 1)
        self.assertEqual(res["items"][0]["id"], "Water")

    def test_production_extension_is_catalog_derived(self) -> None:
        listing = list_property_functions()
        self.assertEqual(listing["status"], "OK")
        self.assertEqual(listing["schema_version"], "1.0")
        self.assertEqual(listing["extension_version"], "1.0.0")
        self.assertEqual(listing["function_count"], 4)
        for fn in self.prod_doc["functions"]:
            self.assertTrue(fn["provenance"]["source"])
            self.assertEqual(fn["uncertainty"], "NOT_PROVIDED_BY_SOURCE")
            self.assertFalse(fn["extrapolation_policy"] not in {"refuse", "clamp"})

        prod = evaluate_material_property("Copper", function_id="Copper.thermal_conductivity")
        self.assertTrue(prod["verified"], prod)
        self.assertEqual(prod["result"]["status"], "OK")
        self.assertAlmostEqual(prod["result"]["value"], 401.0)
        self.assertEqual(prod["result"]["unit"], "W/(m*K)")
        self.assertEqual(prod["result"]["provenance"]["source"], "Data/Materials/materials.csv")

        dens = evaluate_material_property("Copper", function_id="Copper.density")
        self.assertAlmostEqual(dens["result"]["value"], float(self.cat.get("Copper")["raw"]["density"]))
        wdens = evaluate_material_property("Water", function_id="Water.density")
        self.assertAlmostEqual(wdens["result"]["value"], float(self.cat.get("Water")["raw"]["density"]))

    def test_phase_table_matches_catalog_and_refuses_unknown_phase(self) -> None:
        water_raw = self.cat.get("Water")["raw"]
        expected = {
            "Solid": float(water_raw["specific_heat_solid"]),
            "Liquid": float(water_raw["specific_heat_liquid"]),
            "Gas": float(water_raw["specific_heat_gas"]),
        }
        for phase, value in expected.items():
            run = evaluate_material_property(
                "Water", function_id="Water.specific_heat_by_phase", state={"phase": phase}
            )
            self.assertTrue(run["verified"], run)
            self.assertEqual(run["result"]["status"], "OK")
            self.assertAlmostEqual(run["result"]["value"], value)
            self.assertEqual(run["result"]["unit"], "J/(kg*K)")
        missing = evaluate_material_property("Water", function_id="Water.specific_heat_by_phase")
        self.assertTrue(missing["verified"], missing)
        self.assertEqual(missing["result"]["status"], "MISSING_STATE_VARIABLE")
        self.assertIsNone(missing["result"]["value"])
        bad = evaluate_material_property(
            "Water", function_id="Water.specific_heat_by_phase", state={"phase": "Plasma"}
        )
        self.assertTrue(bad["verified"], bad)
        self.assertEqual(bad["result"]["status"], "OUT_OF_RANGE")
        self.assertTrue(bad["result"]["validity"]["out_of_range"])

    def test_implicit_catalog_constant_matches_source_and_honors_missing(self) -> None:
        copper = evaluate_material_property("Copper", "density")
        self.assertTrue(copper["verified"], copper)
        self.assertEqual(copper["result"]["status"], "OK")
        self.assertAlmostEqual(copper["result"]["value"], 8960.0)
        self.assertEqual(copper["result"]["unit"], "kg/m^3")
        kth = evaluate_material_property("Copper", "kth")
        self.assertAlmostEqual(kth["result"]["value"], 401.0)
        missing = evaluate_material_property("Copper", "t_boil")
        self.assertTrue(missing["verified"], missing)
        self.assertEqual(missing["result"]["status"], "DATA_MISSING")
        self.assertIsNone(missing["result"]["value"])
        self.assertEqual(missing["result"]["error"]["code"], "CATALOG_FIELD_ZERO_MISSING")

    def test_fixture_families_match_independent_oracle(self) -> None:
        cases = [
            ("Copper", None, None, "Copper.constant_test", {}, "OK", 123.5, None),
            ("Water", None, None, "Water.thermal_conductivity_linear_test", {"temperature_K": 323}, "OK", 0.615, None),
            ("Water", None, None, "Water.thermal_conductivity_linear_test", {"temperature_K": 400}, "OUT_OF_RANGE", None, "INPUT_OUT_OF_RANGE"),
            ("Water", None, None, "Water.thermal_conductivity_linear_test", {}, "MISSING_STATE_VARIABLE", None, "MISSING_STATE_VARIABLE"),
            ("Copper", None, None, "Copper.conductivity_tabulated_clamp", {"temperature_K": 400}, "OK", 390.0, None),
            ("Copper", None, None, "Copper.conductivity_tabulated_clamp", {"temperature_K": 600}, "OK", 380.0, None),
            ("Water", None, None, "Water.piecewise_test", {"temperature_K": 272}, "OK", 2217.0, None),
            ("Water", None, None, "Water.piecewise_test", {"temperature_K": 300}, "OK", 4217.0, None),
            ("Water", None, None, "Water.piecewise_test", {"temperature_K": 373}, "OK", 2067.0, None),
            ("Water", None, None, "Water.piecewise_test", {"temperature_K": 269}, "OUT_OF_RANGE", None, "INPUT_OUT_OF_RANGE"),
            ("Copper", None, None, "Copper.composition_test_mass", {"comp_Fe": 0.25, "comp_C": 0.75}, "OK", 77.5, None),
            ("Copper", None, None, "Copper.composition_test_volume", {"comp_Fe": 0.25, "comp_C": 0.75}, "OK", 77.5, None),
            ("Copper", None, None, "Copper.composition_test_mass", {"comp_Fe": 0.2, "comp_C": 0.7}, "INVALID_STATE", None, "COMPOSITION_WEIGHTS_NOT_NORMALIZED"),
            ("Copper", None, None, "Copper.composition_test_mass", {"comp_Fe": -0.25, "comp_C": 1.25}, "INVALID_STATE", None, "NEGATIVE_COMPOSITION_WEIGHT"),
            ("Copper", None, None, "Copper.damage_test", {"damage": 0}, "OK", 400.0, None),
            ("Copper", None, None, "Copper.damage_test", {"damage": 0.5}, "OK", 225.0, None),
            ("Copper", None, None, "Copper.damage_test", {"damage": 1}, "OK", 50.0, None),
            ("Copper", None, None, "Copper.damage_test", {"damage": 1.2}, "OUT_OF_RANGE", None, "DAMAGE_OUT_OF_RANGE"),
            ("Copper", None, None, "Copper.damage_test", {"damage": "abc"}, "INVALID_STATE", None, "INVALID_STATE_VARIABLE"),
            ("Water", None, None, "Water.phase_specific_heat_test", {"phase": "Liquid"}, "OK", 4217.0, None),
        ]
        for material, prop, _as_cli, function_id, state, expected_status, expected_value, expected_code in cases:
            with self.subTest(function=function_id, state=state):
                run = evaluate_material_property(
                    material, prop, state, function_id=function_id, functions_path=FIXTURE
                )
                self.assertTrue(run["verified"], run)
                res = run["result"]
                self.assertEqual(res["status"], expected_status)
                if expected_value is not None:
                    self.assertAlmostEqual(res["value"], expected_value, places=9)
                    self.assertTrue(res["has_value"])
                else:
                    self.assertIsNone(res["value"])
                    self.assertFalse(res["has_value"])
                if expected_code:
                    self.assertEqual(res["error"]["code"], expected_code)

    def test_fixture_clamped_flag_and_oracle_direct(self) -> None:
        run = evaluate_material_property(
            "Copper", function_id="Copper.conductivity_tabulated_clamp",
            state={"temperature_K": 600}, functions_path=FIXTURE,
        )
        self.assertTrue(run["verified"])
        self.assertTrue(run["result"]["validity"]["clamped"])
        self.assertTrue(run["result"]["validity"]["out_of_range"])
        self.assertIn("CLAMPED_OUT_OF_RANGE", run["result"]["warnings"])
        # Oracle can be called directly without C++ as an independent check.
        oracle = evaluate_property_oracle(
            self.cat.get("Water"), self.fixture_doc, material_id="Water",
            function_id="Water.thermal_conductivity_linear_test", state={"temperature_K": "348"},
        )
        self.assertEqual(oracle["status"], "OK")
        self.assertAlmostEqual(oracle["value"], 0.55 + (0.68 - 0.55) * 0.75)

    def test_invalid_configuration_and_identity_errors(self) -> None:
        with self.assertRaises(SpfError) as ctx:
            list_property_functions(BAD_SCHEMA)
        self.assertEqual(ctx.exception.code, "UNSUPPORTED_SCHEMA_VERSION")
        with self.assertRaises(SpfError):
            evaluate_material_property("Copper", function_id="NoSuchFunction")
        with self.assertRaises(SpfError):
            evaluate_material_property("Copper", function_id="Water.specific_heat_by_phase", state={"phase": "Liquid"})
        with self.assertRaises(SpfError):
            evaluate_material_property("NoSuchMaterial", "density")
        with self.assertRaises(SpfError):
            evaluate_material_property("Copper")

    def test_cli_property_parity_and_list(self) -> None:
        cli = [sys.executable, str(ROOT / "CLI" / "spf.py"), "--compact"]
        run = subprocess.run(
            cli + ["property", "--material", "Copper", "--function", "Copper.thermal_conductivity"],
            cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=30,
        )
        self.assertEqual(run.returncode, 0, run.stderr)
        payload = json.loads(run.stdout)
        self.assertTrue(payload["verified"], payload)
        self.assertAlmostEqual(payload["result"]["value"], 401.0)
        self.assertEqual(payload["result"]["unit"], "W/(m*K)")
        listing = subprocess.run(
            cli + ["property", "--list"], cwd=str(ROOT), capture_output=True, text=True,
            encoding="utf-8", timeout=30,
        )
        self.assertEqual(listing.returncode, 0, listing.stderr)
        self.assertEqual(json.loads(listing.stdout)["function_count"], 4)
        out_of_range = subprocess.run(
            cli + ["property", "--material", "Water", "--function", "Water.power",
                   "--functions", str(FIXTURE), "--state", "temperature_K=400"],
            cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", timeout=30,
        )
        # Unknown function id is a structured CLI error with exit code 2.
        self.assertEqual(out_of_range.returncode, 2)
        self.assertEqual(json.loads(out_of_range.stdout)["error"]["code"], "INVALID_INPUT")


if __name__ == "__main__":
    unittest.main()
