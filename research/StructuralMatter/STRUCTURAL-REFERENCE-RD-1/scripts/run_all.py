"""Orchestrate all reproducible steps for STRUCTURAL-REFERENCE-RD-1 (CPU only, no UE)."""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(cmd):
    p = subprocess.run(cmd, cwd=str(ROOT), capture_output=True, text=True)
    return {"cmd": cmd, "returncode": p.returncode, "stdout": p.stdout, "stderr": p.stderr}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--content-sha", default=None)
    args = ap.parse_args()
    py = sys.executable
    steps = [
        [py, "tools/run_experiments.py"],
        [py, "tests/test_oracles.py"],
        [py, "tests/run_mutations.py"],
        [py, "tools/make_acceptance.py"],
    ]
    logs = []
    ok = True
    for cmd in steps:
        r = run(cmd)
        logs.append(r)
        print("RUN", " ".join(cmd), "->", r["returncode"])
        if r["stdout"]:
            print(r["stdout"].rstrip())
        if r["stderr"]:
            print(r["stderr"].rstrip(), file=sys.stderr)
        ok = ok and r["returncode"] == 0
    # write the log BEFORE manifest generation so the log itself is part of the frozen manifest
    (ROOT / "results" / "run_all.log").write_text(
        "\n\n".join(
            f"$ {' '.join(x['cmd'])}\nrc={x['returncode']}\n{x['stdout']}{x['stderr']}" for x in logs
        ) + "\nmanifest and independent verification run next (not inside this log to avoid self-reference).\n",
        encoding="utf-8", newline="\n",
    )
    gen_cmd = [py, "tools/gen_manifest.py"]
    if args.content_sha:
        gen_cmd += ["--content-sha", args.content_sha]
    r = run(gen_cmd)
    print("RUN", " ".join(gen_cmd), "->", r["returncode"])
    ok = ok and r["returncode"] == 0
    ver = run([py, "tools/verify_manifest.py"])
    print("RUN verify_manifest ->", ver["returncode"])
    print(ver["stdout"].rstrip())
    ok = ok and ver["returncode"] == 0
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
