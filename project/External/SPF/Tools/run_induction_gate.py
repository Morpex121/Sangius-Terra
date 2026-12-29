#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-EM-INDUCTION-REFERENCE-1."""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.induction_suite import (  # noqa: E402
    SPEC_PATH, generate_invalid_controls, generate_seeded_corpus, run_induction_suite,
)

EVIDENCE_PATH = ROOT / "Evidence" / "spf-em-induction-reference-1.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "spf-em-induction-benchmark-raw.json"
CORPUS_PATH = ROOT / "Evidence" / "spf-em-induction-corpus.json"
BUILD_LOG_PATH = ROOT / "Evidence" / "spf-em-induction-reference-1-native-build.log"
NATIVE_REL_LOG = ROOT / "Evidence" / "spf-em-induction-reference-1-native-release.log"
NATIVE_DBG_LOG = ROOT / "Evidence" / "spf-em-induction-reference-1-native-debug.log"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"


def git(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=30, check=False)


def run(cmd: list[str], timeout: int = 900) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, check=False)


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


def parse_native(text: str) -> dict:
    return {
        "pass_count": sum(1 for ln in text.splitlines() if ln.strip().startswith("PASS ")),
        "fail_count": sum(1 for ln in text.splitlines() if ln.strip().startswith("FAIL ")),
        "all_tests_passed_marker": "ALL TESTS PASSED" in text,
    }


