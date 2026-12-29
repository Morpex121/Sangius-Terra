"""Unit tests for the portable CPU reference core (stdlib unittest). Run from package root:
python -m unittest discover -s tests -v
"""
import pathlib
import sys
import unittest

PKG = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PKG / "tools"))
import matter_core as mc
import analytic_oracle as oracle


class TestThermal(unittest.TestCase):
    def test_initial_state_liquid_293(self):
        s = mc.MatterState.from_temperature("Water", 1.0, 293.0)
        th = s.thermal_summary()["components"][0]
        self.assertEqual(th["phase"], "Liquid")
        self.assertEqual(th["solid_fraction"], 0.0)
        self.assertAlmostEqual(s.enthalpy_J(), oracle.oracle_h(293.0, oracle.WATER), places=6)

    def test_partial_phase_plateaus(self):
        P = mc.APPROVED_PROPERTIES["Water"]
        A = mc._anchors(P)
        mid = mc.state_from_enthalpy(0.5 * (A["hm0"] + A["hm1"]), P)
        self.assertEqual(mid["temperature_K"], 273.0)
        self.assertAlmostEqual(mid["solid_fraction"], 0.5)
        self.assertAlmostEqual(mid["liquid_fraction"], 0.5)
        midb = mc.state_from_enthalpy(0.5 * (A["hb0"] + A["hb1"]), P)
        self.assertEqual(midb["temperature_K"], 373.0)
        self.assertAlmostEqual(midb["gas_fraction"], 0.5)

    def test_cycle_50_reversibility(self):
        P = mc.APPROVED_PROPERTIES["Water"]
        q = mc.enthalpy_of_temperature(260.17572, P) - mc.enthalpy_of_temperature(293.0, P)
        s = mc.MatterState.from_temperature("Water", 1.0, 293.0)
        h0 = s.enthalpy_J()
        for i in range(50):
            s.add_heat(q, "Cool", f"c{i}"); s.add_heat(-q, "Heat", f"h{i}")
        self.assertLessEqual(abs(s.enthalpy_J() - h0), 1e-9)
        self.assertEqual(s.thermal_summary()["components"][0]["phase"], "Liquid")

    def test_zero_flux_equal_temperature(self):
        a = mc.MatterState.from_temperature("Water", 1.0, 300.0, state_id="a")
        b = mc.MatterState.from_temperature("Water", 2.0, 300.0, state_id="b")
        j = a.to_json() + b.to_json()
        r = mc.contact_step(a, b, 1.0, 100.0, "eq")
        self.assertEqual(r["Q_hot_to_cold_J"], 0.0)
        self.assertEqual(j, a.to_json() + b.to_json())

    def test_unknown_material_refused(self):
        with self.assertRaises(mc.MatterError):
            mc.MatterState.from_temperature("Unobtainium", 1.0, 293.0)


class TestSeparationJoin(unittest.TestCase):
    def test_merge_conservation_and_damage(self):
        a = mc.MatterState.from_temperature("Water", 1.0, 280.0, state_id="a")
        b = mc.MatterState.from_temperature("Water", 2.0, 300.0, state_id="b")
        a.momentum_kg_m_s = (3.0, 0.0, 0.0); b.momentum_kg_m_s = (-1.0, 0.0, 0.0)
        a.components[0].damage = 0.25; b.components[0].damage = 0.5
        m = mc.merge_inelastic(a, b, "op")
        self.assertAlmostEqual(m.mass_kg(), 3.0)
        self.assertAlmostEqual(m.momentum_kg_m_s[0], 2.0)
        self.assertAlmostEqual(m.components[0].damage, 0.5)
        entry = [e for e in m.ledger if e["event"] == "InelasticMerge"][0]
        self.assertAlmostEqual(entry["delta_energy_J"], (a.kinetic_energy_J() + b.kinetic_energy_J()) - m.kinetic_energy_J())

    def test_split_replay_rollback(self):
        st = mc.StateStore()
        st.put_initial(mc.MatterState.from_temperature("Water", 1.0, 293.0, state_id="s"))
        st.prepare("t", 0, {"op": "add_heat", "state_id": "s", "Q_J": 100.0})
        self.assertEqual(st.commit("t")["status"], "COMMITTED")
        j = st.states["s"].to_json()
        st.prepare("t", 0, {"op": "add_heat", "state_id": "s", "Q_J": 100.0})
        self.assertEqual(st.commit("t")["status"], "NOOP_EXACT_REPLAY")
        self.assertEqual(j, st.states["s"].to_json())


if __name__ == "__main__":
    unittest.main()
