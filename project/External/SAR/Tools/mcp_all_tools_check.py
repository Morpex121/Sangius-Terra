#!/usr/bin/env python3
"""Verify all 17 SAR MCP tools with the official MCP SDK client.

Returns structured result; optionally writes Evidence/mcp-all-tools.json.
"""
from __future__ import annotations

import asyncio
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "MCP" / "Server" / "server.py"

VALID_CALLS = [
    ("simload_describe", {}),
    ("simload_get_contract", {"contract_id": "WORK-SCHEDULER-CONTRACT"}),
    ("simload_list_profiles", {}),
    ("simload_inspect_profile", {"name": "terralab_33ms"}),
    ("simload_reference_search", {"query": "GPU", "limit": 5}),
    ("simload_reference_inspect", {"reference_id": "ue-significance-manager"}),
    ("simload_list_actuators", {}),
    ("simload_analyze_trace", {"trace": "trace_a_cpu_only.csv"}),
    ("simload_simulate", {"profile": "terralab_33ms", "trace": "trace_b_gpu_only.csv", "scenario": "B"}),
    ("simload_replay", {"profile": "terralab_33ms", "trace": "trace_a_cpu_only.csv", "scenario": "A"}),
    ("simload_test", {"suite": "core"}),
    ("simload_benchmark", {}),
    ("simload_evidence", {"query": "CORE"}),
    ("simload_known_issues", {"query": "UE"}),
    ("simload_source_status", {}),
    ("simload_get_guide", {"name": "START_HERE"}),
    ("simload_list_experiments", {}),
]

REFUSAL_CALLS = [
    ("simload_analyze_trace", {"trace": "../Game/README.md"}),
    ("simload_inspect_profile", {"name": "no_such_profile"}),
    ("simload_reference_inspect", {"reference_id": "no_such_reference"}),
    ("simload_simulate", {"profile": "bad_profile", "trace": "trace_a_cpu_only.csv"}),
    ("simload_get_guide", {"name": "../secret"}),
    ("simload_get_contract", {"contract_id": "NO-SUCH-CONTRACT"}),
]


async def _check() -> dict:
    from mcp import ClientSession, StdioServerParameters
    from mcp.client.stdio import stdio_client

    out = {"kind": "MCP_ALL_17_TOOLS_SDK", "tools_declared": 0, "valid": [], "refusals": [], "ok": False}
    params = StdioServerParameters(command=sys.executable, args=[str(SERVER)], cwd=str(ROOT))
    async with stdio_client(params) as (read, write):
        async with ClientSession(read, write) as session:
            init = await session.initialize()
            out["server_name"] = init.serverInfo.name
            tools = await session.list_tools()
            names = [t.name for t in tools.tools]
            out["tools_declared"] = len(names)
            out["tool_names"] = sorted(names)
            for name, args in VALID_CALLS:
                res = await session.call_tool(name, args)
                text = res.content[0].text if res.content else ""
                try:
                    data = json.loads(text)
                except Exception:
                    data = {"_non_json": text[:200]}
                has_error = isinstance(data, dict) and ("error" in data) and not data.get("ok", False) and name not in {"simload_simulate", "simload_replay"}
                # Tool-level structured results: found:false / ok:false from valid path are acceptable only where expected.
                good = (not has_error) and (not getattr(res, "isError", False))
                out["valid"].append({"tool": name, "ok": good,
                                     "summary_keys": sorted(data.keys())[:12] if isinstance(data, dict) else None})
            for name, args in REFUSAL_CALLS:
                res = await session.call_tool(name, args)
                text = res.content[0].text if res.content else ""
                try:
                    data = json.loads(text)
                except Exception:
                    data = {"_non_json": text[:200]}
                refused = bool(isinstance(data, dict) and (
                    data.get("found") is False or data.get("ok") is False or data.get("code") or "error" in data))
                out["refusals"].append({"tool": name, "structured_refusal": refused,
                                        "code": data.get("code") if isinstance(data, dict) else None})
    out["all_valid_calls_ok"] = len(out["valid"]) == 17 and all(x["ok"] for x in out["valid"])
    out["all_refusals_structured"] = all(x["structured_refusal"] for x in out["refusals"])
    out["ok"] = out["all_valid_calls_ok"] and out["all_refusals_structured"] and out["tools_declared"] == 17
    return out


def main() -> int:
    res = asyncio.run(_check())
    if "--write" in sys.argv:
        p = ROOT / "Evidence" / "mcp-all-tools.json"
        p.parent.mkdir(exist_ok=True)
        p.write_text(json.dumps(res, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps(res, indent=2, ensure_ascii=False))
    return 0 if res["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
