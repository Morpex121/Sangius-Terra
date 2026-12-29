import os
import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import store as S


class StoreTests(unittest.TestCase):
    def test_commit_and_recover(self):
        root = S.make_test_root()
        try:
            self.assertTrue(os.path.basename(root).startswith("worldsim-rd-store-"))
            self.assertNotIn("Saved", root)
            st = S.TestStore(root)
            st.commit({"generation_name": "A", "value": 1})
            self.assertEqual(st.recover()["payload"]["generation_name"], "A")
            st.commit({"generation_name": "B", "value": 2})
            got = st.recover()
            self.assertEqual(got["generation"], 2)
            self.assertEqual(got["payload"]["generation_name"], "B")
            self.assertTrue(os.path.exists(st.prev_manifest_path))
        finally:
            S.TestStore(root).cleanup()

    def test_crash_points_recover_last_committed(self):
        expected_after_commit = {"after_manifest": "B"}
        for crash_at in S.CRASH_POINTS:
            for trial in range(5):
                root = S.make_test_root()
                try:
                    st = S.TestStore(root)
                    st.commit({"generation_name": "A", "value": 1})
                    try:
                        st.commit({"generation_name": "B", "value": 2}, crash_at=crash_at)
                        raised = False
                    except S.SimulatedCrash as exc:
                        raised = True
                        self.assertEqual(exc.point, crash_at)
                    self.assertTrue(raised, f"crash point {crash_at} did not crash")
                    # New process/store instance recovers from disk only.
                    recovered = S.TestStore(root).recover()
                    expected_name = expected_after_commit.get(crash_at, "A")
                    self.assertEqual(recovered["payload"]["generation_name"], expected_name,
                                     f"crash {crash_at} trial {trial}")
                finally:
                    S.TestStore(root).cleanup()

    def test_corrupt_latest_falls_back_or_fails_closed(self):
        # Corrupt latest without previous manifest -> explicit StoreCorrupt.
        root = S.make_test_root()
        try:
            st = S.TestStore(root)
            st.commit({"generation_name": "A", "value": 1})
            with open(st._gen_path(1), "wb") as f:
                f.write(b"{corrupt")
            with self.assertRaises(S.StoreCorrupt):
                st.recover()
        finally:
            S.TestStore(root).cleanup()
        # Corrupt latest with previous valid manifest -> fall back to previous.
        root = S.make_test_root()
        try:
            st = S.TestStore(root)
            st.commit({"generation_name": "A", "value": 1})
            st.commit({"generation_name": "B", "value": 2})
            with open(st._gen_path(2), "wb") as f:
                f.write(b"{\"tampered\": true}")
            recovered = st.recover()
            self.assertEqual(recovered["generation"], 1)
            self.assertEqual(recovered["payload"]["generation_name"], "A")
            # Corrupt current manifest -> prev manifest still recovers A.
            with open(st.manifest_path, "wb") as f:
                f.write(b"{broken")
            recovered2 = st.recover()
            self.assertEqual(recovered2["generation"], 1)
            self.assertEqual(recovered2["payload"]["generation_name"], "A")
        finally:
            S.TestStore(root).cleanup()


if __name__ == "__main__":
    unittest.main()
