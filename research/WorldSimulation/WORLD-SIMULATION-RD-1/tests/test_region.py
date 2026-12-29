import copy
import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import region as R


class RegionTests(unittest.TestCase):
    def _uninterrupted(self):
        w = R.new_world()
        R.advance_to(w, 10.0)
        return w

    def test_moving_object_exactly_once_and_conserved(self):
        w = self._uninterrupted()
        self.assertAlmostEqual(w["object"]["x_m"], 150.0, places=9)
        self.assertEqual(w["object"]["region"], "R_B")
        self.assertEqual(len(w["transfers"]), 1)
        self.assertAlmostEqual(w["transfers"][0]["time_s"], 2.5, places=12)
        self.assertEqual(R.total_cargo(w), 50.0)
        self.assertAlmostEqual(w["regions"]["R_A"]["cargo_kg"], 0.0, places=12)
        self.assertAlmostEqual(w["regions"]["R_B"]["cargo_kg"], 50.0, places=12)
        self.assertEqual(R.object_membership_count(w), 1)

    def test_save_load_all_split_times(self):
        ref_hash = R.world_hash(self._uninterrupted())
        for t_save in (0.1, 1.0, 2.4, 2.5, 2.6, 5.0):
            w = R.new_world()
            R.advance_to(w, t_save)
            blob = R.serialize_state(w)
            w2 = R.deserialize_state(blob)
            R.advance_to(w2, 10.0)
            self.assertEqual(R.world_hash(w2), ref_hash, f"split at {t_save}")
            self.assertAlmostEqual(w2["object"]["x_m"], 150.0, places=9)
            self.assertEqual(len(w2["transfers"]), 1)
            self.assertEqual(R.total_cargo(w2), 50.0)

    def test_boundary_ownership_and_unload_reload(self):
        w = R.new_world()
        R.advance_to(w, 2.5)
        self.assertEqual(w["object"]["region"], "R_B")
        self.assertEqual(w["object"]["x_m"], 0.0)
        disk_ra = R.serialize_state(R.snapshot_view(w)["regions"]["R_A"] if False else w["regions"]["R_A"])
        # Unload R_A from memory, continue, then reload from its disk snapshot.
        saved_ra = R.deserialize_state(disk_ra)
        w["regions"]["R_A"] = {"objects": {}, "cargo_kg": 0.0}
        R.advance_to(w, 10.0)
        self.assertEqual(R.object_membership_count(w), 1)
        self.assertEqual(R.total_cargo(w), 50.0)
        w["regions"]["R_A"] = saved_ra
        self.assertEqual(R.total_cargo(w), 50.0)
        self.assertEqual(R.object_membership_count(w), 1)
        self.assertEqual(w["object"]["region"], "R_B")

    def test_backwards_time_rejected(self):
        w = R.new_world()
        R.advance_to(w, 5.0)
        with self.assertRaises(ValueError):
            R.advance_to(w, 4.0)


if __name__ == "__main__":
    unittest.main()
