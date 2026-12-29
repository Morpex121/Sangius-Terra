"""Offline benchmark/evidence runner for WORLD-SIMULATION-RD-1 (stdlib only)."""
from __future__ import annotations

import argparse
import copy
import json
import math
import os
import platform
import random
import statistics
import subprocess
import sys
import time
import tracemalloc

from . import worldgen, events as EV, region as REG, economy as ECON, agents as AG, society as SOC, store as ST
from .canonical import canonical_json, sha256_hex

RD_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PROTO_DIR = os.path.join(RD_ROOT, "prototype")


def percentile(vals: list[float], p: float) -> float:
    s = sorted(vals)
    k = max(1, int(math.ceil(p / 100.0 * len(s))))
    return s[min(len(s), k) - 1]


def measure(fn, reps: int = 3, warmup: int = 1, want_memory: bool = False) -> tuple:
    for _ in range(warmup):
        fn()
    times = []
    res = None
    for _ in range(reps):
        t0 = time.perf_counter()
        res = fn()
        times.append(time.perf_counter() - t0)
    peak = None
    if want_memory:
        tracemalloc.start()
        fn()
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
    stats = {
        "reps": reps,
        "times_s": times,
        "p50_s": percentile(times, 50),
        "p95_s": percentile(times, 95),
        "min_s": min(times),
        "max_s": max(times),
        "peak_bytes": peak,
    }
    return res, stats


def write_json(path: str, obj) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(obj, ensure_ascii=True, indent=2, sort_keys=True))
        f.write("\n")


def benchmark_worldgen() -> dict:
    seeds = [1337, 2024, 77, 99991]
    seed_hashes = {}
    for s in seeds:
        res, stats = measure(lambda s=s: worldgen.generate(s), reps=3, want_memory=True)
        seed_hashes[str(s)] = {"state_hash": res["state_hash"], "stats": res["stats"], "timing": stats}
    base = worldgen.generate(1337)["state_hash"]
    coords = worldgen.all_disc_coords()
    orders = {
        "reversed": list(reversed(coords)),
        "rotated_137": coords[137:] + coords[:137],
        "odds_reversed_evens": list(reversed(coords[1::2])) + coords[::2],
    }
    perm = {}
    for name, order in orders.items():
        h = worldgen.generate(1337, chunk_order=order)["state_hash"]
        perm[name] = {"hash": h, "matches_base": h == base}
    resolutions = {}
    for r in (256, 128, 64, 32):
        g = worldgen.sample_height_points(1337, r)
        resolutions[str(r)] = {"points": len(g["points"]), "hash": g["hash"]}
    # Cross-resolution equality at common points.
    fine = {(p["x_m"], p["y_m"]): p["height_m"] for p in worldgen.sample_height_points(1337, 32)["points"]}
    res_equal = True
    for r in (256, 128, 64, 32):
        for p in worldgen.sample_height_points(1337, r)["points"]:
            if fine.get((p["x_m"], p["y_m"])) != p["height_m"]:
                res_equal = False
    return {"seeds": seed_hashes, "distinct_seed_hashes": len({v["state_hash"] for v in seed_hashes.values()}),
            "order_permutations": perm, "all_permutations_match": all(v["matches_base"] for v in perm.values()),
            "resolutions": resolutions, "resolution_common_points_equal": res_equal}


