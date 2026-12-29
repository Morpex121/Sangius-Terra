from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from . import core, oracle
from .paths import TRACES, SarError
from .traces import resolve_trace_path, parse_trace_rows


def _allowed_profiles() -> list[str]:
    return [p["name"] for p in core.profiles().get("profiles", [])]


def simulate(profile: str, trace: str, scenario: str = "") -> dict[str, Any]:
    if profile not in _allowed_profiles():
        raise SarError(f"unknown profile: {profile}; allowed: {_allowed_profiles()}", "BAD_INPUT")
    path = resolve_trace_path(trace)
    label = (scenario or path.stem)[:64]
    if not all(ch.isalnum() or ch in "-_." for ch in label):
        raise SarError("scenario label contains unsupported characters", "BAD_INPUT")
    res = core.simulate_core(profile, str(path), label)
    res["trace"] = f"Data/Traces/{path.name}"
    return res


def replay(profile: str, trace: str, scenario: str = "") -> dict[str, Any]:
    a = simulate(profile, trace, scenario)
    b = simulate(profile, trace, scenario)
    if not a.get("ok") or not b.get("ok"):
        return {"ok": False, "error": a.get("error") or b.get("error"), "identical": False}
    same = (a["sar"]["decision_hash"] == b["sar"]["decision_hash"] and
            a["sar"]["final_state_hash"] == b["sar"]["final_state_hash"] and
            a["comparison"] == b["comparison"])
    return {
        "ok": True,
        "profile": profile,
        "trace": a.get("trace"),
        "scenario": a.get("scenario"),
        "identical": bool(same),
        "decision_hash_run1": a["sar"]["decision_hash"],
        "decision_hash_run2": b["sar"]["decision_hash"],
        "final_state_hash_run1": a["sar"]["final_state_hash"],
        "final_state_hash_run2": b["sar"]["final_state_hash"],
        "decisions_run1": len(a["sar"]["decisions"]),
        "decisions_run2": len(b["sar"]["decisions"]),
        "comparison": a["comparison"],
        "baseline": {k: a["baseline"].get(k) for k in ("level", "transitions", "cap_local", "cap_global", "unresolved_warnings")},
        "sar_decisions": a["sar"]["decisions"],
        "sar_final_subsystems": a["sar"]["final_subsystems"],
        "sar_stats": a["sar"]["stats"],
        "run1": a,
    }


def analyze_trace(trace: str) -> dict[str, Any]:
    path = resolve_trace_path(trace)
    res = core.analyze_trace_core(str(path))
    res["trace"] = f"Data/Traces/{path.name}"
    return res


def verify_trace_scenario(scenario: str, trace_name: str | None = None,
                          profile: str = "terralab_33ms") -> dict[str, Any]:
    sc = scenario.upper()
    if sc not in oracle.TRACE_SCENARIOS:
        raise SarError(f"unknown trace scenario: {scenario}", "BAD_INPUT")
    trace_name = trace_name or oracle.TRACE_SCENARIOS[sc]
    path = resolve_trace_path(trace_name)
    res = simulate(profile, str(path), sc)
    second = simulate(profile, str(path), sc) if sc == "K" else None
    verdict = oracle.verify_scenario(sc, path, res, second)
    return verdict


def run_test_suite(suite: str = "core") -> dict[str, Any]:
    suite = (suite or "core").lower()
    out: dict[str, Any] = {"suite": suite, "ok": False}
    if suite == "core":
        r = core.run_cpp_tests()
        out.update({"ok": r.get("result") == "PASS", "core": r})
        return out
    if suite == "oracle":
        results = []
        for sc in oracle.TRACE_SCENARIOS:
            results.append(verify_trace_scenario(sc))
        scenarios = {k: core.scenario(k) for k in ("e", "i", "j")}
        ok = all(r["pass"] for r in results) and all(v.get("checks_pass") for v in scenarios.values())
        out.update({"ok": ok, "trace_scenarios": results, "scheduler_actuator_scenarios": scenarios})
        return out
    if suite == "all":
        core_res = run_test_suite("core")
        oracle_res = run_test_suite("oracle")
        out.update({"ok": core_res["ok"] and oracle_res["ok"], "core": core_res, "oracle": oracle_res})
        return out
    raise SarError("unknown test suite; allowed: core, oracle, all", "BAD_INPUT")


def list_experiments() -> dict[str, Any]:
    p = TRACES / "INDEX.json"
    if not p.exists():
        raise SarError("Data/Traces/INDEX.json missing", "DATA_MISSING")
    data = json.loads(p.read_text(encoding="utf-8"))
    return data
