#!/usr/bin/env python3
"""Independent audit of claimed UE runtime evidence (read-only).

Verifies against primary artifacts:
- Game-R3A/Game/Saved/Automation/run-20261229-144847 (claimed 106/107)
- run-20261227-064901 (atlas pin, claimed 96/99)
- C:/Temp/TLR3A/WorldProbe-11dbc93e... (WholeWorld 1-4, control body)
- mirror manifests/CONTROL.json (claimed per-test results)
Cross-checks counts, water tests, control-body invariants. Does NOT re-run UE.
"""
import json
import re
from pathlib import Path

R3A = Path(r"C:\Users\Hasee\Desktop\projekt\Game-R3A\Game\Saved\Automation")
TEMP = Path(r"C:\Temp\TLR3A")
MIRROR = Path(r"C:\Users\Hasee\Desktop\projekt\CLOUD-LAB-MIRROR")
PKG = Path(r"C:\Users\Hasee\Desktop\projekt\Game-CSVRD1\Game\docs\TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1")
OUT = PKG / "RESULTS"


def load_index(run_dir):
    idx = run_dir / "index.json"
    if not idx.exists():
        return None
    return json.loads(idx.read_text(encoding="utf-8-sig", errors="replace"))


def summarize_automation(idx):
    """UE automation report: {succeeded, succeededWithWarnings, failed, tests:[{fullTestPath,state}]}."""
    if idx is None:
        return {"error": "index.json missing"}
    tests = {}
    for v in idx.get("tests", []):
        name = v.get("fullTestPath") or v.get("testDisplayName")
        st = v.get("state", "")
        if name:
            tests[name] = "PASS" if st in ("Success", "SuccessWithWarnings") else st
    passed = sum(1 for s in tests.values() if s == "PASS")
    failed = [k for k, s in tests.items() if s != "PASS"]
    return {"total": len(tests), "passed": passed, "failed_names": failed,
            "header_counts": {k: idx.get(k) for k in ("succeeded", "succeededWithWarnings", "failed", "notRun")},
            "reportCreatedOn": idx.get("reportCreatedOn"),
            "water": {k: v for k, v in tests.items() if "Water" in k or "Lake" in k or "Sph" in k},
            "world": {k: v for k, v in tests.items() if "World" in k or "WholeWorld" in k}}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    report = {}

    # 1. claimed run
    for run in ("run-20261229-144847", "run-20261227-064901"):
        d = R3A / run
        idx = load_index(d)
        s = summarize_automation(idx)
        s["dir_exists"] = d.exists()
        s["files"] = sorted(p.name for p in d.iterdir())[:20] if d.exists() else []
        report[run] = s

    # 2. CONTROL.json cross-check
    ctrl = json.loads((MIRROR / "manifests/CONTROL.json").read_text(encoding="utf-8"))
    auto = ctrl.get("automation", {})
    c_pass = sum(1 for v in auto.values() if isinstance(v, dict) and v.get("status") == "PASS")
    c_fail = [k for k, v in auto.items() if isinstance(v, dict) and v.get("status") != "PASS"]
    report["control_json"] = {"claimed_total": len(auto), "claimed_pass": c_pass,
                              "claimed_fail": c_fail,
                              "automation_run": ctrl.get("automation_run"),
                              "build": ctrl.get("build")}
    # cross-check primary vs claimed
    primary = report.get("run-20261229-144847", {})
    if "total" in primary:
        report["cross_check"] = {
            "primary_total": primary["total"], "claimed_total": len(auto),
            "primary_pass": primary["passed"], "claimed_pass": c_pass,
            "match": primary["total"] == len(auto) and primary["passed"] == c_pass,
            "primary_failed": primary.get("failed_names"), "claimed_failed": c_fail,
        }

    # 3. WorldProbe logs
    wp = TEMP / "WorldProbe-11dbc93e04884f788b0d7254ead550c2"
    probes = {}
    if wp.exists():
        for log in sorted(wp.glob("*.log")):
            text = log.read_text(encoding="utf-8", errors="replace")
            stages = re.findall(r"WORLD_TEST[^\n]*", text)
            nums = {
                "315K": "315" in text,
                "664.599609kg": "664.599609" in text,
                "178365248J": "178365248" in text,
                "0.125C": bool(re.search(r"0\.125", text)),
            }
            probes[log.name] = {"lines": len(text.splitlines()),
                                "world_test_lines": stages[:12], "invariant_markers": nums}
    report["worldprobe"] = {"dir_exists": wp.exists(), "logs": probes}

    (OUT / "runtime-evidence-audit.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({k: (v if not isinstance(v, dict) else
                          {kk: vv for kk, vv in v.items() if kk != "files"})
                      for k, v in report.items()}, ensure_ascii=False, indent=1)[:4000])


if __name__ == "__main__":
    main()
