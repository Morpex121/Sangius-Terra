import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import worldgen


class WorldgenTests(unittest.TestCase):
    def test_determinism_and_seed_sensitivity(self):
        a = worldgen.generate(1337)
        b = worldgen.generate(1337)
        self.assertEqual(a["state_hash"], b["state_hash"])
        self.assertEqual(a["state"], b["state"])
        self.assertGreater(a["stats"]["chunks"], 700)
        self.assertGreater(a["stats"]["settlements"], 0)
        hashes = [worldgen.generate(s)["state_hash"] for s in (1337, 2024, 77, 99991)]
        self.assertEqual(len(set(hashes)), 4)

    def test_order_independence(self):
        base = worldgen.generate(1337)["state_hash"]
        coords = worldgen.all_disc_coords()
        orders = [list(reversed(coords)), coords[137:] + coords[:137]]
        # Deterministic interleave permutation.
        evens = coords[::2]
        odds = coords[1::2]
        orders.append(list(reversed(odds)) + evens)
        for order in orders:
            self.assertEqual(worldgen.generate(1337, chunk_order=order)["state_hash"], base)

    def test_resolution_independence(self):
        resolutions = (256, 128, 64, 32)
        grids = {r: worldgen.sample_height_points(1337, r) for r in resolutions}
        fine = {(p["x_m"], p["y_m"]): p["height_m"] for p in grids[32]["points"]}
        for r in resolutions:
            for p in grids[r]["points"]:
                key = (p["x_m"], p["y_m"])
                self.assertIn(key, fine)
                self.assertEqual(p["height_m"], fine[key], f"resolution {r} mismatch at {key}")

    def test_negative_order_rejected(self):
        coords = worldgen.all_disc_coords()
        with self.assertRaises(ValueError):
            worldgen.generate(1337, chunk_order=coords[:-1])
        with self.assertRaises(ValueError):
            worldgen.generate(1337, chunk_order=coords + [(999, 999)])


if __name__ == "__main__":
    unittest.main()
