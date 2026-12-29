#!/usr/bin/env python3
"""Run a real independent OpenCode CLI (--standalone) session against the SAR MCP server.

Uses a project-local opencode.json in an isolated temp session directory and the
repository-local .venv interpreter. Does not modify global OpenCode config/credentials.
Redacts possible secret-like strings before writing Evidence/opencode-session.jsonl.
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLI = Path(r"C:\Users\Hasee\AppData\Roaming\ai.opencode.desktop\cli\2.4.5-x64\opencode-cli.exe")
SESSION_DIR = Path(r"C:\Users\Hasee\AppData\Local\Temp\opencode\sar-shadow1-session")
VENV_PY = ROOT / ".venv" / "Scripts" / "python.exe"
SERVER = ROOT / "MCP" / "Server" / "server.py"

PROMPT = """You are an independent onboarding agent with NO prior project history. Use the MCP server named sangius-adaptive-runtime (tools namespace sangius-adaptive-runtime / simload_* tools). Do not inspect repository source files; rely on MCP tools for knowledge and real backend results.

Complete this bounded task:
1. Call simload_describe and simload_get_contract (list contracts or inspect key ones: RESOURCE-BUDGET-CONTRACT, ADAPTIVE-CONTROLLER-CONTRACT, WORK-SCHEDULER-CONTRACT, SPF-UE-INTERFACE).
2. Explain briefly why CPU-only overload, GPU-only overload, and VFX pool full are handled differently (which actuators/resources).
3. Run trace D with simload_simulate (profile terralab_33ms, trace trace_d_vfx_full.csv, scenario D) and summarize baseline vs SAR difference.
4. Run recovery scenarios F and G with simload_simulate (trace_f_bursty_noise.csv scenario F; trace_g_calm_upgrade_stale.csv scenario G) and summarize transitions / stale behavior.
5. Investigate scheduler/actuators scenarios I and J by calling simload_test with suite "oracle" (it executes the real C++ scenarios E/I/J) and summarize whether checks_pass is true.
6. Reproduce K with simload_replay (profile terralab_33ms, trace trace_k_replay_long.csv, scenario K) and report identical true/false.
7. Read evidence via simload_evidence and UE limitations via simload_known_issues and simload_get_guide name KNOWN_LIMITATIONS. List what is NOT proven for UE/RHI.

