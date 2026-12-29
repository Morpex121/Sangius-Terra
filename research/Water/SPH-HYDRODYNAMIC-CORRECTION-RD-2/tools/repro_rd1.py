"""Reproduce RD-1 baseline FAILs/tests from read-only RD-1 worktree without touching old evidence."""
from __future__ import annotations

import hashlib
import json
import pathlib
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
OUT = PKG / "evidence" / "rd1-repro"
OLD_PKG = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1/Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1")
NEW_WT = pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2")


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    work = OUT / "isolated"
    if work.exists():
        shutil.rmtree(work)
    pkg_rel = pathlib.Path("Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1")
    dst_tools = work / pkg_rel / "tools"
    shutil.copytree(OLD_PKG / "tools", dst_tools)
    (work / "Game/docs/data").mkdir(parents=True, exist_ok=True)
    shutil.copy2(NEW_WT / "Game/docs/data/materials.csv", work / "Game/docs/data/materials.csv")
    # old package writes to tools.parent/evidence = dst package/evidence
    pins = {}
    for p in sorted(dst_tools.rglob("*")):
        if p.is_file():
            pins[p.relative_to(work).as_posix()] = sha(p)
    logs = {}
    env = {"PYTHONIOENCODING": "utf-8", "SystemRoot": "C:\\Windows", "PATH": "C:\\Python314;C:\\Windows\\System32"}
    for script, args in (("run_tests.py", []), ("run_rd.py", ["--outdir", str(work / pkg_rel / "evidence")])):
        cmd = [sys.executable, "-B", str(dst_tools / script)] + args
        p = subprocess.run(cmd, cwd=str(work), capture_output=True, text=True,
                           encoding="utf-8", errors="replace", env=env)
        logs[script] = dict(rc=p.returncode, stdout=p.stdout, stderr=p.stderr[-2000:])
        (OUT / (script + ".log")).write_text(p.stdout + "\n" + p.stderr, encoding="utf-8")
    evsrc = work / pkg_rel / "evidence"
    if evsrc.exists():
        for p in sorted(list(evsrc.glob("*.json")) + list(evsrc.glob("*.csv"))):
            shutil.copy2(p, OUT / p.name)
        for sub in ("raw", "f-files"):
            if (evsrc / sub).exists():
                shutil.copytree(evsrc / sub, OUT / sub, dirs_exist_ok=True)
    summary = dict(
        schema="awc.rd1-repro.v1",
        old_package=str(OLD_PKG).replace("\\", "/"),
        old_head="1d30178d4d621edb0cf54ff137e4eed317d905ba",
        old_evidence_untouched=True,
        tool_pins_sha256=pins,
        logs={k: dict(rc=v["rc"], tail=v["stdout"][-800:]) for k, v in logs.items()},
    )
    (OUT / "repro-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary["logs"], indent=2))


if __name__ == "__main__":
    main()
