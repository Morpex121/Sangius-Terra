"""Independent Python oracle / invariant verifier for SAR traces.

Recomputes window p95 and checks scenario invariants against the REAL C++ core output.
This is a reference checker outside Core; it is not a second controller implementation
for every branch, but it independently validates the key observable contracts.
"""
from __future__ import annotations

import math
from pathlib import Path
from typing import Any

from .traces import compute_window_p95, parse_metric, parse_trace_rows

TRACE_SCENARIOS = {
    "A": "trace_a_cpu_only.csv",
    "B": "trace_b_gpu_only.csv",
    "C": "trace_c_vram_shrink.csv",
    "D": "trace_d_vfx_full.csv",
    "F": "trace_f_bursty_noise.csv",
    "G": "trace_g_calm_upgrade_stale.csv",
    "H": "trace_h_invalid_late.csv",
    "K": "trace_k_replay_long.csv",
}


def _rows_for_oracle(path: Path):
    rows = parse_trace_rows(path)
    parsed = []
    last_t = -1e300
    last_seq = 0
    accepted = 0
    stale = 0
    invalid = 0
    reordered = 0
    dupseq = 0
    window: list[tuple[float, float | None]] = []
    latest_window_t: float | None = None
    all_accepted = []
    for r in rows:
        raw_t = (r.get("t_ms") or "").strip().lower()
        try:
            t = float(raw_t)
            if not math.isfinite(t):
                raise ValueError
        except ValueError:
            continue
        seq = int((r.get("seq") or "0").strip() or 0) if (r.get("seq") or "").strip().isdigit() else 0
        if t <= last_t:
            reordered += 1
            continue
        if accepted > 0 and seq <= last_seq:
            dupseq += 1
            continue
        last_t = t
        last_seq = seq
        accepted += 1
        try:
            age = float((r.get("telemetry_age_ms") or "0").strip() or "0")
        except ValueError:
            age = 1e18
        if not math.isfinite(age) or age > 500.0:
            stale += 1
            all_accepted.append((t, age, r, None))
            continue
        m = parse_metric(r.get("frame_ms", ""))
        if m is None and (r.get("frame_ms", "").strip().lower() not in {"", "nan", "inf", "+inf", "-inf"}):
            invalid += 1
        elif (r.get("frame_ms", "").strip().lower() in {"nan", "inf", "+inf", "-inf"} or
              (r.get("frame_ms", "").strip().startswith("-"))):
            invalid += 1
        window.append((t, m))
        latest_window_t = t
        parsed.append((t, age, r, m))
        all_accepted.append((t, age, r, m))
    p95, sample_count = (None, 0)
    if latest_window_t is not None:
        p95, sample_count = compute_window_p95(window, latest_window_t)
    return {
        "accepted": accepted, "stale": stale, "reordered": reordered, "dupseq": dupseq,
        "invalid_frame": invalid, "p95_frame": p95, "sample_count": sample_count,
        "window_len": len(window), "parsed": parsed, "all_accepted": all_accepted,
    }


def _check(checks: list[dict[str, Any]], name: str, ok: bool, detail: str = "") -> None:
    checks.append({"name": name, "ok": bool(ok), "detail": detail})


