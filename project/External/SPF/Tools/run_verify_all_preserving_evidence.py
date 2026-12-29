#!/usr/bin/env python3
"""Run Tools/verify_all.py while preserving all pre-existing Evidence files byte-identically.

verify_all regenerates baseline Evidence outputs by design. Pack 2 requires no existing
evidence rewrite. This wrapper snapshots Evidence/ before the run, runs verify_all,
copies the new verify-all summary / Python test log to additive paths, and restores all
pre-existing Evidence files. New gate evidence files created during the run are kept.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--summary-out", required=True)
    parser.add_argument("--python-log-out", required=True)
    parser.add_argument("--verify-log-out", required=True)
    parser.add_argument("--audit-out", default="")
    args = parser.parse_args()
    import hashlib, json
    ev = ROOT / "Evidence"
    backup = Path(tempfile.mkdtemp(prefix="spf_evidence_backup_"))
    existing = sorted([p for p in ev.rglob("*") if p.is_file()], key=lambda p: p.relative_to(ev).as_posix())
    before_hashes = {}
    for p in existing:
        rel = p.relative_to(ev)
        before_hashes[rel.as_posix()] = hashlib.sha256(p.read_bytes()).hexdigest()
        dst = backup / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, dst)
    proc = subprocess.run([sys.executable, "-X", "utf8", str(ROOT / "Tools" / "verify_all.py")],
                          cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=1800, check=False)
    combined = (proc.stdout or "") + "\n" + (proc.stderr or "")
    Path(args.verify_log_out).write_text(combined, encoding="utf-8")
    new_summary = ev / "verify-all-summary.json"
    new_py_log = ev / "python-tests.log"
    if new_summary.is_file():
        Path(args.summary_out).write_text(new_summary.read_text(encoding="utf-8"), encoding="utf-8")
    if new_py_log.is_file():
        Path(args.python_log_out).write_text(new_py_log.read_text(encoding="utf-8"), encoding="utf-8")
    # Restore every pre-existing Evidence file byte-identically.
    for p in existing:
        rel = p.relative_to(ev)
        shutil.copy2(backup / rel, p)
    after_files = sorted([p for p in ev.rglob("*") if p.is_file()], key=lambda p: p.relative_to(ev).as_posix())
    after_hashes = {p.relative_to(ev).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in after_files}
    changed = sorted(k for k in before_hashes if after_hashes.get(k) != before_hashes[k])
    missing = sorted(k for k in before_hashes if k not in after_hashes)
    new_files = sorted(k for k in after_hashes if k not in before_hashes)
    if args.audit_out:
        audit = {
            "command": "python Tools/run_verify_all_preserving_evidence.py",
            "verify_all_returncode": proc.returncode,
            "preexisting_evidence_file_count": len(before_hashes),
            "preexisting_changed_after_restore": changed,
            "preexisting_missing_after_restore": missing,
            "preexisting_all_byte_identical_after_restore": not changed and not missing,
            "new_evidence_files_created_during_run": new_files,
            "before_sha256": before_hashes,
            "after_sha256_all_preexisting": {k: after_hashes.get(k) for k in before_hashes},
            "additive_summary_copy": args.summary_out,
            "additive_python_log_copy": args.python_log_out,
            "additive_verify_log_copy": args.verify_log_out,
        }
        Path(args.audit_out).write_text(json.dumps(audit, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    shutil.rmtree(backup, ignore_errors=True)
    print(f"VERIFY_ALL_RC={proc.returncode}")
    if new_summary.is_file():
        print(f"SUMMARY_COPY={args.summary_out}")
        print(f"PYTHON_LOG_COPY={args.python_log_out}")
        print(f"VERIFY_LOG_COPY={args.verify_log_out}")
        print(f"PREEXISTING_EVIDENCE_FILES_PRESERVED={len(existing)}")
        print("SUMMARY_TAIL=" + "\n".join((proc.stdout or "").strip().splitlines()[-12:]))
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
