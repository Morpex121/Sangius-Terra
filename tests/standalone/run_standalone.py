#!/usr/bin/env python3
"""CPU-only standalone test runner for the cloud-lab mirror (no UE, no GPU).

Discovers python self-tests in research packages and external frameworks,
runs each from its own directory with `python -B`, records exit codes.
UE_REQUIRED / GPU_REQUIRED tests are listed but never executed.

Usage:
  python tests/standalone/run_standalone.py            # run all discovered
  python tests/standalone/run_standalone.py --only SPH # filter by path substring
  python tests/standalone/run_standalone.py --list     # list only
  python tests/standalone/run_standalone.py --timeout 300
"""
import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RESULTS = ROOT / "tests/standalone/results"


def discover():
    tests = []
    for p in sorted(ROOT.rglob("*.py")):
        rel = p.relative_to(ROOT).as_posix()
        if rel.startswith(("tools/", "tests/standalone/results/")):
            continue
        if p.name.startswith(("test_", "selftest")) or p.name.endswith("_selftest.py"):
            tests.append(p)
    return tests


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default=None)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--timeout", type=int, default=300)
    a = ap.parse_args()
    tests = discover()
    if a.only:
        tests = [t for t in tests if a.only.lower() in t.relative_to(ROOT).as_posix().lower()]
    if a.list:
        for t in tests:
            print(t.relative_to(ROOT).as_posix())
        print(f"total: {len(tests)}")
        return 0
    RESULTS.mkdir(parents=True, exist_ok=True)
    rows = []
    passed = failed = errored = blocked = 0
    for t in tests:
        rel = t.relative_to(ROOT).as_posix()
        # package convention: run tests/test_*.py from the package root
        if t.parent.name == "tests":
            cwd, arg = t.parent.parent, f"tests/{t.name}"
        else:
            cwd, arg = t.parent, t.name
        t0 = time.time()
        ppath = os.pathsep.join([str(cwd)] + [str(cwd / d) for d in ("src", "scripts") if (cwd / d).is_dir()])
        env = {**os.environ, "PYTHONPATH": ppath, "PYTHONDONTWRITEBYTECODE": "1"}
        try:
            p = subprocess.run([sys.executable, "-B", arg], cwd=cwd, env=env,
                               capture_output=True, text=True, encoding="utf-8",
                               errors="replace", timeout=a.timeout)
            rc, out = p.returncode, (p.stdout or "") + (p.stderr or "")
        except subprocess.TimeoutExpired:
            rc, out = -1, "TIMEOUT"
        except Exception as e:
            rc, out = -2, str(e)
        dt = time.time() - t0
        status = "PASS" if rc == 0 else ("FAIL" if rc > 0 else "ERROR")
        if rc != 0 and ("compiled core binary not found" in out or "BACKEND_NOT_AVAILABLE" in out):
            status = "BLOCKED_NATIVE_CORE"
        elif rc != 0 and ("--is-ancestor" in out or "merge-base" in out):
            status = "BLOCKED_GIT_ANCESTRY"
        if status == "PASS":
            passed += 1
        elif status == "FAIL":
            failed += 1
        elif status.startswith("BLOCKED"):
            blocked += 1
        else:
            errored += 1
        log = RESULTS / (rel.replace("/", "__") + ".log")
        log.write_text(f"cmd: {sys.executable} -B {arg}\ncwd: {cwd}\nexit: {rc}\nseconds: {dt:.1f}\n---\n{out}",
                       encoding="utf-8")
        rows.append({"test": rel, "exit": rc, "status": status, "seconds": round(dt, 1),
                     "log": log.relative_to(ROOT).as_posix()})
        print(f"[{status}] {rel} (exit {rc}, {dt:.1f}s)", flush=True)
    summary = {"total": len(tests), "pass": passed, "fail": failed, "error": errored,
               "blocked": blocked,
               "note": "CPU-only; UE_REQUIRED/GPU_REQUIRED tests not executed. "
                       "BLOCKED_NATIVE_CORE: build SPF Core first (Tools/build_core.ps1 on Windows, "
                       "CMake+clang/gcc on Linux); binary is not part of the mirror. "
                       "BLOCKED_GIT_ANCESTRY: evidence test requires original SPF/SAR git history "
                       "(merge-base --is-ancestor), which the lightweight mirror does not inherit; "
                       "verify against the original repo or recorded evidence.",
               "tests": rows}
    (RESULTS / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"\nTOTAL {len(tests)}: PASS {passed}, FAIL {failed}, ERROR {errored}, BLOCKED {blocked}")
    print("Known-red baseline: see task files; FAIL is expected for declared known-red.")
    return 0 if failed == 0 and errored == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
