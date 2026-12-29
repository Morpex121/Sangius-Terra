"""Gate A: acceptance harness, fail-closed aggregator and negative controls."""
from __future__ import annotations

import ast
import copy
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

from .common import PKG, check, gate_result
from .aggregator import aggregate
from .registry import REQUIRED_GATES, SPEC_VERSION, SCHEMA_VERSION

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
OLD_REMEDIATION = "7016de187604435bdc189cac953cd2180f09c3b6"


def _fake_passing_results(run_id):
    out = []
    for gid, req in REQUIRED_GATES.items():
        checks = [{
            "id": cid, "name": cid, "oracle": "selftest", "expected": 0, "actual": 0,
            "passed": True, "executed": True, "detail": ""
        } for cid in req["required_checks"]]
        muts = [{
            "id": mid, "target": "selftest", "applied": True, "killed": True,
            "executed": True, "failure_kind": "check_failed", "reason": "selftest", "failed_checks": []
        } for mid in req["required_mutations"]]
        out.append({
            "schema": SCHEMA_VERSION, "spec_version": SPEC_VERSION, "gate_id": gid,
            "run_id": run_id, "name": req["name"], "execution_status": "OK",
            "physical_verdict": "PASS", "checks": checks, "mutations": muts, "errors": [],
        })
    return out