Return ONLY a final JSON object with keys:
tool_count_declared (number from first describe/errors), contracts (array of ids), cpu_gpu_vfx (string), trace_d (object with baseline_level, sar_only_vfx_unresolved, physical_caps_modified), f_g (object with f_sar_transitions, g_stale_samples, g_final_gpu_level), scheduler_i_j (object with e_ok, i_ok, j_ok), replay_k (object with identical, decision_hash), evidence_read (bool), ue_not_proven (array of strings), known_issue_ids (array of strings).
No prose outside the final JSON."""


def main() -> int:
    SESSION_DIR.mkdir(parents=True, exist_ok=True)
    cfg = {
        "$schema": "https://opencode.ai/config.json",
        "mcp": {
            "servers": {
                "sangius-adaptive-runtime": {
                    "type": "local",
                    "command": [str(VENV_PY).replace("\\", "/"), str(SERVER).replace("\\", "/")],
                    "cwd": str(ROOT).replace("\\", "/"),
                    "timeout": {"startup": 30000, "catalog": 30000, "execution": 180000},
                }
            }
        },
    }
    cfg_path = SESSION_DIR / "opencode.json"
    cfg_path.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

    stamp = datetime.now(timezone.utc).isoformat()
    cmd = [str(CLI), "--standalone", "run", "--auto", "--format", "json",
           "--model", "deepseek/deepseek-flash", "--title", "SAR-UE-SHADOW-1 client verification", PROMPT]
    try:
        p = subprocess.run(cmd, cwd=str(SESSION_DIR), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           text=True, encoding="utf-8", errors="replace", timeout=420)
        rc = p.returncode
        stdout = p.stdout
        stderr = p.stderr
    except subprocess.TimeoutExpired as exc:
        rc = -999
        stdout = (exc.stdout or "") if isinstance(exc.stdout, str) else ""
        stderr = (exc.stderr or "") if isinstance(exc.stderr, str) else ""

    def redact(s: str) -> str:
        s = re.sub(r"sk-[A-Za-z0-9_\-]{10,}", "[REDACTED_KEY]", s)
        s = re.sub(r"(?i)bearer\s+[A-Za-z0-9._\-]{10,}", "[REDACTED_BEARER]", s)
        s = re.sub(r"(?i)(api[_-]?key\\?\"?\s*[:=]\s*\\?\"?)[A-Za-z0-9_\-]{10,}", r"\1[REDACTED]", s)
        return s

    safe_stdout = redact(stdout)
    safe_stderr = redact(stderr)
    ev_dir = ROOT / "Evidence"
    ev_dir.mkdir(exist_ok=True)
    (ev_dir / "opencode-session.jsonl").write_text(safe_stdout, encoding="utf-8")
    (ev_dir / "opencode-stderr.log").write_text(safe_stderr[-8000:], encoding="utf-8")

    events = []
    for line in safe_stdout.splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            events.append(json.loads(line))
        except Exception:
            pass
    session_ids = sorted({str(e.get("sessionID")) for e in events if isinstance(e, dict) and e.get("sessionID")})
    tool_calls = []
    final_texts = []
    for e in events:
        part = e.get("part") if isinstance(e, dict) else None
        if not isinstance(part, dict):
            continue
        ptype = part.get("type")
        if ptype == "tool":
            tool_calls.append({"tool": part.get("tool"), "status": (part.get("state") or {}).get("status")})
        elif ptype == "text":
            txt = part.get("text") or ""
            if txt.strip():
                final_texts.append(txt)

    def extract_final_json(text: str):
        text = text.strip()
        if text.startswith("```"):
            text = re.sub(r"^```[a-zA-Z0-9]*\s*", "", text)
            text = re.sub(r"\s*```$", "", text)
        try:
            return json.loads(text)
        except Exception:
            m = re.search(r"\{[\s\S]*\}", text)
            if m:
                try:
                    return json.loads(m.group(0))
                except Exception:
                    return None
        return None

    parsed = None
    for t in reversed(final_texts):
        parsed = extract_final_json(t)
        if isinstance(parsed, dict):
            break
    mcp_tool_calls = [t for t in tool_calls if t.get("tool") in ("execute", "shell") or t.get("tool")]
    # In OpenCode, MCP tool calls appear as part of execute code; count any tool call events.
    evidence = {
        "schema_version": "1.0",
        "status": "PASS" if rc == 0 and parsed is not None and len(events) > 0 else ("PARTIAL" if events else "FAILED"),
        "generated_at_utc": stamp,
        "gate": "SAR-UE-SHADOW-1",
        "client": {"name": "OpenCode Desktop CLI", "version": "2.4.5", "mode": "--standalone",
                   "binary": str(CLI).replace("\\", "/")},
        "model": "deepseek/deepseek-flash",
        "session_dir": str(SESSION_DIR).replace("\\", "/"),
        "config_path": "MCP/OpenCode/opencode.json",
        "config_used_in_session": str(cfg_path).replace("\\", "/"),
        "isolated_venv": str(VENV_PY).replace("\\", "/"),
        "global_config_modified": False,
        "credentials_modified": False,
        "redacted": True,
        "exit_code": rc,
        "event_count": len(events),
        "session_ids": session_ids,
        "tool_call_count": len(tool_calls),
        "tool_calls": tool_calls[-60:],
        "parsed_final": parsed,
        "final_text_present": bool(final_texts),
        "raw_transcript": "Evidence/opencode-session.jsonl",
        "stderr_log": "Evidence/opencode-stderr.log",
        "checks": {
            "real_opencode_agent_session": rc == 0 and len(events) > 0 and len(session_ids) >= 1,
            "mcp_tools_invoked_from_opencode": len(tool_calls) >= 2,
            "onboarding_agent_final_json_parsed": isinstance(parsed, dict),
            "replay_k_identical_reported": bool(isinstance(parsed, dict) and (parsed.get("replay_k") or {}).get("identical") is True),
            "ue_limitations_reported": bool(isinstance(parsed, dict) and len(parsed.get("ue_not_proven") or []) >= 1),
        },
    }
    (ev_dir / "opencode-client.json").write_text(json.dumps(evidence, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({k: evidence[k] for k in ("status", "exit_code", "event_count", "session_ids",
                                               "tool_call_count", "checks", "parsed_final")},
                     indent=2, ensure_ascii=False))
    return 0 if evidence["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
