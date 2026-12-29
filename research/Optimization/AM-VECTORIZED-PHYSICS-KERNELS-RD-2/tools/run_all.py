"""One-command offline CPU reproduction for AM-VECTORIZED-PHYSICS-KERNELS-RD-2.

Compiles clang++ C++17 harnesses (forced scalar, O3 autovec, fast-math separate),
runs micro/gravity/loads/e2e/mutations/kernel tests (3 repeats where required),
collects hardware/pins/asm/vectorization reports, preserves pinned SPH known fails,
and runs independent-oracle analysis. No UE/UBT/Monolith/GPU runs.
"""
from __future__ import annotations
import hashlib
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
        "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-parameter",
        "-Wno-unused-but-set-variable", "-Wno-deprecated-declarations"]
FLAGS = {
    "scalar": BASE + ["-O3", "-ffp-contract=off", "-fno-fast-math", "-fno-vectorize", "-fno-slp-vectorize"],
    "o3": BASE + ["-O3", "-ffp-contract=off", "-fno-fast-math"],
    "fast": BASE + ["-O3", "-ffast-math"],
    "o2": BASE + ["-O2", "-ffp-contract=off", "-fno-fast-math"],
}

def run_cmd(cmd, log, capture=False, timeout=180, check=True, env=None):
    log.append(" ".join(shlex.quote(c) for c in cmd))
    t0 = time.time()
    p = subprocess.run(cmd, stdout=subprocess.PIPE if capture else subprocess.DEVNULL,
                       stderr=subprocess.PIPE, timeout=timeout, env=env)
    dt = time.time() - t0
    log.append(f"# exit={p.returncode} elapsed_s={dt:.3f}")
    if check and p.returncode != 0:
        sys.stderr.write(p.stderr.decode("utf-8", "replace"))
        raise SystemExit(f"command failed ({p.returncode}): {cmd}")
    return p

def compile_all(log):
    BIN.mkdir(parents=True, exist_ok=True); ASM.mkdir(parents=True, exist_ok=True)
    jobs = [
        ("vec_base.exe", "vec_bench.cpp", "scalar"),
        ("vec_o3.exe", "vec_bench.cpp", "o3"),
        ("vec_fast.exe", "vec_bench.cpp", "fast"),
        ("gravity_rd2_base.exe", "gravity_rd2.cpp", "scalar"),
        ("gravity_rd2_o3.exe", "gravity_rd2.cpp", "o3"),
        ("loads_rd2_base.exe", "loads_rd2.cpp", "scalar"),
        ("loads_rd2_o3.exe", "loads_rd2.cpp", "o3"),
        ("e2e_base.exe", "e2e_bench.cpp", "scalar"),
        ("e2e_o3.exe", "e2e_bench.cpp", "o3"),
        ("mutations_rd2.exe", "mutations_rd2.cpp", "o2"),
        ("kernel_tests.exe", "kernel_tests.cpp", "o3"),
    ]
    for exe, src, fl in jobs:
        run_cmd([CLANG, *FLAGS[fl], str(TOOLS / src), "-o", str(BIN / exe)], log)
    run_cmd([CLANG, *FLAGS["o2"], "-DMUT_NO_SINK", str(TOOLS / "mutations_rd2.cpp"), "-o", str(BIN / "mutations_rd2_dce.exe")], log)
    # sanitizer build attempt (ASan runtime DLL available in LLVM windows dir)
    asan_exe = BIN / "kernel_tests_asan.exe"
    p = run_cmd([CLANG, *FLAGS["o2"], "-fsanitize=address", "-g", str(TOOLS / "kernel_tests.cpp"), "-o", str(asan_exe)], log, check=False)
    asan_status = {"compiled": p.returncode == 0, "run": "NOT_RUN"}
    if p.returncode == 0:
        env = dict(os.environ)
        env["PATH"] = r"C:\Program Files\LLVM\lib\clang\23\lib\windows;" + env.get("PATH", "")
        pa = run_cmd([str(asan_exe)], log, capture=True, check=False, timeout=60, env=env)
        asan_status["run"] = "PASS" if pa.returncode == 0 else f"FAIL_EXIT_{pa.returncode}"
        asan_status["stdout"] = pa.stdout.decode("utf-8", "replace")[:2000]
        asan_status["stderr_tail"] = pa.stderr.decode("utf-8", "replace")[-1000:]
    (EV / "sanitizer.json").write_text(json.dumps(asan_status, indent=2), encoding="utf-8")
    # vectorization reports (clang -Rpass)
    vr = []
    for src in ("vec_bench.cpp", "gravity_rd2.cpp", "e2e_bench.cpp"):
        cmd = [CLANG, *FLAGS["o3"], "-Rpass=loop-vectorize", "-Rpass-missed=loop-vectorize", "-Rpass-analysis=loop-vectorize",
               str(TOOLS / src), "-c", "-o", str(BIN / (src + ".o"))]
        log.append(" ".join(shlex.quote(c) for c in cmd))
        pp = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180)
        vr.append(f"===== {src} exit={pp.returncode} =====")
        vr.append(pp.stderr.decode("utf-8", "replace")[-12000:])
    (EV / "vectorization_reports.txt").write_text("\n".join(vr) + "\n", encoding="utf-8")