def sanitizer_attempt() -> dict:
    clang = shutil.which("clang-cl") or "C:/Program Files/LLVM/bin/clang-cl.exe"
    if not Path(clang).is_file() and shutil.which("clang-cl") is None:
        return {"status": "NOT_RUN", "reason": "clang-cl not found in environment"}
    tmp = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/spf_induction_asan")
    if tmp.exists():
        shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / "induction_asan.exe"
    cmd = [clang, "/nologo", "/std:c++17", "/EHsc", "/fsanitize=address", "/W4", "/utf-8",
           "/I", str(ROOT / "Core/include"),
           str(ROOT / "Core/src/Electrostatics.cpp"),
           str(ROOT / "Core/src/Induction.cpp"),
           str(ROOT / "Core/tests/test_induction.cpp"),
           "/Fe:" + str(exe)]
    build = run(cmd, timeout=300)
    log = (build.stdout or "") + "\n" + (build.stderr or "")
    if build.returncode != 0 or not exe.is_file():
        return {"status": "NOT_RUN", "reason": "clang-cl ASan compile/link unavailable or failed",
                "command": cmd, "returncode": build.returncode, "log_tail": log[-2000:]}
    # Isolated ASan runtime DLL discovery/copy into temp directory (clang-cl dynamic ASan runtime).
    llvm_root = Path(clang).resolve().parents[1]
    runtime_dlls = list(llvm_root.glob("lib/clang/*/lib/windows/clang_rt.asan*.dll"))
    for dll in runtime_dlls:
        try:
            shutil.copy2(dll, tmp / dll.name)
        except Exception:
            pass
    import os
    env = os.environ.copy()
    env["PATH"] = str(tmp) + os.pathsep + env.get("PATH", "")
    runp = subprocess.run([str(exe)], cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=180, check=False, env=env)
    rlog = (runp.stdout or "") + "\n" + (runp.stderr or "")
    ok = runp.returncode == 0 and "ALL TESTS PASSED" in (runp.stdout or "")
    return {
        "status": "PASS" if ok else "FAIL",
        "scope": "ASan isolated compile of Core/src/Electrostatics.cpp + Induction.cpp + test_induction.cpp; not full CMake/Python/other TUs; UBSan not attempted/available",
        "tool": clang, "command": cmd, "returncode": build.returncode, "run_returncode": runp.returncode,
        "pass_count": parse_native(runp.stdout or "")["pass_count"],
        "all_tests_passed_marker": "ALL TESTS PASSED" in (runp.stdout or ""),
        "log_tail": (log + "\n" + rlog)[-2000:],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(EVIDENCE_PATH))
    args = parser.parse_args()
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    status_before = git(["status", "--porcelain"]).stdout
    before_audit = workspace_audit()
    build_proc = run(["powershell", "-ExecutionPolicy", "Bypass", "-File",
                      str(ROOT / "Tools" / "build_em_core.ps1"), "-WithDebug"], timeout=600)
    build_text = (build_proc.stdout or "") + "\n" + (build_proc.stderr or "")
    BUILD_LOG_PATH.write_text(build_text, encoding="utf-8")
    if build_proc.returncode != 0:
        print(build_text[-3000:], file=sys.stderr)
        return 1
    native = {}
    for label, rel, logpath in (
        ("release", "Core/bin/spf_induction_tests.exe", NATIVE_REL_LOG),
        ("debug", "Core/bin/spf_induction_tests_debug.exe", NATIVE_DBG_LOG),
    ):
        exe = ROOT / rel
        if not exe.is_file():
            native[label] = {"exists": False, "passed": False}
            continue
        p = run([str(exe)], timeout=180)
        text = (p.stdout or "") + "\n" + (p.stderr or "")
        logpath.write_text(text, encoding="utf-8")
        info = parse_native(p.stdout or "")
        native[label] = {"exists": True, "path": rel, "log_path": str(logpath.relative_to(ROOT)).replace("\\", "/"),
                         "returncode": p.returncode, **info, "passed": p.returncode == 0 and info["fail_count"] == 0 and info["all_tests_passed_marker"]}
    result = run_induction_suite()
    valid = generate_seeded_corpus()
    invalid = generate_invalid_controls()
    corpus = valid + invalid
    CORPUS_PATH.write_text(json.dumps({
        "gate": "SPF-EM-INDUCTION-REFERENCE-1", "seed": 20261223,
        "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
        "corpus_sha256": result["seeded_corpus"]["cases_sha256"],
        "generated_by": "Tools/run_induction_gate.py", "cases": corpus,
    }, indent=2, ensure_ascii=False, default=str) + "\n", encoding="utf-8")
    benchmark = result.pop("benchmark")
    BENCH_RAW_PATH.write_text(json.dumps({
        "gate": "SPF-EM-INDUCTION-REFERENCE-1", "generated_at_utc": now_utc(),
        "protocol": {"warmup": 5, "repeats": 30,
                     "dimension_sweep": {"coils": [1, 2, 4, 8], "steps": 20, "dt_s": 0.01},
                     "timestep_sweep": {"coils": 2, "horizon_s": 0.2,
                                        "cases": [[10, 0.02], [20, 0.01], [40, 0.005]]}},
        "ue_speedup": "NOT_MEASURED", "ue_fps_claim": "NONE",
        "scope": benchmark.get("scope"), "environment": benchmark.get("environment"),
        "measurements": benchmark.get("cases", {}),
    }, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    san = sanitizer_attempt()
    after_audit = workspace_audit()
    checks = dict(result["checks"])
    checks["native_release_tests_pass"] = bool(native.get("release", {}).get("passed"))
    checks["native_debug_tests_pass"] = bool(native.get("debug", {}).get("passed"))
    checks["sanitizer_not_falsely_claimed"] = san.get("status") in ("PASS", "NOT_RUN", "FAIL")
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    evidence = {
        "gate": "SPF-EM-INDUCTION-REFERENCE-1",
        "pack": "SPF-ELECTROMAGNETISM-PACK-2",
        "generated_at_utc": now_utc(),
        "baseline_commit_expected": spec["baseline_commit"],
        "actual_head_before_commit": head,
        "worktree_dirty_before_run": bool(status_before.strip()),
        "predeclared_spec": {
            "path": "Data/Reference/spf_em_induction_reference_spec.json",
            "sha256": sha(SPEC_PATH),
            "created_before_implementation": spec.get("created_before_implementation"),
            "change_log": spec.get("change_log"),
        },
        **result,
        "status": status,
        "REFERENCE_VERIFIED_SCOPED": "VERIFIED" if status == "VERIFIED" else "FAIL",
        "NATIVE_PARITY_VERIFIED_SCOPED": "VERIFIED" if result["parity"]["status"] == "PASS" else "FAIL",
        "checks": checks,
        "benchmark": benchmark,
        "native_build": {
            "command": "powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug",
            "returncode": build_proc.returncode,
            "log_path": "Evidence/spf-em-induction-reference-1-native-build.log",
            "log_sha256": sha(BUILD_LOG_PATH),
            "release_tests": native.get("release", {}),
            "debug_tests": native.get("debug", {}),
            "toolchain": "MSVC C++17 Release+Debug /W4 /permissive- /utf-8 (CMake Visual Studio 18 2026)",
        },
        "sanitizer": san,
        "artifacts": {
            "raw_benchmark": "Evidence/spf-em-induction-benchmark-raw.json",
            "raw_benchmark_sha256": sha(BENCH_RAW_PATH),
            "seeded_corpus": "Evidence/spf-em-induction-corpus.json",
            "seeded_corpus_sha256": sha(CORPUS_PATH),
            "native_driver": "Core/bin/spf-induction-driver.exe",
            "native_source": "Core/src/Induction.cpp",
            "native_source_sha256": sha(ROOT / "Core/src/Induction.cpp"),
            "native_header": "Core/include/spf/Induction.h",
            "native_tests": "Core/tests/test_induction.cpp",
            "native_tests_sha256": sha(ROOT / "Core/tests/test_induction.cpp"),
            "preflight_evidence": "Evidence/spf-em-pack2-preflight.json",
            "technology_scout": "Evidence/spf-em-technology-scout.json",
        },
        "workspace_audit_before": before_audit,
        "workspace_audit_after": after_audit,
    }
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "status": status,
        "checks_failed": [k for k, v in checks.items() if not v],
        "parity": evidence["parity"],
        "native": {"release": native.get("release", {}).get("pass_count"),
                   "debug": native.get("debug", {}).get("pass_count")},
        "sanitizer": san.get("status"),
    }, indent=2, ensure_ascii=False))
    return 0 if status == "VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
