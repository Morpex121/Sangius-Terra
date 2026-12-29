"""One-command offline CPU reproduction for AM-ARITHMETIC-THROUGHPUT-RD-1.

Compiles C++17 harnesses with clang++, runs raw benchmarks/oracles/mutations,
preserves pinned SPH known FAILs, analyzes evidence and writes CSV/JSON artifacts.
No UE/UBT/Monolith/GPU runs. Exit code 0 iff build+run+analyze succeed.
"""
from __future__ import annotations
import json
import os
import pathlib
import platform
import shlex
import shutil
import subprocess
import sys
import time

PKG = pathlib.Path(__file__).resolve().parent.parent
TOOLS = PKG / "tools"
BIN = TOOLS / "bin"
EV = PKG / "evidence"
ASM = EV / "asm"
CLANG = shutil.which("clang++") or r"C:\Program Files\LLVM\bin\clang++.exe"

BASE = ["-std=c++17", "-march=native", "-mfma", "-mf16c", "-Wall", "-Wextra",
        "-Wno-unused-function", "-Wno-unused-variable"]
FLAGS = {
    "base": BASE + ["-O2", "-ffp-contract=off", "-fno-fast-math", "-fno-vectorize", "-fno-slp-vectorize"],
    "vec": BASE + ["-O3", "-ffp-contract=off", "-fno-fast-math"],
    "fast": BASE + ["-O3", "-ffast-math"],
}

def run_cmd(cmd, log_lines, capture=False):
    log_lines.append(" ".join(shlex.quote(c) for c in cmd))
    t0 = time.time()
    p = subprocess.run(cmd, stdout=subprocess.PIPE if capture else None, stderr=subprocess.PIPE)
    dt = time.time() - t0
    log_lines.append(f"# exit={p.returncode} elapsed_s={dt:.3f}")
    if p.returncode != 0:
        err = p.stderr.decode("utf-8", "replace") if p.stderr else ""
        print(err)
        raise SystemExit(f"command failed ({p.returncode}): {cmd[0]}")
    return p

def compile_all(log):
    BIN.mkdir(parents=True, exist_ok=True)
    ASM.mkdir(parents=True, exist_ok=True)
    jobs = [
        ("arith_base.exe", "arithmetic_bench.cpp", "base"),
        ("arith_vec.exe", "arithmetic_bench.cpp", "vec"),
        ("arith_fast.exe", "arithmetic_bench.cpp", "fast"),
        ("gravity_base.exe", "gravity_bench.cpp", "base"),
        ("gravity_vec.exe", "gravity_bench.cpp", "vec"),
        ("solver_base.exe", "solver_bench.cpp", "base"),
        ("mutations.exe", "mutations.cpp", "base"),
    ]
    for exe, src, fl in jobs:
        run_cmd([CLANG, *FLAGS[fl], str(TOOLS / src), "-o", str(BIN / exe)], log)
    run_cmd([CLANG, *FLAGS["base"], "-DMUT_NO_SINK", str(TOOLS / "mutations.cpp"), "-o", str(BIN / "mutations_dce.exe")], log)