def asm_excerpts(log):
    for name, src, fl, outname in [("vec", "vec_bench.cpp", "o3", "vec_o3_excerpts.txt"),
                                    ("gravity", "gravity_rd2.cpp", "o3", "gravity_o3_excerpts.txt"),
                                    ("e2e", "e2e_bench.cpp", "o3", "e2e_o3_excerpts.txt")]:
        sfile = ASM / f"{name}.s"
        run_cmd([CLANG, *FLAGS[fl], "-S", "-masm=intel", str(TOOLS / src), "-o", str(sfile)], log)
        lines = sfile.read_text(encoding="utf-8", errors="replace").splitlines()
        keys = ("mulsd", "mulss", "mulpd", "mulps", "vfmadd", "vfnmadd", "vfmaddsub", "vpmul", "vdiv", "vsqrt", "vrsqrt",
                "imul", "idiv", "vcvtph", "vcvtps", "addsd", "addss", "addpd", "addps", "vpsrl", "vpadd", "padd", "pmul", "call")
        ex = [f"# {src} assembled with: {' '.join(FLAGS[fl])}"]
        sel = []
        for l in lines:
            if l.endswith(":") and not l.startswith("."):
                sel.append(l)
            elif any(k in l.lower() for k in keys):
                sel.append("    " + l.strip())
        ex.append(f"# instructions_total={len(lines)} selected={len(sel)}")
        ex.extend(sel[:800])
        if len(sel) > 800: ex.append(f"# ... truncated (full selected {len(sel)})")
        (ASM / outname).write_text("\n".join(ex) + "\n", encoding="utf-8")
        sfile.unlink(missing_ok=True)

def run_binaries(log):
    jobs = [
        ("vec_base.exe", "vec_base_raw.json"), ("vec_o3.exe", "vec_o3_raw.json"), ("vec_fast.exe", "vec_fast_raw.json"),
        ("gravity_rd2_base.exe", "gravity_rd2_base_raw.json"), ("gravity_rd2_o3.exe", "gravity_rd2_o3_raw.json"),
        ("loads_rd2_base.exe", "loads_rd2_base_raw.json"), ("loads_rd2_o3.exe", "loads_rd2_o3_raw.json"),
    ]
    for exe, out in jobs:
        log.append(f"# run {exe} -> evidence/{out}")
        p = run_cmd([str(BIN / exe)], log, capture=True, timeout=120)
        (EV / out).write_bytes(p.stdout)
    for b in ("base", "o3"):
        for r in (1, 2, 3):
            out = f"e2e_{b}_r{r}_raw.json"; log.append(f"# run e2e_{b} repeat {r} -> evidence/{out}")
            p = run_cmd([str(BIN / f"e2e_{b}.exe")], log, capture=True, timeout=120)
            (EV / out).write_bytes(p.stdout)
    for r in (1, 2, 3):
        log.append(f"# run mutations repeat {r}")
        p = run_cmd([str(BIN / "mutations_rd2.exe")], log, capture=True, timeout=120)
        (EV / f"mutations_rd2_r{r}_raw.json").write_bytes(p.stdout)
        p2 = run_cmd([str(BIN / "mutations_rd2_dce.exe")], log, capture=True, timeout=60)
        (EV / f"mutations_rd2_dce_r{r}_raw.json").write_bytes(p2.stdout)
    log.append("# run kernel_tests")
    pk = run_cmd([str(BIN / "kernel_tests.exe")], log, capture=True, timeout=60)
    (EV / "kernel_tests.json").write_bytes(pk.stdout)
    log.append("# run known fails")
    run_cmd([sys.executable, str(TOOLS / "run_known_fails.py")], log, timeout=120)
    log.append("# analyze")
    p = run_cmd([sys.executable, str(TOOLS / "analyze_rd2.py")], log, capture=True, timeout=120)
    (EV / "analyze_run.log").write_bytes(p.stdout + p.stderr)

