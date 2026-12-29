import copy
import unittest

from tests import _bootstrap  # noqa: F401
from worldsim import events as EV
from worldsim.canonical import state_hash


def build_log():
    log = EV.EventLog()
    e1 = EV.make_event("entity.created", {"id": "ent_a", "x_m": -5.0, "region": "R_A"}, 0.0, "create-a")
    e2 = EV.make_event("entity.created", {"id": "ent_b", "x_m": 5.0, "region": "R_B"}, 0.0, "create-b")
    e3 = EV.make_event("stock.transferred", {"material": "grain", "from": "src", "to": "dst", "amount_kg": 12.5}, 10.0, "move-1")
    e4 = EV.make_event("entity.moved", {"id": "ent_a", "x_m": 1.0, "region": "R_B"}, 20.0, "move-a")
    e5 = EV.make_event("clock.advanced", {"seconds": 30.0}, 30.0, "clock-1")
    for e in (e1, e2, e3, e4, e5):
        log.append(e)
    return log


class EventsTests(unittest.TestCase):
    def test_snapshot_tail_replay(self):
        log = build_log()
        full = EV.replay_from_genesis(log.events)
        state = EV.new_state()
        k_state = None
        for i, ev in enumerate(log.events):
            EV.apply_event(state, ev)
            if i == 1:
                k_state = copy.deepcopy(state)
        # Snapshot taken after seq 2: build a log copy carrying its head hash.
        snap_log = copy.deepcopy(log)
        snap_log.events = log.events[:2]
        snap_log.head_hash = log.events[1]["event_hash"]
        snap = EV.make_snapshot(k_state, snap_log)
        resumed = EV.replay_from_snapshot(snap, log.tail_after(2))
        self.assertEqual(resumed["state_hash"], full["state_hash"])
        self.assertEqual(resumed["head_hash"], log.head_hash)
        self.assertEqual(resumed["last_seq"], 5)

    def test_duplicate_idempotent(self):
        log = build_log()
        before = len(log.events)
        dup = log.append(EV.make_event("stock.transferred", {"material": "grain", "from": "src", "to": "dst", "amount_kg": 12.5}, 10.0, "move-1"))
        self.assertEqual(dup["status"], "duplicate_noop")
        self.assertEqual(len(log.events), before)
        self.assertEqual(log.next_seq, before + 1)
        # Apply the same event twice to state.
        state = EV.new_state()
        ev = log.events[2]
        EV.apply_event(state, ev)
        once = state_hash(state)
        EV.apply_event(state, ev)
        self.assertEqual(state_hash(state), once)
        self.assertEqual(state["stocks"]["grain"], 12.5)

    def test_conflict_key_rejected(self):
        log = build_log()
        with self.assertRaises(EV.ConflictError):
            log.append(EV.make_event("stock.transferred", {"material": "grain", "from": "src", "to": "dst", "amount_kg": 99.0}, 10.0, "move-1"))
        other = EV.make_event("clock.advanced", {"seconds": 1.0}, 1.0, "clock-1")
        with self.assertRaises(EV.ConflictError):
            log.append(other)

    def test_out_of_order_rejected(self):
        log = EV.EventLog()
        e = EV.make_event("clock.advanced", {"seconds": 1.0}, 1.0, "c1")
        log.append(e)
        e2 = EV.make_event("clock.advanced", {"seconds": 2.0}, 2.0, "c2")
        e2["seq"] = 5
        with self.assertRaises(EV.OutOfOrderError):
            log.append(e2)
        e3 = EV.make_event("clock.advanced", {"seconds": 2.0}, 2.0, "c2")
        with self.assertRaises(EV.OutOfOrderError):
            log.append(e3, expected_seq=4)

    def test_tamper_detected(self):
        log = build_log()
        self.assertEqual(log.verify(), log.head_hash)
        tampered = copy.deepcopy(log.events)
        tampered[2]["payload"]["amount_kg"] = 999.0
        with self.assertRaises(EV.ChainError):
            EV.verify_chain(tampered)
        tampered2 = copy.deepcopy(log.events)
        tampered2[1]["event_hash"] = "f" * 64
        with self.assertRaises(EV.ChainError):
            EV.verify_chain(tampered2)
        bad_schema = EV.EventLog()
        e = EV.make_event("clock.advanced", {"seconds": 1.0}, 1.0, "x")
        e["schema"] = 9
        with self.assertRaises(EV.UnsupportedSchemaVersion):
            bad_schema.append(e)

    def test_schema_migration_preserves_ids(self):
        log = build_log()
        full = EV.replay_from_genesis(log.events)
        state = full["state"]
        legacy = EV.make_legacy_v1_snapshot(state, log)
        self.assertEqual(legacy["schema_version"], 1)
        self.assertIn("stock", legacy["state"])
        migrated = EV.migrate_snapshot(legacy)
        self.assertEqual(migrated["schema_version"], 2)
        self.assertIn("stocks", migrated["state"])
        self.assertEqual(set(migrated["state"]["entities"].keys()), set(state["entities"].keys()))
        self.assertEqual(migrated["state"]["stocks"], state["stocks"])
        self.assertEqual(migrated["state_hash"], state_hash(migrated["state"]))
        again = EV.migrate_snapshot(migrated)
        self.assertEqual(again, migrated)  # idempotent
        with self.assertRaises(EV.UnsupportedSchemaVersion):
            EV.migrate_snapshot({"schema_version": 99, "state": {}, "state_hash": state_hash({})})
        corrupt = copy.deepcopy(legacy)
        corrupt["state"]["stock"]["grain"] = 777.0
        with self.assertRaises(EV.SchemaError):
            EV.migrate_snapshot(corrupt)

    def test_load_order_independent_state_hash(self):
        s1 = {"time_s": 1.0, "entities": {"a": {"x_m": 1.0}, "b": {"x_m": 2.0}}, "stocks": {"grain": 3.0, "flour": 4.0}, "applied": ["e1", "e2"]}
        s2 = {"time_s": 1.0, "entities": {"b": {"x_m": 2.0}, "a": {"x_m": 1.0}}, "stocks": {"flour": 4.0, "grain": 3.0}, "applied": ["e1", "e2"]}
        self.assertEqual(state_hash(s1), state_hash(s2))


if __name__ == "__main__":
    unittest.main()
