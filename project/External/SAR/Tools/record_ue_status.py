#!/usr/bin/env python3
"""Record honest UE gate status and process-conflict build attempt evidence (read-only process query)."""
from __future__ import annotations

import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EVID = ROOT / "Evidence"
EVID.mkdir(exist_ok=True)


def list_procs() -> list[dict]:
    try:
        p = subprocess.run(["powershell", "-NoProfile", "-Command",
                            "Get-CimInstance Win32_Process | Where-Object { $_.Name -in @('UnrealEditor.exe','UnrealEditor-Cmd.exe','UnrealBuildTool.exe','LiveCodingConsole.exe') } | Select-Object ProcessId,Name,CommandLine | ConvertTo-Json -Depth 3"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8", timeout=20)
        if p.returncode != 0 or not p.stdout.strip():
            return []
        data = json.loads(p.stdout)
        if isinstance(data, dict):
            data = [data]
        out = []
        for d in data:
            out.append({"pid": d.get("ProcessId"), "name": d.get("Name"), "command_line": (d.get("CommandLine") or "")[:400]})
        return out
    except Exception:
        return []


def main() -> int:
    now = datetime.now(timezone.utc).isoformat()
    procs = list_procs()
    conflict = [p for p in procs if (p.get("name") or "").lower() in {"unrealeditor.exe", "unrealeditor-cmd.exe", "unrealbuildtool.exe", "livecodingconsole.exe"}]
    statuses = {"compiled": False, "loaded": False, "telemetry_verified": False,
                "shadow_rhi_verified": False, "actuator_verified": False}
    if conflict:
        # Preserve the original real build attempt (exit 11); continuation only records read-only observation.
        prev_path = EVID / "ue-build-attempts.json"
        attempts = []
        if prev_path.exists():
            try:
                prev = json.loads(prev_path.read_text(encoding="utf-8"))
                attempts = [a for a in prev.get("attempts", []) if a.get("attempt") == 1]
            except Exception:
                attempts = []
        if not attempts:
            attempts = [{
                "attempt": 1,
                "timestamp_utc": now,
                "command": "powershell -ExecutionPolicy Bypass -File Tools\\build_ue_shadow.ps1",
                "script_exit_code": 11,
                "script_output": "RESULT=11 EDITOR_OR_BUILD_RUNNING",
                "outcome": "not_attempted_build_editor_running",
                "observed_processes": conflict,
                "processes_stopped_or_interfered": False,
                "note": "Original Game editor/LiveCoding was active (read-only observation). Per isolation rules no build/editor was started and no foreign process was stopped. ANTI-LOOP: no retry loop while foreign editor remains active.",
            }]
        attempts.append({
            "attempt": "continuation_observation",
            "timestamp_utc": now,
            "command": "read-only process inspection (no build invoked)",
            "outcome": "conflict_still_active_no_build_attempted_this_continuation",
            "observed_processes": conflict,
            "processes_stopped_or_interfered": False,
            "last_known_script_exit_code": 11,
            "note": "Per continuation rules: if UE occupied, record BLOCKED_PROCESS_CONFLICT, finish read-only audit/regression, do not retry build in a loop. Historical PIDs are observations only and were not used to stop any process.",
        })
        ue_status = "BLOCKED_PROCESS_CONFLICT"
        reason = "Original Game UnrealEditor/LiveCodingConsole remained active during continuation observation; no build/editor was started and no foreign process was stopped."
        automation_status = "BLOCKED_NOT_RUN_PROCESS_CONFLICT"
        shadow_rhi_status = "BLOCKED_NOT_RUN_PROCESS_CONFLICT"
    else:
        attempts = [{
            "attempt": 0, "timestamp_utc": now,
            "command": "powershell -ExecutionPolicy Bypass -File Tools\\build_ue_shadow.ps1",
            "outcome": "not_run_in_this_record_call",
            "note": "No UE conflict process currently observed; check Evidence/logs and ue-automation/shadow evidence for actual build/run outcomes.",
        }]
        ue_status = "PARTIAL"
        reason = "No foreign UE process observed at status record time, but this script did not build/run UE; inspect separate evidence files."
        automation_status = "NOT_RUN"
        shadow_rhi_status = "NOT_RUN"

    build_ev = {
        "schema_version": "1.0", "kind": "UE_BUILD_ATTEMPTS", "generated_at_utc": now,
        "gate": "SAR-UE-SHADOW-1", "project": "Unreal/SangiusAdaptiveRuntimeTest.uproject",
        "target": "SangiusAdaptiveRuntimeTestEditor Development Win64",
        "attempts": attempts,
        "original_game_editor_untouched": True,
        "statuses": statuses,
    }
    (EVID / "ue-build-attempts.json").write_text(json.dumps(build_ev, indent=2, ensure_ascii=False), encoding="utf-8")

    shadow_status = {
        "schema_version": "1.0", "kind": "UE_SHADOW_STATUS", "generated_at_utc": now,
        "gate": "SAR-UE-SHADOW-1", "ue_status": ue_status,
        "statuses": statuses,
        "blocking_reason": reason,
        "separations": {
            "CORE_VERIFIED": True,
            "COMPILED": False,
            "LOADED": False,
            "TELEMETRY_VERIFIED": False,
            "SHADOW_RHI_VERIFIED": False,
            "ACTUATOR_VERIFIED": False,
        },
        "automation_status": automation_status,
        "shadow_rhi_status": shadow_rhi_status,
        "shadow_nullrhi_verified": False,
        "no_write_verified_scope": "SOURCE_AUDIT_ONLY_NOT_RUNTIME_VERIFIED",
        "actual_shadow_traces": "NONE_UE_BLOCKED",
        "telemetry_source_audit": "Evidence/telemetry-source-audit.json",
        "build_attempted_this_continuation": False,
        "overhead_threshold_proposed_before_measurement": {"p95_cpu_ms_per_frame_max": 0.2, "allocations": "bounded_no_growth", "rationale": "proposed engineering threshold before real UE measurements; canonical game frame target 33.3ms and physical caps unchanged; not measured"},
        "source_files_present": [
            "Unreal/Plugins/SangiusAdaptiveRuntime/Private/SarCoreUnityAdapter.cpp",
            "Unreal/Plugins/SangiusAdaptiveRuntime/Private/SARTelemetryProvider.cpp",
            "Unreal/Plugins/SangiusAdaptiveRuntime/Private/SARShadowRuntime.cpp",
            "Unreal/Plugins/SangiusAdaptiveRuntime/Private/SARShadowSubsystem.cpp",
            "Unreal/Plugins/SangiusAdaptiveRuntime/Private/SARShadowAutomationTests.cpp",
        ],
        "static_notes": "Plugin source + build adapter + automation tests + auto-run harness are prepared, but not compiled/loaded in this session because original Game UnrealEditor PID(s) were active; no PASS is claimed for COMPILED/LOADED/TELEMETRY_VERIFIED/SHADOW_RHI_VERIFIED/ACTUATOR_VERIFIED.",
        "observed_processes": procs,
    }
    (EVID / "ue-shadow-status.json").write_text(json.dumps(shadow_status, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"ue_status": ue_status, "statuses": statuses, "conflict_count": len(conflict)}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
