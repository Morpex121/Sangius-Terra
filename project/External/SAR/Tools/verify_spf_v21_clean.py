#!/usr/bin/env python3
"""Verify a clean SPF-SAR-2.1 checkout or git-archive extraction.

- With git metadata (clean checkout): verify HEAD equals expected final commit,
  working tree clean, git tree blobs equal exact vendored bytes (no EOL shift),
  run contract checks/tests without modifying source.
- Without git metadata (archive extraction): verify bytes against checked-in
  provenance manifest; do NOT fabricate ancestry/git checks (explicitly N/A).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

LIVE_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(LIVE_ROOT / "Core" / "python"))


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def git(root: Path, *args: str, binary: bool = False):
    p = subprocess.run(["git", "-C", str(root), *args], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
    if binary:
        return p.returncode, p.stdout, p.stderr
    return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")


def verify(root: Path, expected_commit: str | None, run_tests: bool) -> dict:
    root = root.resolve()
    checks: dict[str, bool] = {}
    notes: dict[str, str] = {}
    prov_path = root / "Data/SPFContract/v2.1/PROVENANCE-MANIFEST.json"
    prov = json.loads(prov_path.read_text(encoding="utf-8"))
    missing_or_bad = []
    for e in prov["entries"]:
        p = root / e["target_path"]
        if not p.is_file():
            missing_or_bad.append({"path": e["target_path"], "error": "missing"})
        elif sha(p.read_bytes()) != e["sha256"]:
            missing_or_bad.append({"path": e["target_path"], "error": "sha256_mismatch"})
    checks["vendored_entries_match_checked_in_provenance"] = len(missing_or_bad) == 0 and len(prov["entries"]) == 61
    ga = (root / ".gitattributes").read_text(encoding="utf-8") if (root / ".gitattributes").exists() else ""
    checks["byte_preserving_gitattributes_present"] = "Data/SPFContract/** -text" in ga
    core = {
        "Data/SPFContract/v2.1/Integration/SAR/spf-sar-contract.v2.1.schema.json": "880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c",
        "Data/SPFContract/v2.1/Integration/SAR/spf-sar-operation-result.v2.1.schema.json": "f5ea5b909eca7f5c13b994a13c0563885e883209fa967d8543080f2763008082",
        "Data/SPFContract/v2.1/Integration/SAR/spf-sar-semantic-spec.v2.1.json": "4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04",
        "Data/SPFContract/v2.1/Integration/SAR/v2.1/fixture-manifest.json": "9061543088934ec1330c1a73e290798048b651114b059e45cec1711f226ae424",
        "Data/SPFContract/v2.1/Integration/SAR/v2.1/behavioral-scenarios.json": "a99df5535c0a6a89dc8863c1a2875929a87fa9f70481429c1f18c831a67bf488",
        "Data/SPFContract/v2.1/Integration/SAR/v2.1/trace-matrix.json": "0981ca4e6742eece6014437d86a24a401a7c3cfd2159d5d2be251ce0d4702ddf",
        "Data/SPFContract/v2.1/Integration/SAR/spf-sar-migration-packet.v2.1.json": "7861b5281b1edd30fd6ea265cd78de07109e5bf9a326b579487d28feb9a31c72",
        "Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json": "3de6de13580f74fac2fe01988f0939669bb377032f975aa0e69560fe22e19563",
        "Data/SPFContract/legacy-v1/spf-sar-interface.schema.json": "96e1148db033f2a3f96be3cff1b0f9236e251896dcdbb7a943320a9cec864b88",
        "Data/SPFContract/legacy-v1/spf-sar-interface.fixture.json": "7529b96f6d56f33cfe315bfa950b27fcf0740038c712e0562b6a3f85e3c2d831",
    }
    core_bad = []
    for rel, exp in core.items():
        p = root / rel
        if not p.is_file() or sha(p.read_bytes()) != exp:
            core_bad.append(rel)
    checks["canonical_schema_old_legacy_exact_bytes"] = len(core_bad) == 0
    fixture_manifest = json.loads(
        (root / "Data/SPFContract/v2.1/Integration/SAR/v2.1/fixture-manifest.json").read_text(encoding="utf-8"))
    fx_bad = []
    for fx in fixture_manifest["fixtures"]:
        p = root / "Data/SPFContract/v2.1" / fx["path"]
        if not p.is_file() or (fx.get("sha256") and sha(p.read_bytes()) != fx["sha256"]):
            fx_bad.append(fx["path"])
    checks["all_50_fixtures_exact_bytes"] = len(fx_bad) == 0 and len(fixture_manifest["fixtures"]) == 50

    git_meta = (root / ".git").exists()
    git_info = {"git_metadata_present": git_meta}
    if git_meta:
        rc, head, _ = git(root, "rev-parse", "HEAD")
        rc2, status, _ = git(root, "status", "--porcelain")
        git_info.update({"head": head.strip() if rc == 0 else None,
                         "working_tree_clean": rc2 == 0 and not status.strip(),
                         "status_porcelain": status.strip().splitlines()[:20]})
        checks["checkout_head_matches_expected_commit"] = bool(expected_commit) and head.strip() == expected_commit
        checks["checkout_clean"] = rc2 == 0 and not status.strip()
        blob_bad = []
        all_blob_paths = list(core.keys()) + [e["target_path"] for e in prov["entries"]]
        for rel in all_blob_paths:
            rcb, blob, _ = git(root, "show", f"HEAD:{rel}", binary=True)
            if rcb != 0 or sha(blob) != sha((root / rel).read_bytes()):
                blob_bad.append(rel)
        checks["git_tree_blobs_equal_working_bytes"] = len(blob_bad) == 0
        git_info["blob_mismatches"] = blob_bad[:10]
        git_info["ancestry_verification"] = "GIT_METADATA_PRESENT_HEAD_VERIFIED"
    else:
        git_info["ancestry_verification"] = "NOT_APPLICABLE_ARCHIVE_HAS_NO_GIT_METADATA"
        notes["archive"] = "Archive extraction verified via checked-in provenance manifest; no fabricated git ancestry check."
        checks["git_metadata_free_archive_internal_provenance"] = True

    # Run read-only contract checks inside target root using its own code/data.
    eval_code = (
        "import json,sys; sys.path.insert(0, sys.argv[1]); "
        "from sar import spf_contract_v21 as v; from sar import spf_contract_v21_checks as c; "
        "f=v.validate_v21_fixtures(); b=v.run_v21_behavioral_scenarios(); "
        "cf=v.run_v21_conformance(); r=c.run_remediation_checks(); "
        "z=c.run_randomized_lifecycle_sequences(seed_count=4,steps_per_seed=20); "
        "print(json.dumps({'fixtures':f['fixture_count'],'fixtures_status':f['status'],"
        "'behavioral_status':b['status'],'behavioral_passed':b['passed'],'behavioral_count':b['scenario_count'],"
        "'conformance_status':cf['status'],'remediation_status':r['status'],'remediation_passed':r['passed'],"
        "'remediation_count':r['finding_count'],'random_status':z['status']}))"
    )
    p = subprocess.run([sys.executable, "-c", eval_code, str(root / "Core" / "python")],
                       cwd=str(root), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       text=True, encoding="utf-8", errors="replace", timeout=300)
    eval_res = {"exit_code": p.returncode, "stdout": p.stdout[-1000:], "stderr": p.stderr[-1000:]}
    try:
        parsed = json.loads(p.stdout.strip().splitlines()[-1])
    except Exception:
        parsed = {}
    eval_res["summary"] = parsed
    checks["clean_root_fixtures_50_pass"] = parsed.get("fixtures_status") == "PASS" and parsed.get("fixtures") == 50
    checks["clean_root_behavioral_23_pass"] = parsed.get("behavioral_status") == "PASS" and parsed.get("behavioral_passed") == 23
    checks["clean_root_d14_conformance_pass"] = parsed.get("conformance_status") == "PASS"
    checks["clean_root_remediation_d01_d14_pass"] = parsed.get("remediation_status") == "PASS" and parsed.get("remediation_passed") == 14
    checks["clean_root_random_sequences_pass"] = parsed.get("random_status") == "PASS"

    test_res = None
    if run_tests:
        tp = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "Tests"],
                            cwd=str(root), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            text=True, encoding="utf-8", errors="replace", timeout=900)
        tail = (tp.stdout + "\n" + tp.stderr)[-1500:]
        test_res = {"exit_code": tp.returncode, "tail": tail}
        checks["clean_root_full_unittest_pass"] = tp.returncode == 0 and "OK" in tail and "FAILED" not in tail

    return {
        "gate": "SAR-SPF-AUDIT-REMEDIATION-1-CLEAN-VERIFICATION",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "mode": "checkout" if git_meta else "archive",
        "root": str(root).replace("\\", "/"),
        "expected_commit": expected_commit,
        "checks": checks,
        "missing_or_bad_entries": missing_or_bad,
        "core_bad": core_bad,
        "fixture_bad": fx_bad,
        "git": git_info,
        "contract_eval": eval_res,
        "full_unittest": test_res,
        "notes": notes,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--expected-commit", default="")
    ap.add_argument("--run-tests", action="store_true")
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    res = verify(Path(args.root), args.expected_commit or None, args.run_tests)
    if args.out:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(json.dumps(res, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(res, indent=2, ensure_ascii=False))
    return 0 if res["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