def collect_meta():
    def ps(cmd):
        try:
            return subprocess.check_output(["powershell", "-NoProfile", "-Command", cmd], text=True, encoding="utf-8", errors="replace", timeout=20).strip()
        except Exception as ex:
            return f"unavailable: {ex}"
    try:
        clang_ver = subprocess.check_output([CLANG, "--version"], text=True, encoding="utf-8", errors="replace").strip()
    except Exception:
        clang_ver = "unavailable"
    cpu = ps("(Get-CimInstance Win32_Processor | Select-Object -First 1 | Format-List Name,NumberOfCores,NumberOfLogicalProcessors,MaxClockSpeed,CurrentClockSpeed | Out-String)")
    gpu = ps("(Get-CimInstance Win32_VideoController | Select-Object -ExpandProperty Name | Out-String)")
    mem = ps("(Get-CimInstance Win32_OperatingSystem | Select-Object TotalVisibleMemorySize | Format-List | Out-String)")
    power = ps("(powercfg /getactivescheme | Out-String)")
    temp = ps("(Get-CimInstance -Namespace root/wmi -ClassName MSAcpi_ThermalZoneTemperature -ErrorAction SilentlyContinue | Select-Object CurrentTemperature | Out-String)")
    if not temp or temp.startswith("unavailable"): temp = "NOT_RUN (ACPI thermal zone unavailable or absent)"
    meta = {"clang_version": clang_ver, "python_version": sys.version, "platform": platform.platform(),
            "processor": platform.processor(), "cpu_info": cpu, "gpu_info": gpu, "memory_info": mem,
            "power_scheme": power, "thermal_zone": temp, "flags": FLAGS,
            "timer": "std::chrono::steady_clock + rdtsc cycles; 30 samples (20 e2e), 5 warmup; short batches; no hardware perf counters",
            "thermal_caveat": "ACPI thermal zone often unavailable without admin; first/second half medians recorded per row; short batches",
            "threads": "single-thread main; controlled std::thread rows separate in e2e_bench",
            "gpu_run": "NOT_RUN (no exclusive slot requested)", "ue_ubt_monolith_run": False}
    (EV / "hardware.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")

