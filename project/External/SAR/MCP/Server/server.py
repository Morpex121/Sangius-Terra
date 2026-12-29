#!/usr/bin/env python3
"""Sangius Adaptive Runtime (SAR) local stdio MCP server.

Protocol stdout is reserved for JSON-RPC; diagnostics go to stderr only.
Read-only with respect to original Game/SPF repositories. Tools are allowlisted
wrappers around the SAR Python access layer and compiled standalone C++ Core.
No arbitrary shell, arbitrary path, CVar write or runtime control tool exists.
"""
from __future__ import annotations

import json
import logging
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Core" / "python"))

import mcp.types as types  # noqa: E402
from mcp.server import Server  # noqa: E402
from mcp.server.stdio import stdio_server  # noqa: E402

from sar import SAR_VERSION  # noqa: E402
from sar import core, experiments, knowledge, references  # noqa: E402
from sar.paths import SarError  # noqa: E402

logging.basicConfig(stream=sys.stderr, level=logging.INFO, format="sar-mcp: %(message)s")
log = logging.getLogger("sar-mcp")


def _schema(properties: dict[str, Any], required: list[str] | None = None) -> dict[str, Any]:
    return {"type": "object", "properties": properties, "required": required or [],
            "additionalProperties": False}


TOOL_DEFS: list[types.Tool] = [
    types.Tool(name="simload_describe", description="Describe SAR architecture, version, implemented/not-proven scope, profiles and honesty rules.", inputSchema=_schema({})),
    types.Tool(name="simload_get_contract", description="Get SAR contract by id or list contracts.", inputSchema=_schema({"contract_id": {"type": "string"}})),
    types.Tool(name="simload_list_profiles", description="List resource profiles with units, targets, caps, reserves and user quality ranges.", inputSchema=_schema({})),
    types.Tool(name="simload_inspect_profile", description="Inspect one resource profile by name (terralab_33ms, standalone_60fps, standalone_33ms).", inputSchema=_schema({"name": {"type": "string"}}, ["name"])),
    types.Tool(name="simload_reference_search", description="Search the SAR external technology registry (UE licensed APIs, open source, historical, algorithms).", inputSchema=_schema({"query": {"type": "string"}, "category": {"type": "string"}, "disposition": {"type": "string"}, "status": {"type": "string"}, "limit": {"type": "integer", "minimum": 1, "maximum": 200, "default": 50}, "offset": {"type": "integer", "minimum": 0, "default": 0}})),
    types.Tool(name="simload_reference_inspect", description="Inspect one external technology registry entry with license, reuse disposition, limitations and verification plan.", inputSchema=_schema({"reference_id": {"type": "string"}}, ["reference_id"])),
    types.Tool(name="simload_list_actuators", description="List SAR actuators: real/mock status, owner, capabilities, resources, ACK semantics.", inputSchema=_schema({})),
    types.Tool(name="simload_analyze_trace", description="Read-only bounded analysis of a local CSV trace inside Data/Traces (size/row limits).", inputSchema=_schema({"trace": {"type": "string"}}, ["trace"])),
    types.Tool(name="simload_simulate", description="Run the compiled C++ SAR Core on a fixed input trace with a profile; returns baseline model, SAR decisions/acks/stats.", inputSchema=_schema({"profile": {"type": "string", "default": "terralab_33ms"}, "trace": {"type": "string"}, "scenario": {"type": "string"}}, ["trace"])),
    types.Tool(name="simload_replay", description="Run a saved/fixed trace experiment twice with the real C++ backend and compare decision/state hashes.", inputSchema=_schema({"profile": {"type": "string", "default": "terralab_33ms"}, "trace": {"type": "string"}, "scenario": {"type": "string"}}, ["trace"])),
    types.Tool(name="simload_test", description="Run a real scoped test suite: core (compiled C++ tests), oracle (independent Python trace/scenario checks), or all.", inputSchema=_schema({"suite": {"type": "string", "enum": ["core", "oracle", "all"], "default": "core"}})),
    types.Tool(name="simload_benchmark", description="Run standalone C++ overhead benchmark (10/100/1000/10000 requests/observations). Synthetic timing, NOT game FPS.", inputSchema=_schema({})),
    types.Tool(name="simload_evidence", description="Query SAR evidence registry and evidence files. Historical PASS is not current runtime PASS.", inputSchema=_schema({"query": {"type": "string"}, "subsystem": {"type": "string"}, "kind": {"type": "string"}, "limit": {"type": "integer", "minimum": 1, "maximum": 500, "default": 200}})),
    types.Tool(name="simload_known_issues", description="Query honest known limitations, unverified hypotheses and blockers.", inputSchema=_schema({"category": {"type": "string"}, "status": {"type": "string"}, "query": {"type": "string"}, "limit": {"type": "integer", "minimum": 1, "maximum": 500, "default": 100}})),
    types.Tool(name="simload_source_status", description="Return committed source snapshot provenance, read-only live HEAD drift check and historical manifest status.", inputSchema=_schema({})),
    types.Tool(name="simload_get_guide", description="Get onboarding/usage guide by name; omit name to list guides.", inputSchema=_schema({"name": {"type": "string"}})),
    types.Tool(name="simload_list_experiments", description="List runnable fixed trace scenarios and backend commands.", inputSchema=_schema({})),
]