def benchmark_events() -> dict:
    log = EV.EventLog()
    evs = [
        EV.make_event("entity.created", {"id": "ent_a", "x_m": -5.0, "region": "R_A"}, 0.0, "create-a"),
        EV.make_event("entity.created", {"id": "ent_b", "x_m": 5.0, "region": "R_B"}, 0.0, "create-b"),
        EV.make_event("stock.transferred", {"material": "grain", "from": "src", "to": "dst", "amount_kg": 12.5}, 10.0, "move-1"),
        EV.make_event("entity.moved", {"id": "ent_a", "x_m": 1.0, "region": "R_B"}, 20.0, "move-a"),
        EV.make_event("clock.advanced", {"seconds": 30.0}, 30.0, "clock-1"),
    ]
    for e in evs:
        log.append(e)
    full = EV.replay_from_genesis(log.events)
    k_state = EV.new_state()
    for ev in log.events[:2]:
        EV.apply_event(k_state, ev)
    snap_log = copy.deepcopy(log)
    snap_log.events = log.events[:2]
    snap_log.head_hash = log.events[1]["event_hash"]
    snap = EV.make_snapshot(k_state, snap_log)
    resumed = EV.replay_from_snapshot(snap, log.tail_after(2))
    dup = log.append(evs[2])
    tamper_ok = False
    tampered = copy.deepcopy(log.events)
    tampered[2]["payload"]["amount_kg"] = 999.0
    try:
        EV.verify_chain(tampered)
    except EV.ChainError:
        tamper_ok = True
    legacy = EV.make_legacy_v1_snapshot(full["state"], log)
    migrated = EV.migrate_snapshot(legacy)
    migrated_twice = EV.migrate_snapshot(migrated)
    unknown_ok = False
    try:
        EV.migrate_snapshot({"schema_version": 99, "state": {}, "state_hash": EV.state_hash({})})
    except EV.UnsupportedSchemaVersion:
        unknown_ok = True
    return {
        "events": len(log.events), "head_hash": log.head_hash,
        "full_replay_hash": full["state_hash"], "snapshot_tail_hash": resumed["state_hash"],
        "replay_equals_full": full["state_hash"] == resumed["state_hash"],
        "duplicate_append_status": dup["status"], "seq_after_duplicate": log.next_seq - 1,
        "tamper_detected": tamper_ok,
        "migration_preserves_ids": set(migrated["state"]["entities"].keys()) == set(full["state"]["entities"].keys()),
        "migration_idempotent": migrated == migrated_twice,
        "migration_unknown_version_fail_closed": unknown_ok,
    }


def benchmark_region() -> dict:
    ref = REG.new_world()
    REG.advance_to(ref, 10.0)
    ref_hash = REG.world_hash(ref)
    splits = {}
    for t_save in (0.1, 1.0, 2.4, 2.5, 2.6, 5.0):
        w = REG.new_world()
        REG.advance_to(w, t_save)
        w2 = REG.deserialize_state(REG.serialize_state(w))
        REG.advance_to(w2, 10.0)
        splits[str(t_save)] = {"hash": REG.world_hash(w2), "matches": REG.world_hash(w2) == ref_hash,
                               "transfers": len(w2["transfers"]), "cargo": REG.total_cargo(w2)}
    return {
        "final_x_m": ref["object"]["x_m"], "final_region": ref["object"]["region"],
        "crossing_time_s": ref["transfers"][0]["time_s"], "transfer_count": len(ref["transfers"]),
        "total_cargo_kg": REG.total_cargo(ref), "membership_count": REG.object_membership_count(ref),
        "state_hash": ref_hash, "splits": splits,
    }


def benchmark_store() -> dict:
    crash_summary = {}
    for crash_at in ST.CRASH_POINTS:
        results = []
        for trial in range(5):
            root = ST.make_test_root()
            try:
                st = ST.TestStore(root)
                st.commit({"generation_name": "A", "value": 1})
                raised = False
                try:
                    st.commit({"generation_name": "B", "value": 2}, crash_at=crash_at)
                except ST.SimulatedCrash:
                    raised = True
                recovered = ST.TestStore(root).recover()
                expected = "B" if crash_at == "after_manifest" else "A"
                results.append({"raised": raised, "recovered": recovered["payload"]["generation_name"],
                                "ok": raised and recovered["payload"]["generation_name"] == expected})
            finally:
                ST.TestStore(root).cleanup()
        crash_summary[crash_at] = {"trials": len(results), "ok": sum(1 for r in results if r["ok"]),
                                   "all_ok": all(r["ok"] for r in results)}
    root = ST.make_test_root()
    corrupt_no_prev = False
    try:
        st = ST.TestStore(root)
        st.commit({"generation_name": "A"})
        with open(st._gen_path(1), "wb") as f:
            f.write(b"{corrupt")
        try:
            st.recover()
        except ST.StoreCorrupt:
            corrupt_no_prev = True
    finally:
        ST.TestStore(root).cleanup()
    root = ST.make_test_root()
    fallback = None
    try:
        st = ST.TestStore(root)
        st.commit({"generation_name": "A"})
        st.commit({"generation_name": "B"})
        with open(st._gen_path(2), "wb") as f:
            f.write(b"{\"tampered\":true}")
        fallback = st.recover()["payload"]["generation_name"]
    finally:
        ST.TestStore(root).cleanup()
    return {"crash_points": crash_summary,
            "total_trials": sum(v["trials"] for v in crash_summary.values()),
            "all_crash_trials_ok": all(v["all_ok"] for v in crash_summary.values()),
            "corrupt_latest_no_prev_fail_closed": corrupt_no_prev,
            "corrupt_latest_with_prev_fallback": fallback,
            "root_prefix": "worldsim-rd-store- (OS temp, separate from production Saved)"}