def run_all_binaries(log):
    runs = [("arith_base.exe", "arith_base_raw.json"), ("arith_vec.exe", "arith_vec_raw.json"),
            ("arith_fast.exe", "arith_fast_raw.json"), ("gravity_base.exe", "gravity_base_raw.json"),
            ("gravity_vec.exe", "gravity_vec_raw.json"), ("solver_base.exe", "solver_base_raw.json"),
            ("mutations.exe", "mutations_raw.json"), ("mutations_dce.exe", "mutations_dce_raw.json")]
    for exe, out in runs:
        log.append(f"# run {exe} -> evidence/{out}")
        t0 = time.time()
        p = subprocess.run([str(BIN / exe)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        dt = time.time() - t0
        log.append(f"# exit={p.returncode} elapsed_s={dt:.3f} bytes={len(p.stdout)}")
        if p.returncode != 0:
            print(p.stderr.decode("utf-8", "replace"))
            raise SystemExit(f"run failed: {exe}")
        (EV / out).write_bytes(p.stdout)

def asm_excerpts(log):
    for name, src, fl, outname in [
        ("arith", "arithmetic_bench.cpp", "vec", "arithmetic_vec_excerpts.txt"),
        ("gravity", "gravity_bench.cpp", "vec", "gravity_vec_excerpts.txt"),
        ("solver", "solver_bench.cpp", "base", "solver_base_excerpts.txt")]:
        sfile = ASM / f"{name}.s"
        cmd = [CLANG, *FLAGS[fl], "-S", "-masm=intel", str(TOOLS / src), "-o", str(sfile)]
        run_cmd(cmd, log)
        lines = sfile.read_text(encoding="utf-8", errors="replace").splitlines()
        interesting = []
        keys = ("mulsd", "mulss", "mulpd", "mulps", "mulsd", "vfmadd", "vfnmadd", "vpmul", "vdiv", "vsqrt",
                "vrsqrt", "imul", "idiv", "vcvtph", "vcvtps", "addsd", "addss", "addpd", "addps", "call",
                "rep movs", "vpsrl", "vpadd", "padd", "pmul")
        labels = [l for l in lines if l.endswith(":") and not l.startswith(".")]
        for l in lines:
            if l.endswith(":") and not l.startswith("."):
                interesting.append(l)
            elif any(k in l.lower() for k in keys):
                interesting.append("    " + l.strip())
        ex = [f"# {src} assembled with: {' '.join(FLAGS[fl])}", f"# symbols={len(labels)} instructions_total={len(lines)} excerpt_selected={len(interesting)}"]
        if len(interesting) > 600:
            ex.extend(interesting[:600])
            ex.append(f"# ... truncated after 600 selected lines (full total {len(interesting)})")
        else:
            ex.extend(interesting)
        (ASM / outname).write_text("\n".join(ex) + "\n", encoding="utf-8")
        sfile.unlink(missing_ok=True)

def collect_meta():
    clang_ver = subprocess.check_output([CLANG, "--version"], text=True, encoding="utf-8", errors="replace").strip()
    cpu = ""
    try:
        cpu = subprocess.check_output(["powershell", "-NoProfile", "-Command",
            "(Get-CimInstance Win32_Processor | Select-Object -First 1 | Format-List Name,NumberOfCores,NumberOfLogicalProcessors,MaxClockSpeed | Out-String)"],
            text=True, encoding="utf-8", errors="replace").strip()
    except Exception as ex:
        cpu = f"unavailable: {ex}"
    gpu = ""
    try:
        gpu = subprocess.check_output(["powershell", "-NoProfile", "-Command",
            "(Get-CimInstance Win32_VideoController | Select-Object -ExpandProperty Name | Out-String)"],
            text=True, encoding="utf-8", errors="replace").strip()
    except Exception as ex:
        gpu = f"unavailable: {ex}"
    mem = ""
    try:
        mem = subprocess.check_output(["powershell", "-NoProfile", "-Command",
            "(Get-CimInstance Win32_OperatingSystem | Select-Object TotalVisibleMemorySize | Format-List | Out-String)"],
            text=True, encoding="utf-8", errors="replace").strip()
    except Exception:
        pass
    meta = {
        "clang_version": clang_ver,
        "python_version": sys.version,
        "platform": platform.platform(),
        "processor": platform.processor(),
        "cpu_info": cpu,
        "gpu_info": gpu,
        "memory_info": mem,
        "flags": FLAGS,
        "samples": 30, "warmup": 3,
        "timer": "std::chrono::steady_clock + rdtsc cycles; short batches; no hardware perf counters/thermal sensor",
        "thermal_caveat": "Short benchmark batches (<~1s per row); no confirmed throttling telemetry; TSC cycles/op recorded for cross-check.",
        "gpu_run": "NOT_RUN (no exclusive slot requested)",
        "ue_ubt_monolith_run": False,
    }
    (EV / "hardware.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")

def collect_pins():
    def git(*args):
        return subprocess.check_output(["git", "-C", str(PKG.parents[3]), *args], text=True, encoding="utf-8", errors="replace").strip()
    head_at_run = git("rev-parse", "HEAD")
    # find freeze commit
    rel = str((PKG / "SPEC.md").relative_to(PKG.parents[3]))
    log = git("log", "--format=%H", "--", rel).splitlines()
    freeze = log[-1] if log else None
    pins = {"base_commit": "edf378e7f6949f5e3a51b5ea863ffaf34461367d", "head_at_run": head_at_run,
            "spec_freeze_commit": freeze,
            "worktree": str(PKG.parents[3]).replace("\\", "/"), "branch": git("rev-parse", "--abbrev-ref", "HEAD")}
    for label, sha in [("spf_am_unified_handoff", "b9582e2bd83840fd21ba852cd843882cf9cf3415"),
                       ("sph_adaptive_world_water", "1d30178d4d621edb0cf54ff137e4eed317d905ba"),
                       ("am_adaptive_precision", "9fcdf7ca79c18d6fd2c2a53ea40949c949285d05")]:
        rc = subprocess.call(["git", "-C", str(PKG.parents[3]), "cat-file", "-e", sha + "^{commit}"], stderr=subprocess.DEVNULL)
        exists = rc == 0
        anc = None
        if exists:
            anc = subprocess.call(["git", "-C", str(PKG.parents[3]), "merge-base", "--is-ancestor", "edf378e7f6949f5e3a51b5ea863ffaf34461367d", sha]) == 0
        pins[label] = {"sha": sha, "commit_exists": exists, "baseline_is_ancestor": anc}
    source_files = [
        "Game/Source/Game/Runes/GravityWellActor.h", "Game/Source/Game/Runes/GravityWellActor.cpp",
        "Game/Source/Game/Runes/RuneFieldSI.h", "Game/Source/Game/Runes/RuneFieldChaos.h",
        "Game/Source/Game/Runes/RuneFieldChaos.cpp", "Game/Source/Game/Runes/RunePhysicsComponent.cpp",
        "Game/Source/Game/Runes/RunePhysicsWorldSubsystem.cpp", "Game/Source/Game/Physics/StellarPhysics.h",
        "Game/Source/Game/Physics/StellarPhysics.cpp", "Game/Source/Game/Physics/PhysicalUnits.h",
        "Game/Source/Game/Runes/FieldState.h", "Game/Source/Game/Runes/RuneEffects.h",
        "Game/Source/Game/Runes/RuneMatrix.cpp", "Game/Source/Game/Runes/RuneEffectSolver.cpp",
        "Game/Source/Game/Runes/WaterSphCore.h", "Game/Source/Game/Runes/WaterSphCore.cpp",
        "Game/Source/Game/Runes/WaterSphNeighbors.h", "Game/docs/data/materials.csv",
        "Game/Source/Game/Levels/FieldMatrixTests.cpp", "Game/Source/Game/Materials/FractureGC.h",
    ]
    sp = {}
    for f in source_files:
        try:
            sp[f] = git("rev-parse", f"edf378e7:{f}")
        except subprocess.CalledProcessError:
            sp[f] = None
    pins["baseline_source_blobs"] = sp
    try:
        import hashlib
        p = PKG.parents[3] / "Game/docs/data/materials.csv"
        if p.exists():
            pins["materials_csv_sha256"] = hashlib.sha256(p.read_bytes()).hexdigest()
    except Exception:
        pass
    # unchanged production/config/content check relative to baseline
    try:
        diff = git("diff", "--name-only", "edf378e7f6949f5e3a51b5ea863ffaf34461367d", "--", "Game/Source", "Game/Config", "Game/Content")
    except subprocess.CalledProcessError:
        diff = ""
    pins["production_config_content_diff_vs_baseline"] = diff.splitlines() if diff else []
    (EV / "pins.json").write_text(json.dumps(pins, indent=2), encoding="utf-8")

def main():
    EV.mkdir(parents=True, exist_ok=True)
    log = []
    print("[1/6] compile")
    compile_all(log)
    print("[2/6] run binaries")
    run_all_binaries(log)
    print("[3/6] assembly excerpts")
    asm_excerpts(log)
    print("[4/6] metadata/pins")
    collect_meta()
    collect_pins()
    print("[5/6] pinned SPH known fails")
    run_cmd([sys.executable, str(TOOLS / "run_known_fails.py")], log)
    log.append("# analyze")
    run_cmd([sys.executable, str(TOOLS / "analyze.py")], log, capture=False)
    (EV / "build_commands.txt").write_text("\n".join(log) + "\n", encoding="utf-8")
    print("[6/6] done; run tests with: python -m unittest discover -s tests -v")

if __name__ == "__main__":
    main()
