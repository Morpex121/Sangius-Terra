#!/usr/bin/env python3
"""Bounded sanitizer verification for B0 remediation (ASan and UBSan-trap separately).

Targets:
- C++ matter separation core + native driver/tests (clang-cl ASan; clang-cl UBSan-trap)
- Optional integrated backend adapter + Manifold v4.0.0 pinned-source build + driver/tests
  (all translation units instrumented together; Manifold is compiled instrumented from pinned temp source,
   not the uninstrumented MSVC static library)

No global installs, no network, no source patches; generated version.h rendered from pinned template.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import shutil
import subprocess
import tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLANG = Path("C:/Program Files/LLVM/bin/clang-cl.exe")
RUNTIME_DLL = Path("C:/Program Files/LLVM/lib/clang/23/lib/windows/clang_rt.asan_dynamic-x86_64.dll")
MANIFOLD_SRC = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/spf-manifold-v4.0.0/source")
MANIFOLD_ARCHIVE = Path("C:/Users/Hasee/AppData/Local/Temp/opencode/spf-manifold-v4.0.0/manifold-v4.0.0.tar.gz")
MANIFOLD_ARCHIVE_SHA = "9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e"
OUT_DEFAULT = ROOT / "Evidence/matter-separation-backend-sanitizers.json"


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run(cmd: list[str], timeout: int = 180, cwd: Path | None = None, input_bytes: bytes | None = None, env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, input=input_bytes, stdin=subprocess.DEVNULL if input_bytes is None else None,
                          capture_output=True, text=True if input_bytes is None else False,
                          encoding="utf-8" if input_bytes is None else None, errors="replace" if input_bytes is None else None,
                          timeout=timeout, cwd=str(cwd or ROOT), env=env)


CUBE_SMOKE = (
    "BEGIN smoke 3 0\nOP 1 0 0 0.3\nNV 8\n"
    "V 0 0 0\nV 1 0 0\nV 1 1 0\nV 0 1 0\nV 0 0 1\nV 1 0 1\nV 1 1 1\nV 0 1 1\nNT 12\n"
    "T 0 3 2\nT 0 2 1\nT 4 5 6\nT 4 6 7\nT 0 1 5\nT 0 5 4\nT 3 7 6\nT 3 6 2\n"
    "T 0 4 7\nT 0 7 3\nT 1 2 6\nT 1 6 5\nEND\n"
)
MALFORMED_PROBES = [
    "", "GARBAGE\n", "BEGIN\n", "BEGIN bad 3 0\nEND\n",
    "BEGIN bad 3 0\nOP 0 0 0 0\nNV 3\nV 0 0 0\nV 1 0 0\nV 2 0 0\nNT 1\nT 0 1 2\nEND\n",
    "BEGIN smoke 3 0\nOP 1 0 0 0.3\nNV 8\nV 0 0 0\nV 1 0 0\nNT 99\nEND\n",
]


def compile_files(clang: str, flags: list[str], files: list[tuple[Path, Path]], includes: list[Path], timeout: int = 180) -> dict:
    results = []
    def one(item):
        src, obj = item
        cmd = [clang, "/nologo", "/MD", "/EHsc", "/std:c++17", "/O1", "/fp:precise", "/W4", "/permissive-", "/utf-8", *flags]
        for inc in includes:
            cmd.append(f"/I{inc}")
        cmd += ["/c", str(src), f"/Fo:{obj}"]
        p = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout)
        return {"source": str(src).replace("\\", "/"), "returncode": p.returncode,
                "warning_count": (p.stdout + p.stderr).count("warning:"),
                "stderr_tail": (p.stdout + p.stderr)[-500:]}
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
        for r in ex.map(one, files):
            results.append(r)
    return {"returncode": 0 if all(r["returncode"] == 0 for r in results) else 1,
            "files_compiled": len(results), "warning_count": sum(r["warning_count"] for r in results),
            "failed": [r for r in results if r["returncode"] != 0][:5]}


def link_and_run(clang: str, flags: list[str], objs: list[Path], exe: Path, extra_libs: list[str], runs: list[dict], env: dict | None = None) -> dict:
    cmd = [clang, "/nologo", "/MD", *flags, *[str(o) for o in objs], *extra_libs, f"/Fe:{exe}"]
    p = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=180)
    out = {"link_command": ["clang-cl", "/MD", *flags, "...objects...", *extra_libs, f"/Fe:{exe.name}"],
           "link_returncode": p.returncode, "link_tail": (p.stdout + p.stderr)[-800:], "runs": []}
    if p.returncode != 0 or not exe.exists():
        return out
    for r in runs:
        rp = subprocess.run([str(exe)], input=r.get("input") if r.get("input") is not None else None,
                            stdin=subprocess.DEVNULL if r.get("input") is None else None,
                            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=180, env=env)
        ok = rp.returncode == 0
        if r.get("expect_text"):
            ok = ok and all(t in (rp.stdout + rp.stderr) for t in r["expect_text"])
        out["runs"].append({"name": r["name"], "returncode": rp.returncode, "passed": bool(ok),
                            "stdout_tail": rp.stdout[-400:], "stderr_tail": rp.stderr[-400:]})
    out["passed"] = bool(out["link_returncode"] == 0 and out["runs"] and all(x["passed"] for x in out["runs"]))
    return out


def sanitize_core(flags: list[str], asan: bool, tmp: Path, env: dict | None) -> dict:
    name = "core_matter_separation_" + ("asan" if asan else "ubsan_trap")
    out = tmp / name
    out.mkdir(parents=True, exist_ok=True)
    srcs = [
        (ROOT / "Core/src/MatterSeparation.cpp", out / "MatterSeparation.obj"),
        (ROOT / "Core/cli/matter_separation_driver.cpp", out / "driver.obj"),
        (ROOT / "Core/tests/test_matter_separation.cpp", out / "test.obj"),
    ]
    comp = compile_files(str(CLANG), flags, srcs, [ROOT / "Core/include"])
    res = {"target": name, "compiler": str(CLANG), "flags": flags, "compile": comp}
    if comp["returncode"] != 0:
        res["status"] = "FAIL"; return res
    core_lib = [out / "MatterSeparation.obj"]
    test_link = link_and_run(str(CLANG), flags, [out / "test.obj", out / "MatterSeparation.obj"], out / "spf_matter_separation_tests_san.exe", [], [
        {"name": "native_tests", "expect_text": ["ALL TESTS PASSED", "SUMMARY passes=72 failures=0"]},
    ], env)
    # Driver cut smoke from backend corpus-compatible simple cube request via text? Core driver uses JSON; use minimal snapshot request.
    # Use driver cut request with a 4-sided prism snapshot from reference semantics.
    cut_req = json.dumps({
        "case_id": "san_driver_smoke", "mode": "cut",
        "snapshot": {"schema_version": "1.0", "body_id": "san_box", "snapshot_id": "san_box_snap", "origin_m": [0, 0, 0],
                     "geometry": {"vertices_m": [[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
                                  "faces": [[0, 3, 2], [0, 2, 1], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4], [3, 7, 6], [3, 6, 2], [0, 4, 7], [0, 7, 3], [1, 2, 6], [1, 6, 5]]},
                     "state": {"homogeneous": {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0, "specific_internal_energy_J_per_kg": 100.0}},
                     "linear_velocity_m_s": [0, 0, 0], "angular_velocity_rad_s": [0, 0, 0], "lineage": []},
        "operation": {"operation_id": "cut1", "plane": {"point_m": [0.3, 0, 0], "normal": [1, 0, 0]}},
        "known_materials": ["Water"],
    }, separators=(",", ":")) + "\n"
    driver_link = link_and_run(str(CLANG), flags, [out / "driver.obj", out / "MatterSeparation.obj"], out / "spf-matter-separation-driver-san.exe", [], [
        {"name": "driver_cut_smoke", "input": cut_req, "expect_text": ["PARTITION"]},
    ], env)
    res["native_tests"] = test_link
    res["driver_smoke"] = driver_link
    res["status"] = "PASS" if (test_link.get("passed") and driver_link.get("passed")) else "FAIL"
    res["scope"] = "Core/src/MatterSeparation.cpp + Core/cli/matter_separation_driver.cpp + Core/tests/test_matter_separation.cpp; not thermal/other core TUs"
    return res


def sanitize_optional(flags: list[str], asan: bool, tmp: Path, env: dict | None) -> dict:
    name = "optional_backend_manifold_" + ("asan" if asan else "ubsan_trap")
    out = tmp / name
    out.mkdir(parents=True, exist_ok=True)
    # Generated version.h from pinned template (4.0.0), no source patch.
    gen = out / "gen" / "manifold"
    gen.mkdir(parents=True, exist_ok=True)
    tpl = (MANIFOLD_SRC / "cmake/version.h.in").read_text(encoding="utf-8")
    ver = (tpl.replace("@MANIFOLD_VERSION_MAJOR@", "4").replace("@MANIFOLD_VERSION_MINOR@", "0")
              .replace("@MANIFOLD_VERSION_PATCH@", "0").replace("@MANIFOLD_VERSION@", "4.0.0")
              .replace("@MANIFOLD_VERSION_SUFFIX@", ""))
    (gen / "version.h").write_text(ver, encoding="utf-8")
    m_srcs = sorted((MANIFOLD_SRC / "src").glob("*.cpp"))
    pairs = [(p, out / (p.stem + ".obj")) for p in m_srcs]
    pairs += [
        (ROOT / "Core/src/MatterSeparationBackend.cpp", out / "backend.obj"),
        (ROOT / "Core/cli/matter_separation_backend_driver.cpp", out / "driver.obj"),
        (ROOT / "Core/tests/test_matter_separation_backend.cpp", out / "test.obj"),
    ]
    includes = [ROOT / "Core/include", out / "gen", MANIFOLD_SRC / "include", MANIFOLD_SRC / "src"]
    # Manifold builds with its own warning level; keep our wrapper at /W4 by compiling separately.
    m_pairs = [(p, out / (p.stem + ".obj")) for p in m_srcs]
    our_pairs = [
        (ROOT / "Core/src/MatterSeparationBackend.cpp", out / "backend.obj"),
        (ROOT / "Core/cli/matter_separation_backend_driver.cpp", out / "driver.obj"),
        (ROOT / "Core/tests/test_matter_separation_backend.cpp", out / "test.obj"),
    ]
    # Compile Manifold with /W3 + /DMANIFOLD_PAR=-1 (same options as pinned isolated static build), all instrumented.
    m_flags = [f for f in flags] + ["/DMANIFOLD_PAR=-1"]
    comp_m = compile_files(str(CLANG), m_flags, m_pairs, includes, timeout=240)
    # compile_files hardcodes /W4; acceptable with recorded warning counts. Recompile ours at /W4 via same helper.
    comp_our = compile_files(str(CLANG), flags + ["/DMANIFOLD_PAR=-1"], our_pairs, includes, timeout=180)
    comp = {"returncode": 0 if comp_m["returncode"] == 0 and comp_our["returncode"] == 0 else 1,
            "manifold_files_compiled": comp_m["files_compiled"], "manifold_warning_count": comp_m["warning_count"],
            "our_files_compiled": comp_our["files_compiled"], "our_warning_count": comp_our["warning_count"],
            "failed": (comp_m["failed"] + comp_our["failed"])[:5]}
    res = {"target": name, "compiler": str(CLANG), "flags": flags, "manifold_source_sha_archive": sha256_file(MANIFOLD_ARCHIVE) if MANIFOLD_ARCHIVE.is_file() else None,
           "manifold_source_dir": str(MANIFOLD_SRC).replace("\\", "/"), "compile": comp,
           "instrumented_scope": "Manifold v4.0.0 24 src/*.cpp compiled from pinned source with same sanitizer flags + adapter + driver + tests; not uninstrumented MSVC manifold.lib"}
    if comp["returncode"] != 0:
        res["status"] = "FAIL"; return res
    m_objs = [out / (p.stem + ".obj") for p in m_srcs]
    test_link = link_and_run(str(CLANG), flags, [out / "test.obj", out / "backend.obj", *m_objs], out / "spf_matter_separation_backend_tests_san.exe",
                             ["psapi.lib"], [{"name": "native_backend_tests", "expect_text": ["ALL TESTS PASSED", "TOTAL pass=25 fail=0"]}], env)
    runs = [
        {"name": "driver_cube_smoke", "input": CUBE_SMOKE, "expect_text": ['"ok":true', "manifold_v4.0.0"]},
    ]
    for idx, probe in enumerate(MALFORMED_PROBES):
        runs.append({"name": f"malformed_probe_{idx}", "input": probe})
    driver_link = link_and_run(str(CLANG), flags, [out / "driver.obj", out / "backend.obj", *m_objs], out / "spf-matter-separation-backend-driver-san.exe",
                               ["psapi.lib"], runs, env)
    res["native_tests"] = test_link
    res["driver_and_malformed_probes"] = driver_link
    res["status"] = "PASS" if (test_link.get("passed") and driver_link.get("passed")) else "FAIL"
    return res


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(OUT_DEFAULT))
    args = parser.parse_args()
    evidence = {"gate": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1", "generated_at_utc": datetime.now(timezone.utc).isoformat(),
                "classification": "SANITIZER_VERIFICATION_BY_INSTRUMENTED_TARGET", "targets": {}, "status": "RUNNING"}
    if not CLANG.is_file():
        evidence["status"] = "NOT_RUN_TOOLCHAIN_UNAVAILABLE"
        Path(args.out).write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
        return 2
    env = os.environ.copy()
    if RUNTIME_DLL.is_file():
        env["PATH"] = str(RUNTIME_DLL.parent) + os.pathsep + env.get("PATH", "")
    tmp = Path(tempfile.mkdtemp(prefix="spf-adoption-san-", dir=str(Path("C:/Users/Hasee/AppData/Local/Temp/opencode"))))
    try:
        asan = ["-fsanitize=address"]
        ubsan = ["-fsanitize=undefined", "-fsanitize-trap=undefined"]
        evidence["toolchain"] = {"compiler": str(CLANG), "asan_runtime_dll": str(RUNTIME_DLL).replace("\\", "/"),
                                 "asan_available": RUNTIME_DLL.is_file(),
                                 "ubsan_mode": "clang-cl -fsanitize=undefined -fsanitize-trap=undefined (trap mode; no standalone UBSan runtime library required)",
                                 "manifold_archive_sha256": sha256_file(MANIFOLD_ARCHIVE) if MANIFOLD_ARCHIVE.is_file() else None}
        for name, func, flags, is_asan in [
            ("core_matter_separation_asan", sanitize_core, asan, True),
            ("core_matter_separation_ubsan_trap", sanitize_core, ubsan, False),
            ("optional_backend_manifold_asan", sanitize_optional, asan, True),
            ("optional_backend_manifold_ubsan_trap", sanitize_optional, ubsan, False),
        ]:
            try:
                evidence["targets"][name] = func(flags, is_asan, tmp, env if is_asan else None)
            except Exception as exc:
                evidence["targets"][name] = {"target": name, "status": "FAIL", "error": f"{type(exc).__name__}: {exc}"}
        # Previous Shewchuk smoke is historical only, not inherited as full backend/core pass.
        evidence["not_inherited"] = {
            "prior_gate_shewchuk_asan_smoke": "PASS isolated orient3d predicates.c probe only; not counted for Manifold/core/wrapper coverage",
            "prior_gate_ubsan": "NOT_RUN; now separately attempted with trap mode for core/optional targets",
        }
        all_pass = all(v.get("status") == "PASS" for v in evidence["targets"].values())
        evidence["status"] = "PASS" if all_pass else "FAIL"
        evidence["coverage_summary"] = {
            "core_matter_separation_cpp_driver_tests": evidence["targets"]["core_matter_separation_asan"]["status"],
            "core_matter_separation_cpp_driver_tests_ubsan_trap": evidence["targets"]["core_matter_separation_ubsan_trap"]["status"],
            "manifold_source_plus_optional_adapter_driver_tests_asan": evidence["targets"]["optional_backend_manifold_asan"]["status"],
            "manifold_source_plus_optional_adapter_driver_tests_ubsan_trap": evidence["targets"]["optional_backend_manifold_ubsan_trap"]["status"],
            "limitations": "Sanitizer targets cover stated TUs and bounded smoke/malformed probes, not exhaustive fuzzing, not thermal/other unrelated core TUs, not UE runtime, not production safety; tests are not coverage %.",
        }
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": evidence["status"], "targets": {k: v.get("status") for k, v in evidence["targets"].items()},
                      "coverage": evidence.get("coverage_summary")}, indent=2))
    return 0 if evidence["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