def benchmark_economy() -> dict:
    net = ECON.make_default_network()
    oracle, oracle_stats = measure(lambda: ECON.simulate_event_driven(net), reps=3, warmup=1, want_memory=True)
    total_source = sum(v["source_in"] for v in oracle["ledger"].values())

    def rel_err(r):
        e = 0.0
        for m in net.materials:
            e = max(e, abs(r["stocks"][m] - oracle["stocks"][m]))
            for key in ("source_in", "sink_out", "process_in", "process_out"):
                e = max(e, abs(r["ledger"][m][key] - oracle["ledger"][m][key]))
        return e / max(1.0, total_source)

    full = {}
    for dt in (3600, 600, 60, 10, 1):
        res, st = measure(lambda dt=dt: ECON.simulate_full_tick(net, dt), reps=3, warmup=1,
                          want_memory=(dt in (60, 1)))
        full[str(dt)] = {"model": "full_tick", "dt_s": dt, "steps": res["steps"],
                         "error_rel": rel_err(res), "stocks": res["stocks"],
                         "ledger_residual": res["ledger_residual"], "timing": st}
    agg = {}
    for dt in (3600, 21600, 86400):
        res, st = measure(lambda dt=dt: ECON.simulate_full_tick(net, dt), reps=3, warmup=1)
        agg[str(dt)] = {"model": "aggregated_coarse_step", "dt_s": dt, "steps": res["steps"],
                        "error_rel": rel_err(res), "stocks": res["stocks"],
                        "ledger_residual": res["ledger_residual"], "timing": st}
    tank_cases = []
    for initial, inflow, outflow, horizon in [(100.0, 2.0, 1.0, 50.0), (10.0, 0.5, 2.0, 30.0),
                                              (0.0, 1.0, 1.0, 100.0), (5.0, 1.0, 3.0, 2.0)]:
        tnet = ECON.single_tank_network(initial, inflow, outflow, horizon)
        r = ECON.simulate_event_driven(tnet)
        ana = ECON.single_tank_analytic(initial, inflow, outflow, horizon)
        scale = max(1.0, ana["cum_in"] + initial)
        tank_cases.append({
            "initial": initial, "inflow": inflow, "outflow": outflow, "horizon": horizon,
            "stock_error_rel": abs(r["stocks"]["water"] - ana["stock"]) / scale,
            "sink_error_rel": abs(r["ledger"]["water"]["sink_out"] - ana["cum_out"]) / scale,
        })
    trace = ECON.causal_trace(net, oracle)
    # Transition schedules (spec: 20 schedules, seed 424242, active dt=1 vs remote event).
    horizon = 86400.0
    tnet = ECON.make_default_network(horizon_s=horizon)
    toracle = ECON.simulate_event_driven(tnet, horizon=horizon)
    tsource = sum(v["source_in"] for v in toracle["ledger"].values())
    rng = random.Random(424242)
    cuts = sorted(rng.uniform(0.0, horizon) for _ in range(19))
    bounds = [0.0] + cuts + [horizon]
    worst_err = 0.0
    worst_clock = 0.0
    worst_res = 0.0
    mode_counts = {"active": 0, "event": 0}
    for trial in range(20):
        sim = ECON.EconomySim(tnet)
        for i in range(len(bounds) - 1):
            mode = "active" if rng.random() < 0.35 else "event"
            mode_counts[mode] += 1
            if mode == "active":
                sim.advance_active(bounds[i + 1], 1.0)
            else:
                sim.advance_event(bounds[i + 1])
        r = ECON.result_dict(sim)
        worst_clock = max(worst_clock, abs(r["total_integrated_s"] - horizon))
        worst_res = max(worst_res, r["ledger_residual"]["worst_rel"])
        e = 0.0
        for m in tnet.materials:
            e = max(e, abs(r["stocks"][m] - toracle["stocks"][m]))
            e = max(e, abs(r["ledger"][m]["source_in"] - toracle["ledger"][m]["source_in"]))
        worst_err = max(worst_err, e / max(1.0, tsource))
    return {
        "event_driven": {"steps": oracle["steps"], "stocks": oracle["stocks"],
                         "ledger_residual": oracle["ledger_residual"], "timing": oracle_stats,
                         "state_hash": oracle["state_hash"]},
        "full_tick": full, "aggregated": agg, "single_tank_analytic_cases": tank_cases,
        "causal_trace": trace,
        "transitions": {"schedules": 20, "seed": 424242, "horizon_s": horizon,
                        "mode_intervals": mode_counts, "worst_clock_error_s": worst_clock,
                        "worst_ledger_residual_rel": worst_res, "worst_state_error_rel": worst_err},
    }


