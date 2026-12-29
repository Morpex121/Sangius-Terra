"""Reproduce CHARACTER-PHYSICS-RD-1 offline checks and verify the frozen manifest.

Usage:
  python -B scripts/run_all.py                # reproduce into raw/*.reproduced.*, tests, verify manifest
  python -B scripts/run_all.py --freeze       # regenerate raw/results.json + raw/unittest.log (changes manifest)
  python -B scripts/run_all.py --verify-only  # verify manifest only
Exit codes: 0 all pass; 2 criterion/test/manifest failure; 1 internal/command error.
Writes raw/run_all.log (excluded from manifest).
"""

from __future__ import annotations

import argparse
import json
import platform
import subprocess
import sys
import time
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent


def run_cmd(cmd: list[str], log_lines: list[str], cwd: Path) -> int:
    t0 = time.perf_counter()
    p = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True)
    dt = time.perf_counter() - t0
    log_lines.append(f"$ {' '.join(cmd)}  (cwd={cwd}, exit={p.returncode}, {dt:.3f}s)")
    if p.stdout:
        log_lines.append(p.stdout.rstrip())
    if p.stderr:
        log_lines.append(p.stderr.rstrip())
    print(f"run_all: {' '.join(cmd)} -> exit {p.returncode} ({dt:.2f}s)")
    return p.returncode


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--freeze", action="store_true")
    ap.add_argument("--verify-only", action="store_true")
    args = ap.parse_args()
    log: list[str] = [f"CHARACTER-PHYSICS-RD-1 run_all {time.strftime('%Y-%m-%dT%H:%M:%S')}",
                      f"python={sys.version.split()[0]} platform={platform.platform()}",
                      f"executable={sys.executable}"]
    rc = 0
    if not args.verify_only:
        if args.freeze:
            results_out = PKG / "raw" / "results.json"
            unittest_log = PKG / "raw" / "unittest.log"
        else:
            results_out = PKG / "raw" / "results.reproduced.json"
            unittest_log = PKG / "raw" / "unittest.reproduced.log"
        rc1 = run_cmd([sys.executable, "-B", str(PKG / "tools" / "run_experiments.py"),
                       "--out", str(results_out)], log, PKG)
        rc2 = run_cmd([sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-v"], log, PKG)
        # unittest writes to stderr; save its log separately
        p = subprocess.run([sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-v"],
                           cwd=str(PKG), capture_output=True, text=True)
        unittest_log.write_text(p.stdout + p.stderr, encoding="utf-8")
        for line in log:
            if line.startswith(f"$ "):
                pass
        rc = max(rc1, rc2)
    rc3 = run_cmd([sys.executable, "-B", str(PKG / "tools" / "verify_manifest.py")], log, PKG)
    if not args.verify_only:
        rc = max(rc, rc3)
    else:
        rc = rc3
    (PKG / "raw" / "run_all.log").write_text("\n".join(log) + "\n", encoding="utf-8")
    print("RUN_ALL:", "PASS" if rc == 0 else "FAIL", f"(exit {rc})")
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
