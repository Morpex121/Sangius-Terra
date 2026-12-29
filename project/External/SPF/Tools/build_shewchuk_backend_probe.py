#!/usr/bin/env python3
"""Fetch public-domain Shewchuk predicates.c (pinned URL+hash) and build optional orient3d probe."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CACHE_DEFAULT = Path(os.environ.get("TEMP", "C:/Users/Hasee/AppData/Local/Temp")) / "opencode" / "spf-shewchuk-predicates"
SOURCE_URL = "https://www.cs.cmu.edu/afs/cs/project/quake/public/code/predicates.c"
SOURCE_SHA256 = "f8662c3f407d1c1c5dcd4dd49ea8b8ddd801a71827d65734206ddc3741792029"
PROBE_SRC = ROOT / "Experiments" / "MatterSeparationBackend" / "shewchuk_predicate_probe.cpp"


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run(cmd: list[str], timeout: int = 180, cwd: Path | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, cwd=str(cwd or ROOT))


def find_compiler() -> str | None:
    for c in [shutil.which("clang-cl"), "C:/Program Files/LLVM/bin/clang-cl.exe"]:
        if c and Path(c).is_file():
            return c
    return None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache-dir", default=str(CACHE_DEFAULT))
    parser.add_argument("--out", default="")
    args = parser.parse_args()
    cache = Path(args.cache_dir)
    cache.mkdir(parents=True, exist_ok=True)
    result = {"gate": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1", "candidate": "shewchuk_predicates_original_1996",
              "source_url": SOURCE_URL, "source_sha256_expected": SOURCE_SHA256,
              "provenance": "Header: May 18, 1996, placed in public domain by Jonathan Richard Shewchuk, CMU.",
              "default_build_touched": False, "commands": [], "status": "RUNNING"}
    try:
        src = cache / "predicates.c"
        if not src.exists() or sha256_file(src) != SOURCE_SHA256:
            urllib.request.urlretrieve(SOURCE_URL, src)
        actual = sha256_file(src)
        if actual != SOURCE_SHA256:
            raise RuntimeError(f"predicates.c sha mismatch: {actual}")
        result["source_path"] = str(src).replace("\\", "/")
        result["source_sha256_actual"] = actual
        comp = find_compiler()
        if not comp:
            raise RuntimeError("clang-cl not found")
        result["compiler"] = comp
        shim = cache / "shim" / "sys"
        shim.mkdir(parents=True, exist_ok=True)
        (shim / "time.h").write_text("/* empty Windows shim for predicates.c unused time/random-timing helpers */\n", encoding="ascii")
        cflags = ["/nologo", "/c", "/TC", "/O2", "/fp:precise", "/Drandom=rand", "/I", str(cache / "shim")]
        pc = run([comp, *cflags, str(src), f"/Fo:{cache / 'predicates.obj'}"], cwd=cache)
        result["commands"].append({"cmd": [comp, *cflags, "predicates.c", "/Fo:predicates.obj"], "returncode": pc.returncode})
        result["portability_adjustments"] = ["empty sys/time.h shim (unused timing helpers)", "/Drandom=rand (Windows CRT mapping)", "clang-cl /TC /O2 /fp:precise; no fast-math"]
        if pc.returncode != 0:
            result["status"] = "BLOCKED_SOURCE_COMPILE"
            result["stderr_tail"] = (pc.stdout + "\n" + pc.stderr)[-2000:]
        else:
            cxxflags = ["/nologo", "/c", "/EHsc", "/std:c++17", "/O2", "/fp:precise", "/I", str(cache / "shim")]
            pcc = run([comp, *cxxflags, str(PROBE_SRC), f"/Fo:{cache / 'shewchuk_probe.obj'}"], cwd=cache)
            result["commands"].append({"cmd": [comp, *cxxflags, "shewchuk_predicate_probe.cpp"], "returncode": pcc.returncode})
            if pcc.returncode != 0:
                result["status"] = "BLOCKED_PROBE_COMPILE"
                result["stderr_tail"] = (pcc.stdout + "\n" + pcc.stderr)[-2000:]
            else:
                exe = cache / "shewchuk_predicate_probe.exe"
                lk = run([comp, "/nologo", str(cache / "shewchuk_probe.obj"), str(cache / "predicates.obj"), f"/Fe:{exe}"], cwd=cache)
                result["commands"].append({"cmd": [comp, "shewchuk_probe.obj", "predicates.obj", "/Fe:shewchuk_predicate_probe.exe"], "returncode": lk.returncode})
                if lk.returncode == 0 and exe.exists():
                    result["probe_exe"] = str(exe).replace("\\", "/")
                    result["probe_exe_sha256"] = sha256_file(exe)
                    result["status"] = "BUILT"
                else:
                    result["status"] = "BLOCKED_LINK"
                    result["stderr_tail"] = (lk.stdout + "\n" + lk.stderr)[-2000:]
    except Exception as exc:
        result["status"] = "BLOCKED_UPSTREAM_UNAVAILABLE"
        result["error"] = f"{type(exc).__name__}: {exc}"
    if args.out:
        Path(args.out).write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["status"] == "BUILT" else 2


if __name__ == "__main__":
    raise SystemExit(main())