TOOL_MAP = {t.name: t for t in TOOL_DEFS}
server = Server("sangius-adaptive-runtime")


@server.list_tools()
async def list_tools() -> list[types.Tool]:
    return TOOL_DEFS


def _dispatch(name: str, args: dict[str, Any]) -> dict[str, Any]:
    if not isinstance(args, dict):
        raise SarError("arguments must be an object", "BAD_INPUT")
    if name == "simload_describe":
        return knowledge.describe()
    if name == "simload_get_contract":
        return knowledge.get_contract(str(args.get("contract_id", "")))
    if name == "simload_list_profiles":
        return core.profiles()
    if name == "simload_inspect_profile":
        pname = str(args.get("name", ""))
        profs = core.profiles().get("profiles", [])
        for p in profs:
            if p.get("name") == pname:
                return {"found": True, "profile": p}
        return {"found": False, "error": f"unknown profile: {pname}", "profiles": [p.get("name") for p in profs]}
    if name == "simload_reference_search":
        return references.search_references(query=str(args.get("query", "")), category=str(args.get("category", "")),
                                            disposition=str(args.get("disposition", "")), status=str(args.get("status", "")),
                                            limit=int(args.get("limit", 50)), offset=int(args.get("offset", 0)))
    if name == "simload_reference_inspect":
        return references.inspect_reference(str(args.get("reference_id", "")))
    if name == "simload_list_actuators":
        return knowledge.actuators()
    if name == "simload_analyze_trace":
        return experiments.analyze_trace(str(args.get("trace", "")))
    if name == "simload_simulate":
        return experiments.simulate(str(args.get("profile", "terralab_33ms")), str(args.get("trace", "")),
                                    str(args.get("scenario", "")))
    if name == "simload_replay":
        return experiments.replay(str(args.get("profile", "terralab_33ms")), str(args.get("trace", "")),
                                  str(args.get("scenario", "")))
    if name == "simload_test":
        return experiments.run_test_suite(str(args.get("suite", "core")))
    if name == "simload_benchmark":
        return core.benchmark(timeout=300.0)
    if name == "simload_evidence":
        return knowledge.evidence(query=str(args.get("query", "")), subsystem=str(args.get("subsystem", "")),
                                  kind=str(args.get("kind", "")), limit=int(args.get("limit", 200)))
    if name == "simload_known_issues":
        return knowledge.known_issues(category=str(args.get("category", "")), status=str(args.get("status", "")),
                                      query=str(args.get("query", "")), limit=int(args.get("limit", 100)))
    if name == "simload_source_status":
        return knowledge.source_status()
    if name == "simload_get_guide":
        return knowledge.get_guide(str(args.get("name", "")))
    if name == "simload_list_experiments":
        return experiments.list_experiments()
    raise SarError(f"unknown tool: {name}", "UNKNOWN_TOOL")


@server.call_tool()
async def call_tool(name: str, arguments: dict[str, Any] | None) -> list[types.TextContent]:
    args = arguments or {}
    try:
        if name not in TOOL_MAP:
            raise SarError(f"unknown tool: {name}", "UNKNOWN_TOOL")
        result = _dispatch(name, args)
        text = json.dumps(result, ensure_ascii=False, indent=2)
        is_error = isinstance(result, dict) and result.get("ok") is False
        return [types.TextContent(type="text", text=text)]
    except SarError as exc:
        log.warning("tool %s error: %s", name, exc)
        return [types.TextContent(type="text", text=json.dumps({"error": str(exc), "code": exc.code}, ensure_ascii=False))]
    except Exception as exc:  # keep protocol stdout clean; report structured error
        log.exception("tool %s internal error", name)
        return [types.TextContent(type="text", text=json.dumps({"error": f"internal error: {exc}", "code": "INTERNAL_ERROR"}, ensure_ascii=False))]


async def _run() -> None:
    log.info("starting sangius-adaptive-runtime MCP server v%s", SAR_VERSION)
    async with stdio_server() as (read_stream, write_stream):
        await server.run(read_stream, write_stream, server.create_initialization_options())


if __name__ == "__main__":
    import asyncio
    asyncio.run(_run())
