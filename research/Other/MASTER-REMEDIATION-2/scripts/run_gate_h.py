#!/usr/bin/env python3
"""Gate H: deterministic evidence/timing split, manifest replay twice, negative
manifest controls. Run after Stage-1 commit via --commit=<sha>. Writes only
raw/deterministic/gate_H.json. Never modifies checked git history/manifests."""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORKTREE = os.path.normpath(os.path.join(PKG, "..", "..", ".."))
sys.path.insert(0, os.path.join(PKG, "src"))
from python.common import check, gate_result  # noqa: E402
from python.registry import REQUIRED_GATES, SPEC_VERSION, SCHEMA_VERSION  # noqa: E402

TIMING_KEYS = {"elapsed_s", "cpu_s", "wall_s", "wall_s_runner", "_seconds", "seconds",
               "time_s", "timing_s", "ms_p50", "ms_p95", "time_direct_s_median",
               "time_tree_s_median", "wall_time_s"}
REL_PREFIX = "Game/docs/MASTER-REMEDIATION-2"
BASE = "7ad3a5fe5e89b9d212842d00f323a383c7770c35"


def _run(cmd, cwd):
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return p.returncode, p.stdout


def _extract(commit, dest):
    os.makedirs(dest, exist_ok=True)
    z = os.path.join(dest, "pkg.zip")
    p = subprocess.run(["git", "-C", WORKTREE, "archive", "--format=zip", "-o", z, commit, "--", REL_PREFIX],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if p.returncode != 0:
        raise RuntimeError(p.stderr)
    with zipfile.ZipFile(z) as zf:
        zf.extractall(dest)
    return os.path.join(dest, REL_PREFIX)


def _files(root):
    out = {}
    for r, _, names in os.walk(root):
        for n in sorted(names):
            p = os.path.join(r, n)
            rel = os.path.relpath(p, root).replace("\\", "/")
            out[rel] = hashlib.sha256(open(p, "rb").read()).hexdigest()
    return out


def _has_timing_key(obj):
    found = []
    if isinstance(obj, dict):
        for k, v in obj.items():
            if k in TIMING_KEYS:
                found.append(k)
            found.extend(_has_timing_key(v))
    elif isinstance(obj, list):
        for v in obj:
            found.extend(_has_timing_key(v))
    return found


def main(argv):
    commit = None
    for a in argv:
        if a.startswith("--commit="):
            commit = a.split("=", 1)[1].strip()
    if not commit:
        print("FAIL --commit=<stage1-sha> required")
        return 2
    tmp = tempfile.mkdtemp(prefix="mr2_gate_h_")
    try:
        p1 = _extract(commit, os.path.join(tmp, "run1"))
        p2 = _extract(commit, os.path.join(tmp, "run2"))
        checks = []
        v1_before = _run([sys.executable, "-B", "scripts/verify_manifest.py"], p1)
        v2_before = _run([sys.executable, "-B", "scripts/verify_manifest.py"], p2)
        r1 = _run([sys.executable, "-B", "scripts/run_all.py"], p1)
        r2 = _run([sys.executable, "-B", "scripts/run_all.py"], p2)
        v1_after = _run([sys.executable, "-B", "scripts/verify_manifest.py"], p1)
        v2_after = _run([sys.executable, "-B", "scripts/verify_manifest.py"], p2)
        c1 = _files(os.path.join(p1, "raw", "deterministic"))
        c2 = _files(os.path.join(p2, "raw", "deterministic"))
        orig_c = _files(os.path.join(PKG, "raw", "deterministic"))
        orig_cmp = {k: v for k, v in orig_c.items() if k not in ("gate_H.json", "final_acceptance.json")}
        identical12 = (c1 == c2)
        identical_orig = all(orig_cmp.get(k) == v for k, v in c1.items()
                             if k not in ("gate_H.json", "final_acceptance.json"))
        diff12 = sorted(k for k in set(c1) | set(c2) if c1.get(k) != c2.get(k))
        difforig = sorted(k for k, v in c1.items()
                          if k not in ("gate_H.json", "final_acceptance.json")
                          and orig_cmp.get(k) != v)
        checks.append(check("H_canonical_replay_twice_identical",
                            "git archive disposable copies run1/run2 run_all.py twice; compare raw/deterministic bytes",
                            "canonical file maps byte-identical between two replays and to committed Stage1 evidence",
                            {"files": len(c1), "run1_run2_equal": identical12,
                             "matched_original": identical_orig,
                             "diff_run1_run2": diff12, "diff_vs_original": difforig,
                             "replay_exit_codes": [r1[0], r2[0]],
                             "canonical_digest": hashlib.sha256(
                                 json.dumps(c1, sort_keys=True).encode()).hexdigest()},
                            identical12 and identical_orig and r1[0] != 0 and r2[0] != 0))
        manifest_ok = (v1_before[0] == 0 and v2_before[0] == 0
                       and v1_after[0] == 0 and v2_after[0] == 0)
        checks.append(check("H_manifest_verifies_before_and_after_replay",
                            "verify_manifest.py in both disposable copies before/after replay without checkout/reset",
                            "all four verifications exit 0",
                            {"before": [v1_before[0], v2_before[0]],
                             "after": [v1_after[0], v2_after[0]],
                             "after_stdout_tail": [v1_after[1].strip().splitlines()[-2:],
                                                   v2_after[1].strip().splitlines()[-2:]]},
                            manifest_ok))
        manifest = json.load(open(os.path.join(PKG, "manifest.json"), encoding="utf-8"))
        mpaths = [e["relative_path"] for e in manifest.get("files", [])]
        tel_present = os.path.exists(os.path.join(PKG, "raw", "telemetry", "timings.json"))
        tel_ok = (not any(p.startswith("raw/telemetry") for p in mpaths)
                  and "raw/telemetry" in manifest.get("excluded_non_canonical_dirs", [])
                  and tel_present)
        checks.append(check("H_timing_stored_separately_not_in_manifest",
                            "manifest entries vs raw/telemetry exclusion + provenance schema",
                            "no telemetry path in manifest; telemetry file present; explicit exclusion",
                            {"manifest_entries": len(mpaths),
                             "telemetry_in_manifest": any(p.startswith("raw/telemetry") for p in mpaths),
                             "telemetry_present": tel_present,
                             "excluded_non_canonical_dirs": manifest.get("excluded_non_canonical_dirs")},
                            tel_ok))
        # negative controls on fresh extractions
        controls = [
            ("H_negative_eol_mutation_blocked", "eol", "CRLF", None),
            ("H_negative_tampered_byte_blocked", "tamper", "SHA256", "raw/deterministic/gate_B.json"),
            ("H_negative_missing_file_blocked", "missing", "MISSING", "raw/deterministic/gate_C.json"),
            ("H_negative_extra_canonical_artifact_blocked", "extra", "UNLISTED", "raw/deterministic/unexpected_extra.json"),
        ]
        for cid, kind, expect, rel in controls:
            dest = os.path.join(tmp, "neg_" + kind)
            pkg = _extract(commit, dest)
            if kind == "eol":
                p = os.path.join(pkg, "raw", "deterministic", "gate_A.json")
                data = open(p, "rb").read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
                open(p, "wb").write(data)
            elif kind == "tamper":
                p = os.path.join(pkg, rel)
                data = bytearray(open(p, "rb").read())
                data[0] = data[0] ^ 0x01
                open(p, "wb").write(bytes(data))
            elif kind == "missing":
                os.remove(os.path.join(pkg, rel))
            elif kind == "extra":
                open(os.path.join(pkg, rel), "w", encoding="utf-8", newline="\n").write("{}\n")
            rc, out = _run([sys.executable, "-B", "scripts/verify_manifest.py"], pkg)
            blocked = rc != 0 and expect in out
            checks.append(check(cid, f"manifest negative control {kind} on disposable extraction",
                                f"verify exits nonzero with {expect} diagnostic",
                                {"exit": rc, "diagnostic_tail": out.strip().splitlines()[-3:]},
                                blocked))
        # old manifests unmodified relative to base
        pp = subprocess.run(["git", "-C", WORKTREE, "diff", "--name-only", f"{BASE}..HEAD", "--",
                             "Game/docs/MASTER-REMEDIATION-1", "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2"],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        old_changes = [x for x in pp.stdout.splitlines() if x.strip()]
        checks.append(check("H_no_old_manifests_modified",
                            "git diff base..HEAD over old remediation/successor package paths",
                            "no old package files changed",
                            {"changed_old_files": old_changes}, len(old_changes) == 0))
        # no timing keys in canonical JSON evidence
        found_keys = {}
        for fn in sorted(os.listdir(os.path.join(PKG, "raw", "deterministic"))):
            if not fn.endswith(".json") or fn in ("gate_H.json",):
                continue
            obj = json.load(open(os.path.join(PKG, "raw", "deterministic", fn), encoding="utf-8"))
            hits = _has_timing_key(obj)
            if hits:
                found_keys[fn] = sorted(set(hits))
        checks.append(check("H_no_excluded_numeric_fields",
                            "recursive scan canonical deterministic JSON for timing keys",
                            "no timing keys; timings only in raw/telemetry",
                            {"canonical_files": sorted(f for f in os.listdir(os.path.join(PKG, "raw", "deterministic"))
                                                       if f.endswith(".json") and f != "gate_H.json"),
                             "timing_key_hits": found_keys},
                            len(found_keys) == 0))
        run_id = "mr2-" + hashlib.sha256(open(os.path.join(PKG, "SPEC.json"), "rb").read()).hexdigest()[:16]
        res = gate_result("H", REQUIRED_GATES["H"]["name"], checks, [],
                          physical_verdict="PASS" if all(c["passed"] for c in checks) else "FAIL",
                          notes="Deterministic evidence vs telemetry split; disposable replay twice; manifest negative controls; timings not in manifest.",
                          extra={"replay_commit": commit, "canonical_files": c1,
                                 "verify": {"before": [v1_before[0], v2_before[0]],
                                            "after": [v1_after[0], v2_after[0]]}})
        res["schema"] = SCHEMA_VERSION
        res["spec_version"] = SPEC_VERSION
        res["run_id"] = run_id
        with open(os.path.join(PKG, "raw", "deterministic", "gate_H.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(res, f, ensure_ascii=False, indent=2, sort_keys=True)
            f.write("\n")
        print("GATE_H", res["physical_verdict"], "checks", len(checks),
              "failed", [c["id"] for c in checks if not c["passed"]])
        return 0 if res["physical_verdict"] == "PASS" else 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
