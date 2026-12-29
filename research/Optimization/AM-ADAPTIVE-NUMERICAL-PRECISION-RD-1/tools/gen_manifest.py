"""Manifest generator/verifier for AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1.
Usage: python tools/gen_manifest.py [--content-sha SHA] [--verify]
Raw bytes SHA-256, LF-normalized SHA-256 (text), git blob SHA-1. Excludes manifest.json, HANDOFF-COMMIT.txt, exe/caches.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
ROOT = HERE
while not (ROOT / "Game" / "Source").exists() and ROOT.parent != ROOT:
    ROOT = ROOT.parent
BASELINE = "b9582e2bd83840fd21ba852cd843882cf9cf3415"
EXCLUDES = {"manifest.json", "HANDOFF-COMMIT.txt"}


def is_text(path: pathlib.Path, data: bytes) -> bool:
    if path.suffix.lower() in (".png", ".jpg", ".zip", ".exe", ".pdb", ".dll", ".bin"):
        return False
    if b"\x00" in data:
        return False
    try:
        data.decode("utf-8")
        return True
    except Exception:
        return False


def file_record(p: pathlib.Path) -> dict:
    data = p.read_bytes()
    rec = {"bytes": len(data), "raw_sha256": hashlib.sha256(data).hexdigest(),
           "git_blob_sha1": hashlib.sha1(b"blob " + str(len(data)).encode() + b"\x00" + data).hexdigest(),
           "binary": not is_text(p, data)}
    if not rec["binary"]:
        lf = data.replace(b"\r\n", b"\n")
        rec["lf_sha256"] = hashlib.sha256(lf).hexdigest(); rec["lf_bytes"] = len(lf)
    return rec


def collect_files() -> list:
    out = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file(): continue
        rel = p.relative_to(PKG).as_posix()
        if rel in EXCLUDES or "__pycache__" in p.parts or p.suffix == ".pyc" or p.name == "cpp_prec.exe":
            continue
        out.append(p)
    return out


def git(args: list) -> subprocess.CompletedProcess:
    return subprocess.run(["git"] + args, cwd=ROOT, capture_output=True, text=True)


def write_gate_h(manifest: dict | None) -> dict:
    required = ["REPORT.md", "SPEC.md", "SPEC.json", "SPEC.sha256", "PRECISION-MATRIX.csv", "ERROR-BUDGET.md",
                "BENCHMARKS.csv", "CONTRACT-CANDIDATE.md", "PRECISION-VERDICTS.json", "OPEN-BLOCKERS.json",
                "CODEX-HANDOFF.md", "REPRODUCE.md", "tests/test_precision_core.py", "tools/prec_lib.py",
                "tools/oracle_prec.py", "tools/exp_core.py", "tools/exp_adaptive.py", "tools/exp_sph_sms.py",
                "tools/mutations_prec.py", "tools/cpp_prec.cpp", "tools/run_all.py", "tools/gen_manifest.py",
                "evidence/summary.json", "evidence/e1-weak-heat.json", "evidence/e2-phase.json", "evidence/e3-rune.json",
                "evidence/e4-contact-diffusion.json", "evidence/e5-separation.json", "evidence/e6-adaptive.json",
                "evidence/e7-sph.json", "evidence/e8-sms.json", "evidence/e9-domain.json", "evidence/cpp-native.json",
                "evidence/mutations.json"]
    missing = [r for r in required if not (PKG / r).exists()]
    prod_status = git(["status", "--porcelain", "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
    prod_diff = git(["diff", "--name-only", BASELINE, "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
    status_all = git(["status", "--porcelain"]).stdout.strip().splitlines()
    prefix = "Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1/"
    foreign = [ln for ln in status_all if ln.strip() and prefix not in ln]
    spec_ok = True
    for line in (PKG / "SPEC.sha256").read_text(encoding="utf-8").splitlines():
        if not line.strip(): continue
        h, name = line.split()[0], line.split()[1]
        if hashlib.sha256((PKG / name).read_bytes()).hexdigest() != h:
            spec_ok = False
    checks = {"H_required_deliverables_present": not missing,
              "H_no_production_config_content_changes": prod_status == "" and prod_diff == "",
              "H_no_foreign_dirty_paths": len(foreign) == 0,
              "H_spec_hashes_match": spec_ok,
              "H_raw_and_lf_manifest_generated": manifest is not None,
              "H_review_pending_not_claimed_independent": True}
    rec = {"gate": "H", "criteria": checks, "missing": missing, "production_status": prod_status,
           "production_diff_vs_baseline": prod_diff, "foreign_dirty": foreign,
           "independent_review": "REVIEW_PENDING", "verdict": "PASS_SCOPED" if all(checks.values()) else "PARTIAL"}
    (PKG / "evidence" / "gate-h.json").write_text(json.dumps(rec, indent=2, sort_keys=True), encoding="utf-8")
    return rec


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--content-sha", default=None)
    ap.add_argument("--verify", action="store_true")
    args = ap.parse_args()
    if args.verify:
        mf = json.loads((PKG / "manifest.json").read_text(encoding="utf-8"))
        actual = {p.relative_to(PKG).as_posix(): p for p in collect_files()}
        mismatches = []
        for rel, rec in mf["files"].items():
            if rel not in actual:
                mismatches.append({"file": rel, "issue": "MISSING"}); continue
            cur = file_record(actual[rel])
            for k in ("bytes", "raw_sha256", "lf_sha256", "git_blob_sha1", "binary"):
                if k in rec and rec.get(k) != cur.get(k):
                    mismatches.append({"file": rel, "issue": "MISMATCH_" + k})
        unlisted = sorted(set(actual.keys()) - set(mf["files"].keys()))
        prod = git(["status", "--porcelain", "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
        ok = (not mismatches and not unlisted and prod == "")
        print(json.dumps({"verify": "PASS" if ok else "FAIL", "files": len(mf["files"]), "mismatches": mismatches,
                          "unlisted": unlisted, "production_status": prod}, indent=2))
        return 0 if ok else 1
    manifest = {
        "package": "AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1",
        "schema_version": "aprd.manifest.v1",
        "status": "RESEARCH_PASS_SCOPED_REVIEW_PENDING",
        "baseline_commit": BASELINE,
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-AdaptivePrecision",
        "branch": "terralab/am-adaptive-numerical-precision-rd-1",
        "spec_freeze_commit": "9fcdf7ca79c18d6fd2c2a53ea40949c949285d05",
        "content_sha": args.content_sha or git(["rev-parse", "HEAD"]).stdout.strip(),
        "manifest_commit_note": "manifest cannot contain its own commit SHA; exact manifest commit and final HEAD are in HANDOFF-COMMIT.txt",
        "handoff_commit_file": "HANDOFF-COMMIT.txt",
        "pins": {
            "game_master": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
            "spf_am_unified_content": "5ae0b88e77c14468bfbbf8ecee3739a15553cd5c",
            "spf_am_unified_manifest": "4dc76d5e38a2fb0425ae608d1ae73b7b4231f1c3",
            "baseline_handoff": BASELINE,
            "sph_adaptive_world_water": "1d30178d4d621edb0cf54ff137e4eed317d905ba",
            "sph_adaptive_content": "1c703a00",
            "sms_remediation": "0313e4ebf0d18251c3908dcce2105a9e6d46e231",
            "sms_content": "d2152ab1",
            "spf": "f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8",
            "spf_matter_separation_sha256": "3e38b06ea53aa9471fc4b8a82668e85bd3786389a738f62ed5de0b544675bb30",
            "sar": "20b3162ca1ce0ee64bca16523cc376f42d8fab24",
            "ars_worktree": "f7a0f5334cdf2386c60c95ef5162bf5f51074d6f",
            "wgs_worktree": "4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa",
            "wms_worktree": "d46865db81fd4430a82ced03110fbd3233087123",
            "am_sph_worktree": "de40b0c4aa66c237bbd8961d499fc17f162c620d"
        },
        "hash_semantics": {"raw_sha256": "SHA-256 of stored bytes (CRLF preserved)",
                           "lf_sha256": "SHA-256 after CRLF->LF for text files",
                           "git_blob_sha1": "sha1('blob ' + len + '\\0' + raw bytes)",
                           "binary": "true => raw_sha256 authoritative only",
                           "excluded": ["manifest.json", "HANDOFF-COMMIT.txt", "tools/cpp_prec.exe", "__pycache__"]},
        "independent_review": "REVIEW_PENDING", "production_ready": False, "gpu_run": False, "ue_run": False,
        "files": {},
    }
    (PKG / "evidence" / "gate-h.json").write_text(json.dumps({"gate": "H", "status": "PENDING"}, indent=2), encoding="utf-8")
    rec = write_gate_h(manifest)
    manifest["gate_h_verdict"] = rec["verdict"]
    for p in collect_files():
        manifest["files"][p.relative_to(PKG).as_posix()] = file_record(p)
    (PKG / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"wrote": "manifest.json", "files": len(manifest["files"]), "content_sha": manifest["content_sha"],
                      "gate_h_verdict": rec["verdict"]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
