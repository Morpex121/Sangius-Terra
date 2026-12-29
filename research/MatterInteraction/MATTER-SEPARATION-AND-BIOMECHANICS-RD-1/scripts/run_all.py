#!/usr/bin/env python3
"""Run the CPU research package in order. Does not run UE/GPU/compilers."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(cmd):
    print("+", " ".join(cmd))
    p = subprocess.run(cmd, cwd=str(ROOT))
    return p.returncode


def main():
    py = sys.executable
    steps = [
        [py, "scripts/static_check_cpp.py"],
        [py, "tests/run_experiments.py"],
        [py, "tests/test_oracles.py"],
        [py, "scripts/summarize_raw.py"],
    ]
    if "--fetch" in sys.argv:
        steps.insert(0, [py, "scripts/fetch_open_source_evidence.py"])
    rc = 0
    for cmd in steps:
        code = run(cmd)
        if code != 0 and "summarize_raw.py" not in cmd[-1]:
            rc = max(rc, code)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