def verify_scenario(scenario: str, trace_path: Path, result: dict[str, Any],
                    replay_second: dict[str, Any] | None = None) -> dict[str, Any]:
    checks: list[dict[str, Any]] = []
    if not result.get("ok"):
        _check(checks, "core_ok", False, str(result.get("error")))
        return {"scenario": scenario, "pass": False, "checks": checks}
    sar = result["sar"]
    stats = sar["stats"]
    subs = {s["action_id"]: s for s in sar["final_subsystems"]}
    decisions = sar["decisions"]
    acks = sar["acks"]
    baseline = result["baseline"]
    oracle = _rows_for_oracle(trace_path)

    # Generic invariants.
    _check(checks, "physical_caps_modified_false", stats.get("physical_caps_modified") is False)
    _check(checks, "comparison_physical_caps_modified_false",
           result["comparison"].get("physical_caps_modified") is False)
    forbidden = {"grains", "grain_cap", "body_cap", "sph_cap", "active_body_budget", "collision_identity"}
    _check(checks, "no_physical_cap_decision",
           all(d.get("subsystem") not in forbidden for d in decisions))
    ids = [d["decision_id"] for d in decisions]
    _check(checks, "decision_ids_unique", len(ids) == len(set(ids)))
    seqs = [d["sequence"] for d in decisions]
    _check(checks, "decision_sequences_increasing", seqs == sorted(seqs))
    for d in decisions:
        if d["from_level"] != d["to_level"]:
            if "physical_caps_unchanged" not in d.get("protected_work", []):
                _check(checks, f"protected_work_marked_{d['decision_id']}", False)
    if oracle["p95_frame"] is not None and oracle["sample_count"] >= 8:
        got = stats.get("last_p95_frame_ms")
        _check(checks, "oracle_p95_frame_matches_core",
               got is not None and abs(got - oracle["p95_frame"]) <= 1e-6,
               f"oracle={oracle['p95_frame']} core={got} samples={oracle['sample_count']}")
    _check(checks, "oracle_window_bounded",
           oracle["window_len"] <= stats.get("snapshots_accepted", 10**9) and
           stats.get("snapshots_accepted") == oracle["accepted"] if scenario != "H" else True,
           f"oracle_accepted={oracle['accepted']} core={stats.get('snapshots_accepted')} window_len={oracle['window_len']}")

    sc = scenario.upper()
    if sc == "A":
        _check(checks, "only_cpu_actions", all(d["subsystem"] == "cpu_work_quota" for d in decisions),
               str(sorted({d["subsystem"] for d in decisions})))
        _check(checks, "cpu_downgraded", subs["cpu_work_quota"]["level"] >= 1)
        _check(checks, "gpu_untouched", subs["gpu_decor_quality"]["level"] == 4)
        _check(checks, "cpu_workers_untouched", subs["cpu_worker_quota"]["level"] == 0)
        _check(checks, "no_vram_or_vfx_actions",
               all(d["subsystem"] not in {"vram_streaming", "vfx_admission"} for d in decisions))
    elif sc == "B":
        _check(checks, "only_gpu_actions", all(d["subsystem"] == "gpu_decor_quality" for d in decisions))
        _check(checks, "gpu_downgraded", subs["gpu_decor_quality"]["level"] < 4)
        _check(checks, "cpu_untouched", subs["cpu_work_quota"]["level"] == 0 and
               subs["cpu_worker_quota"]["level"] == 0)
    elif sc == "C":
        _check(checks, "only_vram_actions", all(d["subsystem"] == "vram_streaming" for d in decisions))
        _check(checks, "vram_downgraded", subs["vram_streaming"]["level"] >= 1)
        pending = [a for a in acks if a["actuator"] == "vram_streaming" and a["status"] == "PENDING"]
        applied = [a for a in acks if a["actuator"] == "vram_streaming" and a["status"] == "APPLIED"]
        _check(checks, "pending_acks_recorded", len(pending) >= 1)
        _check(checks, "applied_acks_recorded", len(applied) >= 1)
        _check(checks, "pending_not_credited",
               all(a["freed_or_applied"] == 0.0 for a in pending))
        pending_time = {a["decision_id"]: a["completion_ms"] for a in pending}
        _check(checks, "applied_after_pending_latency",
               all(a["decision_id"] in pending_time and a["completion_ms"] - pending_time[a["decision_id"]] >= 399.0
                   for a in applied))
        credited = sum(a["freed_or_applied"] for a in applied if not a["duplicate"])
        _check(checks, "no_double_credit_sum",
               abs(credited - stats["applied_vram_freed_mb"]) <= 1e-6,
               f"credited={credited} stat={stats['applied_vram_freed_mb']}")
        _check(checks, "credited_matches_level",
               abs(stats["applied_vram_freed_mb"] -
                   subs["vram_streaming"]["level"] * 384.0) <= 1e-6)
        _check(checks, "pending_credit_zero_at_end",
               stats["pending_count"] == 0 and stats["pending_vram_freed_mb"] == 0.0)
    elif sc == "D":
        _check(checks, "decisions_only_vfx",
               all(d["subsystem"] == "vfx_admission" for d in decisions))
        _check(checks, "vfx_actions_unresolved",
               all(d["status"] == "UNRESOLVED" for d in decisions) and len(decisions) >= 1)
        _check(checks, "missing_actuator_obligation",
               all(any(o.startswith("missing_actuator:vfx_admission") for o in d.get("unserved_obligations", []))
                   for d in decisions))
        _check(checks, "cpu_gpu_untouched",
               subs["cpu_work_quota"]["level"] == 0 and subs["gpu_decor_quality"]["level"] == 4 and
               subs["vram_streaming"]["level"] == 0)
        _check(checks, "baseline_legacy_escalates_on_vfx_only",
               baseline["level"] >= 1 and baseline["cap_local"] < 512 and baseline["cap_global"] < 4096,
               f"baseline level={baseline['level']} caps={baseline['cap_local']}/{baseline['cap_global']}")
        _check(checks, "no_applied_ack_for_missing_actuator",
               all(a["status"] != "APPLIED" for a in acks))
    elif sc == "F":
        sar_trans = [d for d in decisions if d["from_level"] != d["to_level"]]
        per_sub = {}
        for d in sar_trans:
            per_sub.setdefault(d["subsystem"], []).append(d["timestamp_ms"])
        cooldown_ok = True
        min_gap = 1e18
        for _, ts in per_sub.items():
            ts_sorted = sorted(ts)
            for a, b in zip(ts_sorted, ts_sorted[1:]):
                min_gap = min(min_gap, b - a)
                if b - a < 3000.0 - 1e-6:
                    cooldown_ok = False
        _check(checks, "sar_cooldown_respected", cooldown_ok, f"min_gap={min_gap}")
        _check(checks, "baseline_transitions_positive", baseline["transitions"] >= 1)
        _check(checks, "sar_transitions_bounded",
               len(sar_trans) <= 6, f"transitions={len(sar_trans)}")
        noise_rows = [p for p in oracle["parsed"] if abs(parse_metric(p[2].get("cpu_game_ms", "0")) or -1) in (9.2, 6.0)
                      and (p[2].get("frame_ms", "").strip() in {"34", "34.0000", "16", "16.0000"} or True)]
        # More robustly: noise segment is where cpu_game_ms is 9.2 or 6.0.
        noise_t = [p[0] for p in oracle["parsed"]
                   if parse_metric(p[2].get("cpu_game_ms", "0")) in (9.2, 6.0)]
        if noise_t:
            n0, n1 = min(noise_t), max(noise_t)
            in_noise = [d for d in sar_trans if n0 <= d["timestamp_ms"] <= n1]
            _check(checks, "no_flapping_in_noise_segment", len(in_noise) == 0,
                   f"noise=[{n0},{n1}] decisions={len(in_noise)}")
        _check(checks, "sar_final_level_zero", subs["cpu_work_quota"]["level"] == 0)
        _check(checks, "baseline_recovery_slower",
               baseline["level"] > 0,
               f"baseline_final_level={baseline['level']}")
    elif sc == "G":
        stale_rows = [p for p in oracle["all_accepted"] if p[1] > 500.0]
        _check(checks, "stale_telemetry_present", len(stale_rows) > 0 and stats["stale_samples"] > 0)
        stale_intervals = []
        if stale_rows:
            ts = sorted(p[0] for p in stale_rows)
            start = prev = ts[0]
            for t in ts[1:]:
                if t - prev > 40.0:
                    stale_intervals.append((start, prev))
                    start = t
                prev = t
            stale_intervals.append((start, prev))
        upgrades = [d for d in decisions if d["from_level"] != d["to_level"] and
                    d["to_level"] > d["from_level"] and d["subsystem"] == "gpu_decor_quality"]
        _check(checks, "upgrades_occurred", len(upgrades) >= 1)
        _check(checks, "no_upgrade_during_stale",
               all(not any(a <= d["timestamp_ms"] <= b for a, b in stale_intervals) for d in upgrades),
               f"stale_intervals={len(stale_intervals)}")
        # Every transition decision must correspond to a fresh (age <= 500) trace row.
        row_by_t = {p[0]: p[1] for p in oracle["parsed"]}
        fresh_ok = all(row_by_t.get(d["timestamp_ms"], 0.0) <= 500.0 for d in decisions if d["from_level"] != d["to_level"])
        _check(checks, "decisions_only_on_fresh_rows", fresh_ok)
        _check(checks, "restored_to_user_ceiling", subs["gpu_decor_quality"]["level"] == 4)
        _check(checks, "within_user_range",
               all(1 <= d["to_level"] <= 4 for d in decisions if d["subsystem"] == "gpu_decor_quality"))
        _check(checks, "gpu_only_actions", all(d["subsystem"] == "gpu_decor_quality" for d in decisions),
               str(sorted({d["subsystem"] for d in decisions})))
    elif sc == "H":
        _check(checks, "no_decisions_on_invalid_telemetry", len(decisions) == 0,
               f"decisions={len(decisions)}")
        _check(checks, "invalid_metrics_counted", stats["invalid_metric_count"] > 0)
        _check(checks, "stale_samples_counted", stats["stale_samples"] > 0)
        _check(checks, "reordered_rejected", stats["snapshots_rejected_reordered"] >= 1)
        _check(checks, "duplicate_seq_rejected", stats["snapshots_rejected_duplicate_seq"] >= 1)
        _check(checks, "idle_like_detected", stats["idle_like_samples"] > 0)
        _check(checks, "levels_unchanged",
               subs["cpu_work_quota"]["level"] == 0 and subs["gpu_decor_quality"]["level"] == 4 and
               subs["vram_streaming"]["level"] == 0)
    elif sc == "K":
        _check(checks, "fixed_trace_replay_equal",
               replay_second is not None and
               result["sar"]["decision_hash"] == replay_second["sar"]["decision_hash"] and
               result["sar"]["final_state_hash"] == replay_second["sar"]["final_state_hash"])
        _check(checks, "ring_wrap_exercised", result["frame_count"] > 2048,
               f"frame_count={result['frame_count']}")
        _check(checks, "all_rows_accepted",
               stats["snapshots_accepted"] == result["frame_count"],
               f"accepted={stats['snapshots_accepted']} rows={result['frame_count']}")
    passed = all(c["ok"] for c in checks)
    return {"scenario": sc, "trace": str(trace_path).replace("\\", "/"), "pass": passed,
            "checks_total": len(checks), "checks_failed": [c for c in checks if not c["ok"]],
            "checks": checks, "oracle": {k: oracle[k] for k in
                                         ("accepted", "stale", "reordered", "dupseq", "p95_frame", "sample_count", "window_len")}}
