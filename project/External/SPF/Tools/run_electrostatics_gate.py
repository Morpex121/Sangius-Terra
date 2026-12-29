#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-ELECTROSTATIC-REFERENCE-1."""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.electrostatics_suite import SPEC_PATH, generate_seeded_corpus, run_electrostatic_suite  # noqa: E402

EVIDENCE_PATH = ROOT / "Evidence" / "spf-electrostatic-reference-1.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "spf-electrostatic-benchmark-raw.json"
CORPUS_PATH = ROOT / "Evidence" / "spf-electrostatic-corpus.json"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def git(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=30, check=False)


def workspace_audit() -> dict:
    out = {}
    for label, path in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                        ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),
                        ("WMS", Path("C:/Users/Hasee/Desktop/projekt/SangiusWorldModel")),
                        ("SPF_UE_Lab", Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab"))):
        rec = {"path": str(path).replace("\\", "/"), "read_only": True, "spf_modified": False}
        if path.exists():
            h = git(["rev-parse", "HEAD"], path)
            rec["head_observed"] = h.stdout.strip() if h.returncode == 0 else None
            s = git(["status", "--porcelain"], path)
            rec["worktree_dirty_observed"] = bool(s.stdout.strip()) if s.returncode == 0 else None
        out[label] = rec
    return out


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(EVIDENCE_PATH))
    parser.add_argument("--no-bench", action="store_true")
    args = parser.parse_args()
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    status = git(["status", "--porcelain"]).stdout
    before_audit = workspace_audit()
    build_proc = subprocess.run(
        ["powershell", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "Tools" / "build_em_core.ps1")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=300, cwd=str(ROOT), check=False,
    )
    if build_proc.returncode != 0:
        print(build_proc.stdout[-2000:] + "\n" + build_proc.stderr[-2000:], file=sys.stderr)
        return 1
    result = run_electrostatic_suite(run_benchmark=not args.no_bench)
    corpus = generate_seeded_corpus()
    CORPUS_PATH.write_text(json.dumps({
        "gate": "SPF-ELECTROSTATIC-REFERENCE-1",
        "seed": 20261220,
        "generated_by": "Tools/run_electrostatics_gate.py",
        "corpus_sha256": result["seeded_corpus"]["cases_sha256"],
        "cases": corpus,
    }, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    benchmark = result.pop("benchmark")
    BENCH_RAW_PATH.write_text(json.dumps({
        "gate": "SPF-ELECTROSTATIC-REFERENCE-1",
        "generated_at_utc": now_utc(),
        "protocol": {"sizes_N": [16, 128, 512], "warmup_per_size": 2, "repeats_per_size": 5},
        "ue_speedup": "NOT_MEASURED",
        "scope": benchmark.get("scope"),
        "environment": benchmark.get("environment"),
        "measurements": benchmark.get("sizes", {}),
    }, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    after_audit = workspace_audit()
    evidence = {
        "gate": "SPF-ELECTROSTATIC-REFERENCE-1",
        "pack": "SPF-ELECTROMAGNETISM-FOUNDATION-PACK-1",
        "generated_at_utc": now_utc(),
        "baseline_commit_expected": spec["baseline_commit"],
        "actual_head_before_commit": head,
        "worktree_dirty_before_run": bool(status.strip()),
        "predeclared_spec": {
            "path": "Data/Reference/spf_electrostatic_reference_spec.json",
            "sha256": sha256_file(SPEC_PATH),
            "created_before_implementation": spec.get("created_before_implementation"),
            "change_log": spec.get("change_log"),
        },
        **result,
        "benchmark": benchmark,
        "native_build": {
            "command": "powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1",
            "returncode": build_proc.returncode,
            "toolchain": "MSVC C++17 /W4 /permissive- /utf-8 (CMake Visual Studio 18 2026 Release)",
            "stdout_tail": build_proc.stdout[-1200:],
        },
        "artifacts": {
            "raw_benchmark": "Evidence/spf-electrostatic-benchmark-raw.json",
            "raw_benchmark_sha256": sha256_file(BENCH_RAW_PATH),
            "seeded_corpus": "Evidence/spf-electrostatic-corpus.json",
            "seeded_corpus_sha256": sha256_file(CORPUS_PATH),
            "native_driver": "Core/bin/spf-electrostatics-driver.exe",
            "native_driver_source_sha256": sha256_file(ROOT / "Core/src/Electrostatics.cpp"),
        },
        "workspace_audit_before": before_audit,
        "workspace_audit_after": after_audit,
        "toolchain_note": "Python reference + MSVC C++17 native driver/tests; no external runtime dependency; no UE/Game/SAR/WMS execution",
    }
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "status": evidence["status"],
        "checks": {k: v for k, v in evidence["checks"].items() if not v},
        "parity": evidence["parity"],
        "negative_controls": evidence["negative_controls"],
    }, indent=2, ensure_ascii=False))
    return 0 if evidence["status"] == "VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
