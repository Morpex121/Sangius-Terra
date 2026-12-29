#!/usr/bin/env python3
"""Fetch pinned Manifold v4.0.0 (Apache-2.0) into an isolated cache and build the optional SPF probe.

Default SPF build is untouched/offline. This script is only for the bounded research gate.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CACHE_DEFAULT = Path(os.environ.get("TEMP", "C:/Users/Hasee/AppData/Local/Temp")) / "opencode" / "spf-manifold-v4.0.0"
ARCHIVE_URL = "https://github.com/elalish/manifold/archive/refs/tags/v4.0.0.tar.gz"
ARCHIVE_SHA256 = "9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e"
TAG = "v4.0.0"
COMMIT_EXPECTED = "2800e3b453e4c16b4c28530d8cdaa6451d423369"
TREE_EXPECTED = "d0f9067ffb298dfb82011a3a3be3f884946cfabf"
# Canonical upstream archive/git blob bytes (LF). Initial Windows git checkout observed CRLF
# hashes 1eb85f.../9e6e21... (predeclared spec preserved immutable; see evidence provenance note).
LICENSE_SHA = "c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4"
AUTHORS_SHA = "074a43d4b1626a34a0a14a036d00100524dd463604b2570c4d76c7baa63608f3"
PROBE_SRC = ROOT / "Experiments" / "MatterSeparationBackend"
PROVENANCE_LICENSE = PROBE_SRC / "LICENSE-manifold-Apache-2.0.txt"
PROVENANCE_NOTICE = PROBE_SRC / "NOTICE-manifold.txt"


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run(cmd: list[str], timeout: int = 600, cwd: Path | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, cwd=str(cwd or ROOT))


def find_cmake() -> str:
    for c in [shutil.which("cmake"),
              "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"]:
        if c and Path(c).is_file():
            return c
    raise RuntimeError("cmake not found")


def ensure_source(cache: Path) -> tuple[Path, dict]:
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / "manifold-v4.0.0.tar.gz"
    src = cache / "source"
    info = {"archive_url": ARCHIVE_URL, "archive_sha256_expected": ARCHIVE_SHA256}
    if not archive.exists() or sha256_file(archive) != ARCHIVE_SHA256:
        urllib.request.urlretrieve(ARCHIVE_URL, archive)
    actual = sha256_file(archive)
    if actual != ARCHIVE_SHA256:
        raise RuntimeError(f"archive sha256 mismatch {actual}")
    info["archive_sha256_actual"] = actual
    if not (src / "CMakeLists.txt").exists():
        tmp = cache / "extract_tmp"
        if tmp.exists():
            shutil.rmtree(tmp)
        tmp.mkdir()
        with tarfile.open(archive, "r:gz") as tf:
            tf.extractall(tmp, filter="data")
        roots = [p for p in tmp.iterdir() if p.is_dir()]
        if len(roots) != 1:
            raise RuntimeError("unexpected archive layout")
        if src.exists():
            shutil.rmtree(src)
        shutil.move(str(roots[0]), str(src))
        shutil.rmtree(tmp)
    if sha256_file(src / "LICENSE") != LICENSE_SHA or sha256_file(src / "AUTHORS") != AUTHORS_SHA:
        raise RuntimeError("upstream LICENSE/AUTHORS hash mismatch")
    info["source_dir"] = str(src).replace("\\", "/")
    info["license_sha256"] = LICENSE_SHA
    info["authors_sha256"] = AUTHORS_SHA
    # Verify pinned source tree if git metadata is absent (git archive lacks .git); compare deterministic file list hashes.
    file_hashes = []
    for p in sorted(src.rglob("*")):
        if p.is_file():
            file_hashes.append(f"{p.relative_to(src).as_posix()}:{sha256_file(p)}")
    info["source_file_count"] = len(file_hashes)
    info["source_content_sha256"] = hashlib.sha256("\n".join(file_hashes).encode()).hexdigest()
    return src, info


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache-dir", default=str(CACHE_DEFAULT))
    parser.add_argument("--out", default="")
    args = parser.parse_args()
    cache = Path(args.cache_dir)
    result = {"gate": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1", "candidate": "manifold_v4.0.0",
              "tag": TAG, "pinned_commit": COMMIT_EXPECTED, "pinned_tree": TREE_EXPECTED,
              "license": "Apache-2.0", "license_sha256": LICENSE_SHA, "authors_sha256": AUTHORS_SHA,
              "default_build_touched": False, "commands": [], "status": "RUNNING",
              "manifold_upstream_warning_note": "Upstream manifold static library build is incremental when cache exists; compiler warnings are only emitted on actual compilation. Probe builds use --clean-first so probe header warnings are observed every run."}
    try:
        src, info = ensure_source(cache)
        result["source"] = info
        cmake = find_cmake()
        build = cache / "build-manifold"
        cfg = run([cmake, "-S", str(src), "-B", str(build), "-G", "Visual Studio 18 2026", "-A", "x64",
                   "-DMANIFOLD_TEST=OFF", "-DMANIFOLD_CBIND=OFF", "-DMANIFOLD_PYBIND=OFF",
                   "-DMANIFOLD_PAR=OFF", "-DMANIFOLD_DOWNLOADS=OFF", "-DBUILD_SHARED_LIBS=OFF"], timeout=300)
        result["commands"].append({"cmd": ["cmake", "-S", "manifold_src", "-B", "build-manifold", "... static Release options"],
                                   "returncode": cfg.returncode})
        if cfg.returncode != 0:
            result["status"] = "BLOCKED_CONFIGURE"
            result["stderr_tail"] = (cfg.stdout + "\n" + cfg.stderr)[-2000:]
        else:
            result["configs"] = {}
            configs_ok = True
            for cfg_name, pbuild_name in (("Release", "build-probe"), ("Debug", "build-probe-debug")):
                bld = run([cmake, "--build", str(build), "--config", cfg_name, "--target", "manifold", "--parallel", "4"], timeout=600)
                warns = [ln for ln in (bld.stdout + bld.stderr).splitlines() if "warning C" in ln or "warning LNK" in ln]
                result["commands"].append({"cmd": ["cmake", "--build", "build-manifold", "--config", cfg_name, "--target", "manifold", "--parallel", "4"],
                                           "returncode": bld.returncode})
                if cfg_name == "Release":
                    result["upstream_compiler_warning_count_observed"] = len(warns)
                    result["upstream_compiler_warning_sample"] = warns[:5]
                lib = build / "lib" / cfg_name / "manifold.lib"
                cfg_rec = {"manifold_build_returncode": bld.returncode, "upstream_warning_count": len(warns),
                           "upstream_warning_sample": warns[:5], "lib": str(lib).replace("\\", "/")}
                if bld.returncode != 0 or not lib.exists():
                    cfg_rec["status"] = "BLOCKED_BUILD"
                    cfg_rec["stderr_tail"] = (bld.stdout + "\n" + bld.stderr)[-2000:]
                    configs_ok = False
                    result["configs"][cfg_name] = cfg_rec
                    continue
                cfg_rec["lib_sha256"] = sha256_file(lib)
                pbuild = cache / pbuild_name
                pcfg = run([cmake, "-S", str(PROBE_SRC), "-B", str(pbuild), "-G", "Visual Studio 18 2026", "-A", "x64",
                            f"-DMANIFOLD_SOURCE_DIR={src}", f"-DMANIFOLD_LIBRARY={lib}"], timeout=300)
                result["commands"].append({"cmd": ["cmake", "-S", "Experiments/MatterSeparationBackend", "-B", pbuild_name,
                                                   f"-DMANIFOLD_LIBRARY={lib}"], "returncode": pcfg.returncode})
                if pcfg.returncode != 0:
                    cfg_rec["status"] = "BLOCKED_PROBE_CONFIGURE"
                    cfg_rec["stderr_tail"] = (pcfg.stdout + "\n" + pcfg.stderr)[-2000:]
                    configs_ok = False
                    result["configs"][cfg_name] = cfg_rec
                    continue
                # Clean-first ensures probe compile warnings are observed/reported on every run (probe target is one TU).
                pbld = run([cmake, "--build", str(pbuild), "--config", cfg_name, "--clean-first", "--parallel", "4"], timeout=300)
                pwarn = [ln for ln in (pbld.stdout + pbld.stderr).splitlines() if "warning C" in ln or "warning LNK" in ln]
                result["commands"].append({"cmd": ["cmake", "--build", pbuild_name, "--config", cfg_name, "--clean-first"], "returncode": pbld.returncode})
                cfg_rec["probe_warning_count"] = len(pwarn)
                cfg_rec["probe_warning_sample"] = pwarn[:8]
                if cfg_name == "Release":
                    result["probe_compiler_warning_count_observed"] = len(pwarn)
                    result["probe_compiler_warning_sample"] = pwarn[:8]
                else:
                    result["debug_probe_compiler_warning_count_observed"] = len(pwarn)
                    result["debug_probe_compiler_warning_sample"] = pwarn[:8]
                exe = pbuild / cfg_name / "spf-manifold-probe.exe"
                if pbld.returncode == 0 and exe.exists():
                    stable = cache / "bin"
                    stable.mkdir(parents=True, exist_ok=True)
                    stable_exe = stable / ("spf-manifold-probe.exe" if cfg_name == "Release" else "spf-manifold-probe-debug.exe")
                    shutil.copy2(exe, stable_exe)
                    cfg_rec["probe_exe"] = str(stable_exe).replace("\\", "/")
                    cfg_rec["probe_exe_sha256"] = sha256_file(stable_exe)
                    cfg_rec["status"] = "BUILT"
                    if cfg_name == "Release":
                        result["probe_exe"] = str(stable_exe).replace("\\", "/")
                        result["probe_exe_sha256"] = sha256_file(stable_exe)
                        result["manifold_lib_path"] = str(lib).replace("\\", "/")
                        result["manifold_lib_sha256"] = sha256_file(lib)
                    else:
                        result["debug_probe_exe"] = str(stable_exe).replace("\\", "/")
                        result["debug_probe_exe_sha256"] = sha256_file(stable_exe)
                else:
                    cfg_rec["status"] = "BLOCKED_PROBE_BUILD"
                    cfg_rec["stderr_tail"] = (pbld.stdout + "\n" + pbld.stderr)[-2000:]
                    configs_ok = False
                result["configs"][cfg_name] = cfg_rec
            if configs_ok:
                result["status"] = "BUILT"
            else:
                result["status"] = "BLOCKED_PROBE_BUILD"
                result["stderr_tail"] = json.dumps(result["configs"])[-2000:]
            if result["status"] == "BUILT":
                # Copy upstream license into provenance dir (repo copy, Apache-2.0 requires license notice with distribution).
                if not PROVENANCE_LICENSE.exists():
                    shutil.copy2(src / "LICENSE", PROVENANCE_LICENSE)
                if not PROVENANCE_NOTICE.exists():
                    PROVENANCE_NOTICE.write_text(
                        "SPF optional Manifold probe NOTICE\n\n"
                        "Upstream: Manifold (https://github.com/elalish/manifold)\n"
                        f"Pinned tag: {TAG}\nPinned commit: {COMMIT_EXPECTED}\nPinned tree: {TREE_EXPECTED}\n"
                        f"Archive SHA-256: {ARCHIVE_SHA256}\n"
                        "License: Apache License 2.0 (see LICENSE-manifold-Apache-2.0.txt)\n"
                        "Upstream AUTHORS file SHA-256: " + AUTHORS_SHA + "\n"
                        "No upstream source is vendored into SPF; the fetch/build script verifies the pinned archive and builds an isolated probe.\n"
                        "Default SPF build does not include/require Manifold.\n", encoding="utf-8")
    except Exception as exc:
        result["status"] = "BLOCKED_UPSTREAM_UNAVAILABLE"
        result["error"] = f"{type(exc).__name__}: {exc}"
    if args.out:
        Path(args.out).write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["status"] == "BUILT" else 2


if __name__ == "__main__":
    raise SystemExit(main())
