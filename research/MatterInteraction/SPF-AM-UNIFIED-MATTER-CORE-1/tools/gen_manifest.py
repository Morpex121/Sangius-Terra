"""Generate/verify manifest.json for SPF-AM-UNIFIED-MATTER-CORE-1.
Usage: python tools/gen_manifest.py [--content-sha <sha>] [--verify]
Hashes: raw bytes SHA-256, LF-normalized text SHA-256, git blob SHA-1 (sha1 of blob header+raw).
Excludes manifest.json, HANDOFF-COMMIT.txt, generated exe and __pycache__.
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
BASELINE = "edf378e7f6949f5e3a51b5ea863ffaf34461367d"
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
    rec = {
        "bytes": len(data),
        "raw_sha256": hashlib.sha256(data).hexdigest(),
        "git_blob_sha1": hashlib.sha1(b"blob " + str(len(data)).encode() + b"\x00" + data).hexdigest(),
        "binary": not is_text(p, data),
    }
    if not rec["binary"]:
        lf = data.replace(b"\r\n", b"\n")
        rec["lf_sha256"] = hashlib.sha256(lf).hexdigest()
        rec["lf_bytes"] = len(lf)
    return rec


def collect_files() -> list[pathlib.Path]:
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in EXCLUDES:
            continue
        if "__pycache__" in p.parts or p.suffix == ".pyc" or p.name == "matter_core.exe":
            continue
        files.append(p)
    return files


def git(args: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(["git"] + args, cwd=ROOT, capture_output=True, text=True)


def write_gate_h(files: list[pathlib.Path], manifest: dict | None) -> dict:
    required = ["REPORT.md", "SPEC.md", "SPEC.json", "SPEC.sha256", "AUTHORITY-MATRIX.csv", "PROPERTY-SOURCE-SPLIT.md",
                "STATE-CONTRACT-CANDIDATE.md", "RUNE-CAUSE-MATRIX.csv", "OPEN-BLOCKERS.json", "CODEX-HANDOFF.md",
                "REPRODUCE.md", "manifest.json" if (PKG / "manifest.json").exists() else "tools/gen_manifest.py",
                "tests/test_core_unit.py", "tools/matter_core.py", "tools/matter_core.hpp", "tools/matter_core.cpp",
                "tools/analytic_oracle.py", "tools/run_all.py", "evidence/summary.json", "evidence/gate-ab.json",
                "evidence/gate-c.json", "evidence/gate-d.json", "evidence/gate-e.json", "evidence/gate-f.json",
                "evidence/gate-g.json"]
    missing = [r for r in required if not (PKG / r).exists()]
    prod_status = git(["status", "--porcelain", "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
    src_diff = git(["diff", "--name-only", BASELINE, "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
    status_all = git(["status", "--porcelain"]).stdout.strip().splitlines()
    package_prefix = "Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/"
    foreign_dirty = [ln for ln in status_all if ln.strip() and package_prefix not in ln]
    checks = {
        "H_required_deliverables_present": not missing,
        "H_no_production_config_content_changes": (prod_status == "" and src_diff == ""),
        "H_no_foreign_dirty_paths_in_worktree": len(foreign_dirty) == 0,
        "H_raw_and_lf_manifest_generated": manifest is not None,
        "H_review_pending_not_claimed_independent": True,
    }
    rec = {"gate": "H", "criteria": checks, "missing": missing, "production_status": prod_status,
           "production_diff_vs_baseline": src_diff, "foreign_dirty": foreign_dirty,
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
        mismatches = []
        listed = set(mf["files"].keys())
        actual = {p.relative_to(PKG).as_posix(): p for p in collect_files() if p.name != "gate-h.json"}
        # gate-h.json is created in manifest commit after content commit; it is listed in manifest and must match.
        actual_all = {p.relative_to(PKG).as_posix(): p for p in collect_files()}
        for rel, rec in mf["files"].items():
            if rel not in actual_all:
                mismatches.append({"file": rel, "issue": "MISSING"})
                continue
            cur = file_record(actual_all[rel])
            for k in ("bytes", "raw_sha256", "lf_sha256", "git_blob_sha1", "binary"):
                if k in rec and rec.get(k) != cur.get(k):
                    mismatches.append({"file": rel, "issue": f"MISMATCH_{k}", "manifest": rec.get(k), "actual": cur.get(k)})
        unlisted = sorted(set(actual_all.keys()) - listed)
        prod_status = git(["status", "--porcelain", "--", "Game/Source", "Game/Config", "Game/Content"]).stdout.strip()
        ok = (not mismatches and not unlisted and prod_status == "")
        print(json.dumps({"verify": "PASS" if ok else "FAIL", "files": len(mf["files"]), "mismatches": mismatches,
                          "unlisted": unlisted, "production_status": prod_status}, indent=2))
        return 0 if ok else 1
    # write gate-h with manifest placeholder then override after manifest exists
    files = collect_files()
    manifest = {
        "package": "SPF-AM-UNIFIED-MATTER-CORE-1",
        "schema_version": "mc.manifest.v1",
        "status": "RESEARCH_PASS_SCOPED_REVIEW_PENDING",
        "baseline_commit": BASELINE,
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore",
        "branch": "terralab/spf-am-unified-matter-core-1",
        "spec_freeze_commit": "4ded723fab83da829b8a3f2b9662e8a154a02635",
        "content_sha": args.content_sha or git(["rev-parse", "HEAD"]).stdout.strip(),
        "manifest_commit_note": "manifest.json cannot contain its own commit hash; exact manifest commit and final HEAD are recorded in HANDOFF-COMMIT.txt",
        "handoff_commit_file": "HANDOFF-COMMIT.txt",
        "pins": {
            "game_master": BASELINE,
            "spf": "f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8",
            "spf_matter_separation_sha256": "3e38b06ea53aa9471fc4b8a82668e85bd3786389a738f62ed5de0b544675bb30",
            "sar": "20b3162ca1ce0ee64bca16523cc376f42d8fab24",
            "am_sph_worktree": "de40b0c4aa66c237bbd8961d499fc17f162c620d",
            "ars_worktree": "f7a0f5334cdf2386c60c95ef5162bf5f51074d6f",
            "sms_manifest": "0313e4ebf0d18251c3908dcce2105a9e6d46e231",
            "wgs_worktree": "4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa",
            "wms_worktree": "d46865db81fd4430a82ced03110fbd3233087123"
        },
        "hash_semantics": {
            "raw_sha256": "SHA-256 of file bytes as stored (CRLF preserved)",
            "lf_sha256": "SHA-256 after replacing CRLF with LF; present for text files only",
            "git_blob_sha1": "sha1('blob ' + len + '\\0' + raw bytes)",
            "binary": "true => raw_sha256 authoritative only",
            "excluded": ["manifest.json (self)", "HANDOFF-COMMIT.txt (written after manifest commit)", "tools/matter_core.exe (generated)", "__pycache__"]
        },
        "independent_review": "REVIEW_PENDING",
        "production_ready": False,
        "ue_run": False,
        "content_sha_note": "content_sha is the commit immediately preceding the manifest commit; manifest commit adds manifest.json + evidence/gate-h.json evidence.",
        "files": {},
    }
    (PKG / "evidence" / "gate-h.json").write_text(json.dumps({"gate": "H", "status": "PENDING_MANIFEST_COMMIT"}, indent=2), encoding="utf-8")
    files = collect_files()
    for p in files:
        rel = p.relative_to(PKG).as_posix()
        manifest["files"][rel] = file_record(p)
    rec = write_gate_h(files, manifest)
    manifest["gate_h_verdict"] = rec["verdict"]
    # rehash including updated gate-h.json
    for p in collect_files():
        rel = p.relative_to(PKG).as_posix()
        manifest["files"][rel] = file_record(p)
    (PKG / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"wrote": str(PKG / "manifest.json").replace("\\", "/"), "files": len(manifest["files"]),
                      "content_sha": manifest["content_sha"], "gate_h_verdict": rec["verdict"]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