def benchmark_agents() -> dict:
    ev_res, ev_stats = measure(lambda: AG.run_event_driven(40, 11), reps=3, warmup=1, want_memory=True)
    full = {}
    for dt in (60, 10, 1):
        r, st = measure(lambda dt=dt: AG.run_full_tick(40, 11, dt), reps=3, warmup=1,
                        want_memory=(dt == 1))
        ea = abs(r["total_actions"] - ev_res["total_actions"]) / max(1, ev_res["total_actions"])
        ew = abs(r["work_s"] - ev_res["work_s"]) / max(1.0, ev_res["work_s"])
        full[str(dt)] = {"model": "full_tick", "dt_s": dt, "total_actions": r["total_actions"],
                         "work_s": r["work_s"], "step_checks": r["step_checks"],
                         "actions_error_rel": ea, "work_error_rel": ew,
                         "food_ledger_residual_rel": r["food_ledger_residual_rel"],
                         "max_ap_spent_in_a_day": r["max_ap_spent_in_a_day"], "timing": st}
    scaling = {}
    for n in (100, 400, 1600):
        r, st = measure(lambda n=n: AG.run_event_driven(n, 12), reps=3, warmup=1)
        full_checks_dt10 = n * round(AG.DAY_S / 10.0)
        scaling[str(n)] = {"steps": r["steps"], "total_actions": r["total_actions"],
                           "work_s": r["work_s"], "eat_count": r["eat_count"],
                           "max_ap_spent_in_a_day": r["max_ap_spent_in_a_day"],
                           "max_decisions_in_frame": r["max_decisions_in_frame"],
                           "food_ledger_residual_rel": r["food_ledger_residual_rel"],
                           "full_tick_checks_dt10": full_checks_dt10,
                           "steps_over_full_tick_checks": r["steps"] / full_checks_dt10,
                           "timing": st}
    return {"event_driven": {"n_agents": 40, "seed": 11, **ev_res, "timing": ev_stats},
            "full_tick": full, "scaling": scaling}


def benchmark_society() -> dict:
    t0 = time.perf_counter()
    ens = SOC.run_ensemble(SOC.ENSEMBLE_SEEDS, SOC.HORIZON_DAYS)
    ens_time = time.perf_counter() - t0
    sep_a = SOC.run_empire("life", 1000, horizon_days=730, policy_feedback=False, social_weight_scale=1.0)
    sep_b = SOC.run_empire("life", 1000, horizon_days=730, policy_feedback=False, social_weight_scale=2.5)
    fb_c = SOC.run_empire("life", 1000, horizon_days=730, policy_feedback=True, social_weight_scale=1.0)
    fb_d = SOC.run_empire("life", 1000, horizon_days=730, policy_feedback=True, social_weight_scale=2.5)
    cost = {}
    for pop in (100000.0, 100000000.0):
        out, st = measure(lambda pop=pop: SOC.cost_probe(pop, days=SOC.HORIZON_DAYS, seed=1000), reps=3, warmup=1)
        cost[str(int(pop))] = {"op_count": out["op_count"], "ledger_residual_rel": out["ledger_residual_rel"],
                               "timing": st}
    return {
        "ensemble": ens, "ensemble_wall_s": ens_time,
        "separation_test": {
            "policy_feedback_false_physical_equal": sep_a["physical"]["physical_hash"] == sep_b["physical"]["physical_hash"],
            "policy_feedback_false_social_differs": sep_a["social_estimates"]["mean"] != sep_b["social_estimates"]["mean"],
            "policy_feedback_true_residuals": [fb_c["physical"]["ledger_residual_rel"], fb_d["physical"]["ledger_residual_rel"]],
            "policy_feedback_true_transfers": [fb_c["physical"]["transfer_count"], fb_d["physical"]["transfer_count"]],
        },
        "population_scale_cost": cost,
        "model_parameters": SOC.ARCHETYPES,
    }


