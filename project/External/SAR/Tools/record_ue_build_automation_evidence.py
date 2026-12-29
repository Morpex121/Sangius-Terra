#!/usr/bin/env python3
"""Record real UE build + NullRHI automation evidence from actual logs/files."""
from __future__ import annotations

import hashlib
import json
import re
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EVID = ROOT / "Evidence"
LOGS = EVID / "logs"
UE = Path(r"C:\Program Files\Epic Games\UE_5.8")
NOW = datetime.now(timezone.utc).isoformat()


def sha256(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def rel(p: Path) -> str:
    return str(p.relative_to(ROOT)).replace("\\", "/")


def file_info(p: Path):
    return {"path": rel(p), "sha256": sha256(p), "size_bytes": p.stat().st_size} if p.exists() else None


def main() -> int:
    # Engine version
    version = json.loads((UE / "Engine/Build/Build.version").read_text(encoding="utf-8"))

    # Build logs in chronological order
    build_logs = sorted(LOGS.glob("ue-build-*.log"))
    attempts = []
    # Preserve historical prior-gate conflict attempt from git history if available.
    try:
        prev = subprocess.check_output(["git", "-C", str(ROOT), "show", "d3dfb268:Evidence/ue-build-attempts.json"],
                                       stderr=subprocess.DEVNULL, text=True)
        pd = json.loads(prev)
        for a in pd.get("attempts", []):
            if a.get("attempt") == 1 and a.get("script_exit_code") == 11:
                a = dict(a)
                a["note"] = "Historical prior-gate conflict attempt preserved from commit d3dfb268 (original Game UnrealEditor PID 3588/LiveCodingConsole 5948 active; no processes stopped)."
                attempts.append(a)
    except Exception:
        pass
    succeeded_log = None
    for idx, lg in enumerate(build_logs):
        text = lg.read_text(encoding="utf-8", errors="replace")
        success = "Result: Succeeded" in text
        err_lines = [ln.strip() for ln in text.splitlines() if ("error C" in ln or "error LNK" in ln or "fatal error" in ln)][:12]
        result_lines = [ln.strip() for ln in text.splitlines() if ln.strip().startswith("Result:") or "Total execution time" in ln][:4]
        attempts.append({
            "attempt": idx + 1 + sum(1 for a in attempts if a.get("script_exit_code")),
            "timestamp_utc_derived_from_log": lg.stem.replace("ue-build-", ""),
            "command": "powershell -ExecutionPolicy Bypass -File Tools\\build_ue_shadow.ps1",
            "log": rel(lg),
            "log_sha256": sha256(lg),
            "succeeded": success,
            "error_lines": err_lines,
            "result_lines": result_lines,
            "repair_within_sar_scope": (
                "fixed CoreRoot relative depth in SangiusAdaptiveRuntime.Build.cs (../../../../../Core); include path error C1083" if "C1083" in "\n".join(err_lines)
                else ("added SpfScenario.cpp to SarCoreUnityAdapter.cpp for RunScenarioSpf link symbol; different cause than first failure" if "RunScenarioSpf" in "\n".join(err_lines)
                      else "")
            ),
        })
        if success:
            succeeded_log = lg

    # Sources compiled via adapter and plugin sources
    core_sources = ["Core/src/AdaptiveController.cpp", "Core/src/Actuators.cpp", "Core/src/LegacyGovernor.cpp",
                    "Core/src/Profiles.cpp", "Core/src/SpfContract.cpp", "Core/src/SpfScenario.cpp",
                    "Core/src/TraceRunner.cpp", "Core/src/WorkScheduler.cpp"]
    core_headers = ["Core/include/sar/AdaptiveController.h", "Core/include/sar/Actuators.h",
                    "Core/include/sar/LegacyGovernor.h", "Core/include/sar/Profiles.h",
                    "Core/include/sar/SpfContract.h", "Core/include/sar/SpfScenario.h",
                    "Core/include/sar/TraceRunner.h", "Core/include/sar/WorkScheduler.h",
                    "Core/include/sar/Types.h", "Core/include/sar/Json.h"]
    plugin_files = sorted(str(p.relative_to(ROOT)).replace("\\", "/") for p in (ROOT / "Unreal/Plugins/SangiusAdaptiveRuntime/Source").rglob("*") if p.is_file())
    binaries = []
    for pattern in ["Unreal/Binaries/Win64/*SangiusAdaptiveRuntimeTest*.dll",
                    "Unreal/Plugins/SangiusAdaptiveRuntime/Binaries/Win64/*SangiusAdaptiveRuntime*.dll"]:
        for p in sorted(ROOT.glob(pattern)):
            binaries.append({"path": rel(p), "sha256": sha256(p), "size_bytes": p.stat().st_size})

    build_ev = {
        "schema_version": "1.0", "kind": "UE_BUILD_ATTEMPTS_AND_RESULT", "generated_at_utc": NOW,
        "gate": "SAR-UE-SHADOW-1-CONTINUATION",
        "engine": {"version": f"{version['MajorVersion']}.{version['MinorVersion']}.{version['PatchVersion']}",
                   "changelist": version["Changelist"], "branch": version["BranchName"]},
        "project": "Unreal/SangiusAdaptiveRuntimeTest.uproject",
        "target": "SangiusAdaptiveRuntimeTestEditor Development Win64",
        "attempts": attempts,
        "last_build_succeeded": succeeded_log is not None,
        "last_build_log": rel(succeeded_log) if succeeded_log else None,
        "last_build_log_sha256": sha256(succeeded_log) if succeeded_log else None,
        "compiled": succeeded_log is not None,
        "compiler_flags": {"core_shared_source_build": "same Core/src/*.cpp included via SarCoreUnityAdapter.cpp; module bEnableExceptions=true, bUseRTTI=false; UBT Development Editor Win64"},
        "core_source_hashes": {p: sha256(ROOT / p) for p in core_sources if (ROOT / p).exists()},
        "core_header_hashes": {p: sha256(ROOT / p) for p in core_headers if (ROOT / p).exists()},
        "plugin_source_hashes": {p: sha256(ROOT / p) for p in plugin_files},
        "binaries": binaries,
        "original_game_editor_untouched": True,
        "processes_stopped": False,
    }
    (EVID / "ue-build.json").write_text(json.dumps(build_ev, indent=2, ensure_ascii=False), encoding="utf-8")

    # Automation logs
    auto_logs = sorted(LOGS.glob("ue-automation-*.log"))
    auto = None
    if auto_logs:
        latest = auto_logs[-1]
        text = latest.read_text(encoding="utf-8", errors="replace")
        tests = re.findall(r"Test Completed\. Result=\{(\w+)\} Name=\{([^}]+)\} Path=\{([^}]+)\}", text)
        started = re.findall(r"Test Started\. Name=\{([^}]+)\} Path=\{([^}]+)\}", text)
        module_load = [ln.strip() for ln in text.splitlines() if "InternalLoadLibrary" in ln and "SangiusAdaptiveRuntime" in ln]
        module_start = [ln.strip() for ln in text.splitlines() if "SangiusAdaptiveRuntime module started" in ln or "SangiusAdaptiveRuntime module stopped" in ln or "SARShadow: subsystem" in ln]
        provider_lines = [ln.strip() for ln in text.splitlines() if "SARShadow provider:" in ln or "SARShadow automation:" in ln]
        exit_lines = [ln.strip() for ln in text.splitlines() if "TEST COMPLETE. EXIT CODE" in ln]
        exit_match = re.search(r"EXIT CODE:\s*(-?\d+)", text)
        exit_code = int(exit_match.group(1)) if exit_match else -999
        auto = {
            "schema_version": "1.0", "kind": "UE_NULLRHI_AUTOMATION", "generated_at_utc": NOW,
            "gate": "SAR-UE-SHADOW-1-CONTINUATION",
            "command": "powershell -ExecutionPolicy Bypass -File Tools\\run_ue_automation.ps1 (UnrealEditor-Cmd.exe -ExecCmds=\"Automation RunTests SangiusAdaptiveRuntime.Shadow; Quit\" -unattended -nop4 -nosplash -nullrhi -NoSound -log -stdout -FullStdOutLogOutput)",
            "log": rel(latest), "log_sha256": sha256(latest), "exit_code": exit_code,
            "tests_expected": 5, "tests_started": [s[1] for s in started],
            "tests_completed": [{"name": n, "path": p, "result": r} for r, n, p in tests],
            "all_success": bool(tests) and all(r == "Success" for r, _, _ in tests) and len(tests) == 5 and exit_code == 0,
            "module_load_lines": module_load,
            "module_and_subsystem_lines": module_start,
            "provider_and_fixture_lines": provider_lines,
            "exit_lines": exit_lines,
            "scope_note": "NullRHI logic/automation only; not GPU/RHI evidence. ProviderHonesty test confirms missing game/render/RHI/GPU/DXGI metrics are UNKNOWN, frame wall + RAM valid in this subset.",
        }
        (EVID / "ue-automation.json").write_text(json.dumps(auto, indent=2, ensure_ascii=False), encoding="utf-8")

    # RHI evidence files if any
    rhi_files = sorted(EVID.glob("ue-shadow-rhi-*.json"))
    rhi_summary = {"ran": len(rhi_files) > 0, "files": [rel(p) for p in rhi_files]}
    if rhi_files:
        rhi_summary["reports"] = []
        for p in rhi_files:
            try:
                d = json.loads(p.read_text(encoding="utf-8"))
                rhi_summary["reports"].append({"file": rel(p), "shadow_mode": d.get("shadow_mode"),
                                               "provider": d.get("provider"), "frame_timing": d.get("frame_timing"),
                                               "controller": d.get("controller"), "samples": d.get("samples")})
            except Exception as exc:
                rhi_summary["reports"].append({"file": rel(p), "error": str(exc)})

    # Check current foreign conflict processes (read-only observation; never stop)
    procs = []
    try:
        p = subprocess.run(["powershell", "-NoProfile", "-Command",
            "Get-CimInstance Win32_Process | Where-Object { $_.Name -in @('UnrealEditor.exe','UnrealEditor-Cmd.exe','UnrealBuildTool.exe','LiveCodingConsole.exe') } | Select-Object ProcessId,Name,CommandLine | ConvertTo-Json -Depth 3"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8", timeout=20)
        if p.returncode == 0 and p.stdout.strip():
            data = json.loads(p.stdout)
            if isinstance(data, dict): data = [data]
            procs = [{"pid": d.get("ProcessId"), "name": d.get("Name"), "command_line": (d.get("CommandLine") or "")[:300]} for d in data]
    except Exception:
        pass

    status = {
        "schema_version": "1.0", "kind": "UE_SHADOW_STATUS", "generated_at_utc": NOW,
        "gate": "SAR-UE-SHADOW-1-CONTINUATION",
        "ue_status": "PARTIAL",
        "statuses": {
            "compiled": succeeded_log is not None,
            "loaded": bool(auto and auto.get("module_load_lines")),
            "telemetry_verified": False,  # full real RHI provider set not verified
            "telemetry_verified_nullrhi_subset": bool(auto and auto.get("all_success")),
            "shadow_nullrhi_verified": bool(auto and auto.get("all_success")),
            "shadow_rhi_verified": bool(rhi_files),
            "actuator_verified": False,
        },
        "separations": {
            "CORE_VERIFIED": True,
            "COMPILED": succeeded_log is not None,
            "LOADED": bool(auto and auto.get("module_load_lines")),
            "TELEMETRY_VERIFIED": False,
            "TELEMETRY_VERIFIED_NULLRHI_SUBSET": bool(auto and auto.get("all_success")),
            "SHADOW_NULLRHI_VERIFIED": bool(auto and auto.get("all_success")),
            "SHADOW_RHI_VERIFIED": bool(rhi_files),
            "NO_WRITE_VERIFIED_SCOPE": "Automation CVar before/after probe + source audit + applied_acks=0 assertions; not proof over every possible side effect",
            "ACTUATOR_VERIFIED": False,
        },
        "blocking_reason": "" if rhi_files else "Real RHI shadow run not completed: foreign original Game UnrealEditor-Cmd PID 16540 (Game.uproject automation test) was active when RHI run was attempted; no foreign process stopped; no retry loop.",
        "observed_processes_at_record": procs,
        "build_evidence": "Evidence/ue-build.json",
        "automation_evidence": "Evidence/ue-automation.json" if auto else None,
        "rhi_evidence": rhi_summary,
        "telemetry_source_audit": "Evidence/telemetry-source-audit.json",
        "actual_shadow_traces": rhi_summary["files"],
        "overhead_threshold_proposed_before_measurement": {"p95_cpu_ms_per_frame_max": 0.2,
            "allocations": "bounded_no_growth", "rationale": "proposed engineering threshold before real UE measurements; NOT measured; canonical 33.3ms target and physical caps unchanged"},
    }
    (EVID / "ue-shadow-status.json").write_text(json.dumps(status, indent=2, ensure_ascii=False), encoding="utf-8")

    # keep build attempts summary aligned with real logs/history
    (EVID / "ue-build-attempts.json").write_text(json.dumps({
        "schema_version": "1.0", "kind": "UE_BUILD_ATTEMPTS", "generated_at_utc": NOW,
        "gate": "SAR-UE-SHADOW-1-CONTINUATION", "attempts": attempts,
        "last_known_historical_conflict_exit_code": 11,
        "processes_stopped_or_interfered": False,
    }, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"build_succeeded": succeeded_log is not None, "build_logs": len(build_logs),
                      "automation_all_success": auto.get("all_success") if auto else False,
                      "automation_tests": len(auto.get("tests_completed", [])) if auto else 0,
                      "rhi_files": len(rhi_files),
                      "statuses": status["statuses"]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