def reproduce_old_false_pass():
    """Re-run locked remediation 7016de18 in a disposable git-archive copy."""
    tmp = tempfile.mkdtemp(prefix="mr2_old_")
    try:
        z = os.path.join(tmp, "pkg.zip")
        rel = "Game/docs/MASTER-REMEDIATION-1"
        p = subprocess.run(["git", "archive", "--format=zip", "-o", z, OLD_REMEDIATION, "--", rel],
                           cwd=REPO, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if p.returncode != 0:
            return {"error": p.stderr.strip()}
        with zipfile.ZipFile(z) as zf:
            zf.extractall(tmp)
        pkg = os.path.join(tmp, rel)
        run = subprocess.run([sys.executable, "-B", "scripts/run_remediation.py"],
                             cwd=pkg, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        raw = os.path.join(pkg, "raw")
        summary = json.load(open(os.path.join(raw, "run_summary.json"), encoding="utf-8"))
        smear = json.load(open(os.path.join(raw, "mutations", "sms_crack_band.json"), encoding="utf-8"))
        s06m = json.load(open(os.path.join(raw, "mutations", "spacetime_s06.json"), encoding="utf-8"))
        pd = json.load(open(os.path.join(raw, "after", "sms_pd_high04_07.json"), encoding="utf-8"))
        return {
            "returncode": run.returncode,
            "overall_line": [ln for ln in run.stdout.splitlines() if ln.startswith("OVERALL")],
            "summary_status": summary.get("status"),
            "summary_all_pass": all(v.get("pass") for v in summary.get("sections", {}).values()),
            "crack_mutations": smear,
            "spacetime_mutation": s06m,
            "pd_row_verdicts": [r.get("verdict") for r in pd],
            "pd_residuals_J": [r.get("numerical_residual_J") for r in pd],
            "old_false_pass": (run.returncode == 0 and summary.get("status") == "PASS"
                               and all(v.get("killed") is False for v in smear.values())
                               and s06m.get("quadrupole_off", {}).get("killed") is False
                               and all(r.get("verdict") == "FAIL" for r in pd)),
        }
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def _control(control_id, results, run_id, expect_substr_or_crit):
    agg = aggregate(results, expected_run_id=run_id)
    ok = agg["exit_code"] != 0
    text = " | ".join(agg.get("errors", []) + agg.get("criteria_failures", []))
    if expect_substr_or_crit:
        ok = ok and any(s in text for s in expect_substr_or_crit)
    return check(control_id, "aggregator fail-closed negative control", "nonzero exit + expected diagnostics",
                 {"exit_code": agg["exit_code"], "diagnostics": text[:300]}, ok,
                 detail={"errors": agg.get("errors", [])[:6],
                         "criteria_failures": agg.get("criteria_failures", [])[:6]})


def _lint_no_literal_true_checks():
    """Static AST lint: no check(..., passed=True literal) or mutation(..., killed=True literal)."""
    bad = []
    root = os.path.join(PKG, "src", "python")
    files = [os.path.join(root, n) for n in sorted(os.listdir(root))
             if n.startswith("gate_") and n.endswith(".py") and n != "gate_a.py"]
    files.append(os.path.join(root, "gate_a.py"))
    for path in files:
        try:
            tree = ast.parse(open(path, encoding="utf-8").read(), filename=path)
        except Exception as e:
            bad.append(f"{os.path.basename(path)}: parse_error {e}")
            continue
        for node in ast.walk(tree):
            if not isinstance(node, ast.Call):
                continue
            fn = getattr(node.func, "id", getattr(node.func, "attr", None))
            if fn == "check":
                passed_arg = None
                if len(node.args) >= 5:
                    passed_arg = node.args[4]
                for kw in node.keywords:
                    if kw.arg == "passed":
                        passed_arg = kw.value
                if isinstance(passed_arg, ast.Constant) and passed_arg.value is True:
                    bad.append(f"{os.path.basename(path)}:{node.lineno}: literal True passed=")
            if fn == "mutation":
                killed_arg = None
                if len(node.args) >= 4:
                    killed_arg = node.args[3]
                for kw in node.keywords:
                    if kw.arg == "killed":
                        killed_arg = kw.value
                if isinstance(killed_arg, ast.Constant) and killed_arg.value is True:
                    bad.append(f"{os.path.basename(path)}:{node.lineno}: literal True killed=")
    return bad


def run_gate_a(run_id):
    checks = []
    old = reproduce_old_false_pass()
    checks.append(check("A_old_false_pass_reproduced", "old remediation 7016de18 replay in disposable copy",
                        "exit 0, PASS, 0/2 crack killed, quadrupole_off survived, PD rows FAIL",
                        {k: old.get(k) for k in ("returncode", "summary_status", "crack_mutations",
                                                 "spacetime_mutation", "pd_row_verdicts")},
                        old.get("old_false_pass") is True,
                        detail=old.get("error", "")))
    # 1 inject FAIL
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["checks"][3]["passed"] = False
    checks.append(_control("A_control_inject_fail_blocked", r, run_id,
                           ["B/B_E3_lattice_through_crack_criterion"]))
    # 2 missing check
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["checks"] = [c for c in g["checks"] if c["id"] != "B_HIGH04_real_pd_fracture"]
    checks.append(_control("A_control_missing_check_blocked", r, run_id, ["missing mandatory check"]))
    # 3 survived mutant
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["mutations"][0]["killed"] = False
    checks.append(_control("A_control_survived_mutant_blocked", r, run_id, ["survived mutant"]))
    # 4 invalid mutant (branch not applied / forbidden failure kind)
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["mutations"][0]["applied"] = False
    checks.append(_control("A_control_invalid_mutant_blocked", r, run_id, ["invalid mutant"]))
    # 5 NaN
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["checks"][0]["actual"] = float("nan")
    checks.append(_control("A_control_nan_blocked", r, run_id, ["NaN/Inf"]))
    # 6 exception / gate error
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "B":
            g["execution_status"] = "ERROR"
            g["errors"] = ["RuntimeError: injected"]
    checks.append(_control("A_control_exception_blocked", r, run_id, ["execution_status", "gate errors present"]))
    # 7 stale result
    r = _fake_passing_results(run_id)
    r[1]["run_id"] = "stale-old-run"
    checks.append(_control("A_control_stale_result_blocked", r, run_id, ["stale result"]))
    # 8 duplicate id
    r = _fake_passing_results(run_id)
    r.append(copy.deepcopy(r[0]))
    checks.append(_control("A_control_duplicate_id_blocked", r, run_id, ["duplicate gate id"]))
    # 9 skipped mandatory gate
    r = _fake_passing_results(run_id)
    r = [g for g in r if g["gate_id"] != "C"]
    checks.append(_control("A_control_skipped_mandatory_blocked", r, run_id, ["missing mandatory gate C"]))
    # 10 malformed
    r = _fake_passing_results(run_id)
    del r[0]["checks"][0]["actual"]
    checks.append(_control("A_control_malformed_blocked", r, run_id, ["malformed missing field actual"]))
    # 11 NOT_RUN mandatory
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "D":
            g["execution_status"] = "NOT_RUN"
            g["physical_verdict"] = "NOT_RUN"
    checks.append(_control("A_control_not_run_blocked", r, run_id, ["execution_status='NOT_RUN'"]))
    # separate execution vs physical verdict
    r = _fake_passing_results(run_id)
    for g in r:
        if g["gate_id"] == "D":
            g["physical_verdict"] = "FAIL"
    agg_sep = aggregate(r, expected_run_id=run_id)
    sep_ok = (agg_sep["exit_code"] != 0
              and agg_sep["harness_execution_status"] == "PASS"
              and agg_sep["physical_verdict"] == "PARTIAL"
              and agg_sep["criteria_status"] == "FAIL")
    checks.append(check("A_separate_execution_and_physical_verdict",
                        "aggregator output separates execution validity from physical verdict",
                        "nonzero exit, harness PASS, physical PARTIAL, criteria FAIL",
                        {k: agg_sep[k] for k in ("exit_code", "harness_execution_status",
                                                 "physical_verdict", "criteria_status")}, sep_ok))
    # baseline all-pass aggregate must exit 0 (positive control for the control itself)
    base_agg = aggregate(_fake_passing_results(run_id), expected_run_id=run_id)
    bad_lint = _lint_no_literal_true_checks()
    checks.append(check("A_no_literal_true_or_fictional_checks",
                        "AST lint: no literal True passed=/killed= in gate modules; all-pass control exits 0",
                        "no literal True; baseline exit 0",
                        {"bad_lint": bad_lint, "baseline_exit": base_agg["exit_code"],
                         "baseline_harness": base_agg["harness_execution_status"]},
                        (len(bad_lint) == 0 and base_agg["exit_code"] == 0)))
    # ensure required checks all present
    have = {c["id"] for c in checks}
    for cid in REQUIRED_GATES["A"]["required_checks"]:
        if cid not in have:
            checks.append(check(cid, "gate A registry completeness", "present", "missing", False))
    return gate_result("A", REQUIRED_GATES["A"]["name"], checks, [],
                       physical_verdict="PASS" if all(c["passed"] for c in checks) else "FAIL",
                       notes="Old false PASS reproduced in disposable copy; negative controls audited.")