def collect_pins():
    worktree = PKG.parents[3]
    def git(*args):
        return subprocess.check_output(["git", "-C", str(worktree), *args], text=True, encoding="utf-8", errors="replace").strip()
    head = git("rev-parse", "HEAD")
    rel = str((PKG / "SPEC.md").relative_to(worktree))
    log = git("log", "--format=%H", "--", rel).splitlines()
    freeze = log[-1] if log else None
    pins = {"base_commit": "c00b302de2224acecd61588c2a16800b48f67149", "head_at_run": head, "spec_freeze_commit": freeze,
            "worktree": str(worktree).replace("\\", "/"), "branch": git("rev-parse", "--abbrev-ref", "HEAD")}
    for label, sha in [("rd1_spec_freeze", "501db42b480ed4dea483046dd055874ef0b1bbc0"),
                       ("rd1_content", "45785f315d48b1ad6e4d92d42a21dde5123f807a"),
                       ("rd1_manifest_commit", "797b3ca26e049db64d3ca08ddb2578ebbc70a1f1"),
                       ("rd1_handoff", "c00b302de2224acecd61588c2a16800b48f67149"),
                       ("unified_matter_core", "b9582e2bd83840fd21ba852cd843882cf9cf3415"),
                       ("water_rd1", "1d30178d4d621edb0cf54ff137e4eed317d905ba")]:
        rc = subprocess.call(["git", "-C", str(worktree), "cat-file", "-e", sha + "^{commit}"], stderr=subprocess.DEVNULL)
        exists = rc == 0
        anc = None
        if exists:
            anc = subprocess.call(["git", "-C", str(worktree), "merge-base", "--is-ancestor", sha, "c00b302de2224acecd61588c2a16800b48f67149"]) == 0 if label not in ("unified_matter_core", "water_rd1") else (subprocess.call(["git", "-C", str(worktree), "merge-base", "--is-ancestor", "edf378e7f6949f5e3a51b5ea863ffaf34461367d", sha]) == 0)
        pins[label] = {"sha": sha, "commit_exists": exists, "ancestry_ok": anc}
    # RD1 manifest real blob/hash verification against committed RD1 blobs
    rd1_dir = worktree / "Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1"
    rd1_manifest_path = rd1_dir / "manifest.json"
    rd1_check = {"manifest_present": rd1_manifest_path.exists()}
    if rd1_manifest_path.exists():
        m = json.loads(rd1_manifest_path.read_text(encoding="utf-8"))
        mism = []
        checked = 0
        for relf, info in m["files"].items():
            try:
                data = subprocess.check_output(["git", "-C", str(worktree), "show", f"c00b302de2224acecd61588c2a16800b48f67149:Game/docs/R&D/AM-ARITHMETIC-THROUGHPUT-RD-1/{relf}"])
            except subprocess.CalledProcessError:
                mism.append((relf, "missing_in_git")); continue
            lf = data.replace(b"\r\n", b"\n")
            checked += 1
            if hashlib.sha256(lf).hexdigest() != info["lf_sha256"]:
                mism.append((relf, "lf_sha"))
            if hashlib.sha1(f"blob {len(lf)}\0".encode() + lf).hexdigest() != info["git_blob_sha1"]:
                mism.append((relf, "blob"))
        rd1_check.update({"files_checked": checked, "mismatches": mism, "verified_ok": len(mism) == 0,
                          "rd1_content_sha": m.get("content_commit_at_manifest_generation"), "rd1_status": m.get("status")})
    pins["rd1_manifest_check"] = rd1_check
    try:
        diff = git("diff", "--name-only", "c00b302de2224acecd61588c2a16800b48f67149", "--", "Game/Source", "Game/Config", "Game/Content")
    except subprocess.CalledProcessError:
        diff = ""
    pins["production_config_content_diff_vs_baseline"] = diff.splitlines() if diff else []
    # source blob pins
    src_files = ["Game/Source/Game/Runes/GravityWellActor.cpp", "Game/Source/Game/Runes/RuneFieldSI.h",
                 "Game/Source/Game/Physics/StellarPhysics.cpp", "Game/Source/Game/Physics/PhysicalUnits.h",
                 "Game/Source/Game/Runes/FieldState.h", "Game/Source/Game/Runes/RuneEffects.h",
                 "Game/Source/Game/Runes/RuneMatrix.cpp", "Game/Source/Game/Runes/RuneEffectSolver.cpp",
                 "Game/Source/Game/Runes/RunePhysicsComponent.cpp", "Game/Source/Game/Runes/RunePhysicsTypes.h",
                 "Game/Source/Game/Runes/WaterSphCore.cpp", "Game/Source/Game/Runes/WaterSphCore.h",
                 "Game/Source/Game/Runes/WaterSphNeighbors.h", "Game/docs/data/materials.csv"]
    pins["source_blobs"] = {}
    for f in src_files:
        try: pins["source_blobs"][f] = git("rev-parse", f"c00b302d:{f}")
        except subprocess.CalledProcessError: pins["source_blobs"][f] = None
    try:
        pins["materials_csv_sha256"] = hashlib.sha256((worktree / "Game/docs/data/materials.csv").read_bytes()).hexdigest()
    except Exception:
        pass
    (EV / "pins.json").write_text(json.dumps(pins, indent=2), encoding="utf-8")

def main():
    EV.mkdir(parents=True, exist_ok=True)
    log = []
    print("[1/7] compile"); compile_all(log)
    print("[2/7] asm + vectorization reports"); asm_excerpts(log)
    print("[3/7] metadata + pins"); collect_meta(); collect_pins()
    print("[4/7] run binaries (3 repeats for e2e/mutations)"); run_binaries(log)
    print("[5/7] write build log")
    (EV / "build_commands.txt").write_text("\n".join(log) + "\n", encoding="utf-8")
    print("[6/7] done; run tests: python -m unittest discover -s tests -v")
    print("[7/7] note: generated manifest with tools/make_manifest.py after content commit")

if __name__ == "__main__":
    main()
