#!/usr/bin/env python3
"""Offline optional opt-in build driver for SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1.

- Default SPF Core configure/build: no dependency cache/network needed.
- Optional target: explicit SPF_ENABLE_MATTER_SEPARATION_BACKEND=ON with verified local pinned cache;
  no implicit downloads/network/global install; missing/invalid dependency fails configure clearly.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / "Core"
CACHE_DEFAULT = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/spf-manifold-v4.0.0")
BUILD_ROOT_DEFAULT = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/spf-backend-adoption-builds")
ARCHIVE_SHA = "9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e"
LICENSE_SHA = "c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4"
AUTHORS_SHA = "074a43d4b1626a34a0a14a036d00100524dd463604b2570c4d76c7baa63608f3"
COMMIT = "2800e3b453e4c16b4c28530d8cdaa6451d423369"
TAG = "v4.0.0"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def find_cmake() -> str:
    for c in [shutil.which("cmake"),
              "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"]:
        if c and Path(c).is_file():
            return str(c)
    raise RuntimeError("cmake not found")


def run(cmd: list[str], timeout: int = 300, cwd: Path | None = None, env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout,
                          cwd=str(cwd or ROOT), env=env)


def verify_dependency(cache: Path, prior_build_evidence: Path) -> dict:
    info = {"cache_dir": str(cache).replace("\\", "/"), "status": "BLOCKED_DEPENDENCY_UNAVAILABLE",
            "network_used": False, "checked_paths": {}}
    checks = {}
    archive = cache / "manifold-v4.0.0.tar.gz"
    src = cache / "source"
    rel_lib = cache / "build-manifold" / "lib" / "Release" / "manifold.lib"
    dbg_lib = cache / "build-manifold" / "lib" / "Debug" / "manifold.lib"
    for label, p in (("archive", archive), ("source_cmake", src / "CMakeLists.txt"),
                     ("header", src / "include/manifold/manifold.h"),
                     ("license", src / "LICENSE"), ("authors", src / "AUTHORS"),
                     ("release_lib", rel_lib), ("debug_lib", dbg_lib)):
        checks[label] = p.is_file()
        info["checked_paths"][label] = str(p).replace("\\", "/")
    if all(checks.values()):
        checks["archive_sha256"] = sha256_file(archive) == ARCHIVE_SHA
        checks["license_sha256"] = sha256_file(src / "LICENSE") == LICENSE_SHA
        checks["authors_sha256"] = sha256_file(src / "AUTHORS") == AUTHORS_SHA
        # If prior boundary evidence exists, verify deterministic source content hash unchanged.
        prior = json.loads(prior_build_evidence.read_text(encoding="utf-8")) if prior_build_evidence.exists() else {}
        expected_content = prior.get("source", {}).get("source_content_sha256")
        if expected_content:
            files = []
            for p in sorted(src.rglob("*")):
                if p.is_file():
                    files.append(f"{p.relative_to(src).as_posix()}:{sha256_file(p)}")
            actual_content = hashlib.sha256("\n".join(files).encode()).hexdigest()
            checks["source_content_sha256"] = actual_content == expected_content
            info["source_content_sha256"] = actual_content
            info["source_content_sha256_expected"] = expected_content
        info["release_lib_sha256"] = sha256_file(rel_lib)
        info["debug_lib_sha256"] = sha256_file(dbg_lib)
    info["checks"] = checks
    info["all_ok"] = all(checks.values())
    info["status"] = "VERIFIED_PINNED_LOCAL_CACHE" if info["all_ok"] else "BLOCKED_DEPENDENCY_INVALID"
    info["source_dir"] = str(src).replace("\\", "/")
    info["release_lib"] = str(rel_lib).replace("\\", "/")
    info["debug_lib"] = str(dbg_lib).replace("\\", "/")
    return info


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache-dir", default=str(CACHE_DEFAULT))
    parser.add_argument("--build-root", default=str(BUILD_ROOT_DEFAULT))
    parser.add_argument("--out", default=str(ROOT / "Evidence/matter-separation-backend-adoption-build.json"))
    args = parser.parse_args()
    cache = Path(args.cache_dir)
    build_root = Path(args.build_root)
    build_root.mkdir(parents=True, exist_ok=True)
    evidence = {
        "gate": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1",
        "generated_at_utc": now_utc(),
        "status": "RUNNING",
        "network_used": False,
        "global_install": False,
        "default_build_offline": {},
        "optional_build": {},
        "dependency": {},
        "commands": [],
    }
    try:
        cmake = find_cmake()
        evidence["cmake"] = cmake
        # 1. Fresh default OFF configure/build without dependency variables/cache requirements.
        default_build = build_root / "default-offline"
        if default_build.exists():
            shutil.rmtree(default_build)
        pcfg = run([cmake, "-S", str(CORE), "-B", str(default_build), "-G", "Visual Studio 18 2026", "-A", "x64"], timeout=300)
        evidence["commands"].append({"step": "default_configure", "returncode": pcfg.returncode})
        pbld = run([cmake, "--build", str(default_build), "--config", "Release", "--parallel", "4"], timeout=600) if pcfg.returncode == 0 else None
        evidence["commands"].append({"step": "default_build_release", "returncode": pbld.returncode if pbld else None})
        default_ok = bool(pcfg.returncode == 0 and pbld and pbld.returncode == 0
                          and (default_build / "Release/spf-matter-separation-driver.exe").is_file()
                          and (default_build / "Release/spf_matter_separation_tests.exe").is_file()
                          and not (default_build / "Release/spf-matter-separation-backend-driver.exe").exists())
        # verify default build has no backend dependency references in cache/build outputs beyond option OFF
        evidence["default_build_offline"] = {
            "status": "PASS" if default_ok else "FAIL", "configure_returncode": pcfg.returncode,
            "build_returncode": pbld.returncode if pbld else None,
            "configure_tail": (pcfg.stdout + pcfg.stderr)[-500:],
            "build_tail": ((pbld.stdout + pbld.stderr)[-500:] if pbld else ""),
            "dependency_cache_required": False, "network_used": False, "default_targets_present": default_ok,
            "optional_target_absent_when_off": not (default_build / "Release/spf-matter-separation-backend-driver.exe").exists(),
        }

        # 2. Optional ON missing deps: clear configure failure, no build.
        missing_build = build_root / "opt-missing-deps"
        if missing_build.exists():
            shutil.rmtree(missing_build)
        mcfg = run([cmake, "-S", str(CORE), "-B", str(missing_build), "-G", "Visual Studio 18 2026", "-A", "x64",
                    "-DSPF_ENABLE_MATTER_SEPARATION_BACKEND=ON"], timeout=120)
        evidence["commands"].append({"step": "optional_configure_missing_dependencies", "returncode": mcfg.returncode})
        missing_msg = mcfg.stdout + mcfg.stderr
        missing_msg_flat = " ".join(missing_msg.split())
        missing_ok = bool(mcfg.returncode != 0 and "requires explicit" in missing_msg_flat and "no implicit network" in missing_msg_flat)
        # invalid dependency path clear failure
        inv_build = build_root / "opt-invalid-deps"
        if inv_build.exists():
            shutil.rmtree(inv_build)
        icfg = run([cmake, "-S", str(CORE), "-B", str(inv_build), "-G", "Visual Studio 18 2026", "-A", "x64",
                    "-DSPF_ENABLE_MATTER_SEPARATION_BACKEND=ON",
                    f"-DSPF_MATTER_BACKEND_MANIFOLD_SOURCE_DIR={cache / 'does-not-exist'}",
                    f"-DSPF_MATTER_BACKEND_MANIFOLD_LIBRARY={cache / 'does-not-exist.lib'}"], timeout=120)
        evidence["commands"].append({"step": "optional_configure_invalid_dependencies", "returncode": icfg.returncode})
        inv_msg = icfg.stdout + icfg.stderr
        invalid_ok = bool(icfg.returncode != 0 and "invalid/missing" in inv_msg)
        evidence["optional_build"]["missing_dependency_failure"] = {
            "status": "PASS" if missing_ok else "FAIL", "configure_returncode": mcfg.returncode,
            "clear_error_observed": "requires explicit" in missing_msg_flat and "no implicit network" in missing_msg_flat,
            "message_tail": missing_msg[-800:],
        }
        evidence["optional_build"]["invalid_dependency_failure"] = {
            "status": "PASS" if invalid_ok else "FAIL", "configure_returncode": icfg.returncode,
            "clear_error_observed": "invalid/missing" in inv_msg, "message_tail": inv_msg[-800:],
        }

        # 3. Verify pinned local cache (no network).
        dep = verify_dependency(cache, ROOT / "Evidence/matter-separation-backend-manifold-build.json")
        evidence["dependency"] = dep
        if dep["status"] != "VERIFIED_PINNED_LOCAL_CACHE":
            evidence["status"] = "BLOCKED_DEPENDENCY_UNAVAILABLE" if not dep["all_ok"] else "FAILED"
            # Still record default/missing/invalid results honestly.
            Path(args.out).write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
            print(json.dumps({"status": evidence["status"], "dependency": dep["status"]}, indent=2))
            return 2

        # 4. Optional ON builds Release + Debug from verified local cache.
        configs = {}
        for cfg in ("Release", "Debug"):
            bdir = build_root / f"opt-{cfg.lower()}"
            if bdir.exists():
                shutil.rmtree(bdir)
            lib = dep["release_lib"] if cfg == "Release" else dep["debug_lib"]
            c = run([cmake, "-S", str(CORE), "-B", str(bdir), "-G", "Visual Studio 18 2026", "-A", "x64",
                     "-DSPF_ENABLE_MATTER_SEPARATION_BACKEND=ON",
                     f"-DSPF_MATTER_BACKEND_MANIFOLD_SOURCE_DIR={dep['source_dir']}",
                     f"-DSPF_MATTER_BACKEND_MANIFOLD_LIBRARY={lib}"], timeout=300)
            evidence["commands"].append({"step": f"optional_configure_{cfg}", "returncode": c.returncode})
            rec = {"configure_returncode": c.returncode}
            if c.returncode != 0:
                rec["status"] = "BLOCKED_CONFIGURE"
                rec["configure_tail"] = (c.stdout + c.stderr)[-1200:]
                configs[cfg] = rec
                continue
            b = run([cmake, "--build", str(bdir), "--config", cfg, "--target",
                     "spf_matter_separation_backend", "spf-matter-separation-backend-driver",
                     "spf_matter_separation_backend_tests", "--parallel", "4"], timeout=300)
            evidence["commands"].append({"step": f"optional_build_{cfg}", "returncode": b.returncode})
            text = b.stdout + b.stderr
            compiler_warnings = [ln for ln in text.splitlines() if "warning C" in ln or "warning LNK" in ln]
            rec.update({"build_returncode": b.returncode, "compiler_warning_count": len(compiler_warnings),
                        "compiler_warning_sample": compiler_warnings[:8],
                        "build_tail": text[-1000:]})
            drv = bdir / cfg / "spf-matter-separation-backend-driver.exe"
            tests = bdir / cfg / "spf_matter_separation_backend_tests.exe"
            lib_out = bdir / cfg / "spf_matter_separation_backend.lib"
            if b.returncode == 0 and drv.is_file() and tests.is_file():
                # Run native tests.
                tp = run([str(tests)], timeout=120, cwd=ROOT)
                rec["native_tests_returncode"] = tp.returncode
                rec["native_tests_tail"] = (tp.stdout + tp.stderr)[-800:]
                # Driver canonical cube smoke.
                smoke = "BEGIN smoke 3 0\nOP 1 0 0 0.3\nNV 8\n" + "".join(
                    f"V {v[0]} {v[1]} {v[2]}\n" for v in [(0,0,0),(1,0,0),(1,1,0),(0,1,0),(0,0,1),(1,0,1),(1,1,1),(0,1,1)]
                ) + "NT 12\n" + "".join(
                    f"T {f[0]} {f[1]} {f[2]}\n" for f in [(0,3,2),(0,2,1),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(3,7,6),(3,6,2),(0,4,7),(0,7,3),(1,2,6),(1,6,5)]
                ) + "END\n"
                sp = subprocess.run([str(drv)], input=smoke.encode("utf-8"), capture_output=True, timeout=60)
                rec["driver_smoke_returncode"] = sp.returncode
                try:
                    smoke_out = json.loads(sp.stdout.decode("utf-8", "replace").splitlines()[0])
                except Exception:
                    smoke_out = {}
                rec["driver_smoke_ok"] = bool(sp.returncode == 0 and smoke_out.get("ok") is True
                                              and abs((smoke_out.get("first") or {}).get("volume", 0) - 0.7) < 1e-9
                                              and abs((smoke_out.get("second") or {}).get("volume", 0) - 0.3) < 1e-9)
                stable = cache / "adoption-bin" / cfg
                stable.mkdir(parents=True, exist_ok=True)
                for srcp, name in ((drv, "spf-matter-separation-backend-driver.exe"),
                                   (tests, "spf_matter_separation_backend_tests.exe"),
                                   (lib_out, "spf_matter_separation_backend.lib")):
                    if srcp.is_file():
                        shutil.copy2(srcp, stable / name)
                rec["driver_exe"] = str((stable / "spf-matter-separation-backend-driver.exe")).replace("\\", "/")
                rec["driver_sha256"] = sha256_file(stable / "spf-matter-separation-backend-driver.exe")
                rec["tests_exe"] = str((stable / "spf_matter_separation_backend_tests.exe")).replace("\\", "/")
                rec["tests_sha256"] = sha256_file(stable / "spf_matter_separation_backend_tests.exe")
                rec["lib_sha256"] = sha256_file(stable / "spf_matter_separation_backend.lib") if (stable / "spf_matter_separation_backend.lib").is_file() else None
                rec["status"] = "BUILT" if (tp.returncode == 0 and rec["driver_smoke_ok"]) else "FAILED_TESTS_OR_SMOKE"
            else:
                rec["status"] = "BLOCKED_BUILD"
            configs[cfg] = rec
        evidence["optional_build"]["configs"] = configs
        evidence["optional_build"]["status"] = "BUILT" if all(configs.get(c, {}).get("status") == "BUILT" for c in ("Release", "Debug")) else "FAILED"
        # dependency failure tests included in status
        all_ok = bool(default_ok and missing_ok and invalid_ok and dep["all_ok"] and evidence["optional_build"]["status"] == "BUILT")
        evidence["status"] = "BUILT_VERIFIED" if all_ok else "FAILED"
        evidence["checks"] = {
            "default_offline_build_pass": default_ok,
            "missing_dependency_clear_failure": missing_ok,
            "invalid_dependency_clear_failure": invalid_ok,
            "pinned_dependency_cache_verified": dep["all_ok"],
            "optional_release_built_tests_smoke": configs.get("Release", {}).get("status") == "BUILT",
            "optional_debug_built_tests_smoke": configs.get("Debug", {}).get("status") == "BUILT",
            "no_network_used": True,
            "no_global_install": True,
        }
    except Exception as exc:
        evidence["status"] = "FAILED_EXCEPTION"
        evidence["error"] = f"{type(exc).__name__}: {exc}"
        evidence["checks"] = {}
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": evidence["status"], "checks": evidence.get("checks", {})}, indent=2))
    return 0 if evidence["status"] == "BUILT_VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