def run_mutations() -> dict:
    from tests import test_mutations as MT  # type: ignore
    env_base = dict(os.environ)
    env_base["PYTHONPATH"] = PROTO_DIR + os.pathsep + RD_ROOT
    out = {}
    for mutant, target in MT.MUTANTS:
        env = dict(env_base)
        env["WORLDSIM_FAULT"] = mutant
        t0 = time.perf_counter()
        proc = subprocess.run([sys.executable, "-m", "unittest", target], cwd=RD_ROOT, env=env,
                              capture_output=True, text=True, timeout=120)
        out[mutant] = {"target_test": target, "returncode": proc.returncode,
                       "invariant_broken": proc.returncode != 0,
                       "wall_s": time.perf_counter() - t0,
                       "stderr_tail": proc.stderr[-300:]}
    return {"mutants": out, "total": len(out), "broken": sum(1 for v in out.values() if v["invariant_broken"])}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--outdir", default=os.path.join(RD_ROOT, "evidence", "raw"))
    args = ap.parse_args(argv)
    out = os.path.abspath(args.outdir)
    os.makedirs(out, exist_ok=True)
    t_all = time.perf_counter()
    env = {
        "rd_root": RD_ROOT, "python": sys.version, "python_executable": sys.executable,
        "platform": platform.platform(), "machine": platform.machine(), "processor": platform.processor(),
        "cpu_count": os.cpu_count(), "date_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "git_repo_head": subprocess.run(["git", "rev-parse", "HEAD"], cwd=RD_ROOT,
                                        capture_output=True, text=True).stdout.strip(),
        "stdout_encoding": sys.stdout.encoding, "command": sys.argv,
        "units": "SI (s, m, kg, J, persons); social indices dimensionless ESTIMATE [0,1]",
    }
    write_json(os.path.join(out, "env.json"), env)
    results = {
        "worldgen": benchmark_worldgen(),
        "events": benchmark_events(),
        "region": benchmark_region(),
        "store": benchmark_store(),
        "economy": benchmark_economy(),
        "agents": benchmark_agents(),
        "society": benchmark_society(),
        "mutations": run_mutations(),
    }
    for name, obj in results.items():
        write_json(os.path.join(out, f"{name}.json"), obj)
    summary = {
        "wall_s": time.perf_counter() - t_all,
        "worldgen_ok": (results["worldgen"]["all_permutations_match"] and
                        results["worldgen"]["distinct_seed_hashes"] == 4 and
                        results["worldgen"]["resolution_common_points_equal"]),
        "events_ok": (results["events"]["replay_equals_full"] and
                      results["events"]["duplicate_append_status"] == "duplicate_noop" and
                      results["events"]["tamper_detected"] and
                      results["events"]["migration_preserves_ids"] and
                      results["events"]["migration_idempotent"] and
                      results["events"]["migration_unknown_version_fail_closed"]),
        "region_ok": (results["region"]["transfer_count"] == 1 and
                      abs(results["region"]["crossing_time_s"] - 2.5) < 1e-12 and
                      results["region"]["total_cargo_kg"] == 50.0 and
                      all(v["matches"] for v in results["region"]["splits"].values())),
        "store_ok": (results["store"]["all_crash_trials_ok"] and
                     results["store"]["corrupt_latest_no_prev_fail_closed"] and
                     results["store"]["corrupt_latest_with_prev_fallback"] == "A"),
        "economy_ok": (results["economy"]["event_driven"]["ledger_residual"]["worst_rel"] <= 1e-9 and
                       results["economy"]["causal_trace"]["attribution_complete"] and
                       results["economy"]["transitions"]["worst_clock_error_s"] <= 1e-9 and
                       results["economy"]["transitions"]["worst_state_error_rel"] <= 1e-3),
        "agents_ok": (results["agents"]["event_driven"]["max_ap_spent_in_a_day"] <= AG.BUDGET_AP_PER_DAY and
                      results["agents"]["scaling"]["1600"]["steps_over_full_tick_checks"] <= 0.05 and
                      all(v["food_ledger_residual_rel"] <= 1e-9 for v in results["agents"]["full_tick"].values())),
        "society_ok": (all(e["outcomes"]["collapse"] >= 1 and e["outcomes"]["thrive"] >= 1
                           for e in results["society"]["ensemble"]["empires"].values()) and
                       results["society"]["separation_test"]["policy_feedback_false_physical_equal"] and
                       results["society"]["population_scale_cost"]["100000"]["op_count"] ==
                       results["society"]["population_scale_cost"]["100000000"]["op_count"]),
        "mutations_ok": results["mutations"]["broken"] == results["mutations"]["total"],
    }
    summary["all_ok"] = all(v for k, v in summary.items() if k.endswith("_ok"))
    write_json(os.path.join(out, "run_summary.json"), summary)
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if summary["all_ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
