"""Raw newline-delimited JSON-RPC MCP stdio test client.

Used to verify the real protocol sequence: initialize -> tools/list ->
tools/call -> clean termination (stdin EOF / process exit). Runs the actual
server process; no in-process shortcuts.
"""
from __future__ import annotations

import json
import queue
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "MCP" / "Server" / "server.py"


class RawMcpClient:
    def __init__(self, protocol_version: str = "2025-11-25"):
        self.protocol_version = protocol_version
        self.proc: subprocess.Popen[str] | None = None
        self.messages: list[dict[str, Any]] = []
        self.transcript: list[dict[str, Any]] = []
        self._q: queue.Queue[Any] = queue.Queue()
        self._next_id = 1

    def start(self) -> None:
        self.proc = subprocess.Popen(
            [sys.executable, str(SERVER)],
            cwd=str(ROOT),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        assert self.proc.stdout is not None
        assert self.proc.stdin is not None

        def reader() -> None:
            try:
                for line in self.proc.stdout:  # type: ignore[union-attr]
                    line = line.strip()
                    if not line:
                        continue
                    self._q.put(("msg", line))
            except Exception as exc:  # pragma: no cover
                self._q.put(("err", str(exc)))
            finally:
                self._q.put(("eof", None))

        threading.Thread(target=reader, daemon=True).start()

    def send(self, payload: dict[str, Any]) -> None:
        assert self.proc and self.proc.stdin
        line = json.dumps(payload, ensure_ascii=False)
        self.transcript.append({"direction": "client->server", "message": payload})
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()

    def notify(self, method: str, params: dict[str, Any] | None = None) -> None:
        p = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            p["params"] = params
        self.send(p)

    def request(self, method: str, params: dict[str, Any] | None = None, timeout: float = 30.0) -> dict[str, Any]:
        req_id = self._next_id
        self._next_id += 1
        p: dict[str, Any] = {"jsonrpc": "2.0", "id": req_id, "method": method}
        if params is not None:
            p["params"] = params
        self.send(p)
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                kind, data = self._q.get(timeout=max(0.05, deadline - time.time()))
            except queue.Empty:
                break
            if kind == "eof":
                raise RuntimeError(f"server closed stdout before response to {method}")
            if kind == "err":
                raise RuntimeError(f"reader error: {data}")
            msg = json.loads(data)
            self.messages.append(msg)
            self.transcript.append({"direction": "server->client", "message": msg})
            if msg.get("id") == req_id:
                if "error" in msg:
                    raise RuntimeError(f"JSON-RPC error for {method}: {msg['error']}")
                return msg["result"]
            # ignore server notifications or unrelated messages
        raise TimeoutError(f"no response to {method} within {timeout}s")

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None, timeout: float = 30.0) -> dict[str, Any]:
        result = self.request("tools/call", {"name": name, "arguments": arguments or {}}, timeout=timeout)
        self.transcript.append({"direction": "metadata", "tool": name, "isError": result.get("isError")})
        return result

    def close(self) -> dict[str, Any]:
        proc = self.proc
        if proc is None:
            return {"closed": True}
        try:
            if proc.stdin:
                proc.stdin.close()
        except Exception:
            pass
        try:
            exit_code = proc.wait(timeout=8.0)
        except subprocess.TimeoutExpired:
            proc.terminate()
            try:
                exit_code = proc.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                proc.kill()
                exit_code = proc.wait(timeout=5.0)
        stderr = proc.stderr.read() if proc.stderr else ""
        for stream in (proc.stdout, proc.stderr):
            try:
                if stream:
                    stream.close()
            except Exception:
                pass
        self.transcript.append(
            {"direction": "metadata", "event": "process_exit", "exit_code": exit_code}
        )
        return {"closed": True, "exit_code": exit_code, "stderr": stderr}


def handshake_and_basic_calls() -> dict[str, Any]:
    c = RawMcpClient()
    out: dict[str, Any] = {}
    c.start()
    try:
        init = c.request(
            "initialize",
            {
                "protocolVersion": c.protocol_version,
                "capabilities": {},
                "clientInfo": {"name": "spf-protocol-test", "version": "0.1.0"},
            },
        )
        out["initialize"] = init
        c.notify("notifications/initialized")
        out["tools_list"] = c.request("tools/list", {})
        out["describe"] = c.call_tool("physics_describe")
        out["guide"] = c.call_tool("physics_get_guide", {"name": "START_HERE"})
        out["search"] = c.call_tool("material_search", {"id": "Water", "limit": 100})
        out["inspect"] = c.call_tool("material_inspect", {"material_id": "Copper"})
        out["capabilities"] = c.call_tool("material_capabilities", {"material_id": "Water"})
        out["validate_valid"] = c.call_tool(
            "physics_validate",
            {
                "material_id": "Copper",
                "process": "thermal_single_phase_heating",
                "initial_state": {"mass_kg": 1, "temperature_K": 300, "heat_energy_J": 44450},
                "representation": "lumped_material_state",
                "execution_environment": "spf_core_cpp",
            },
        )
        out["validate_sph"] = c.call_tool(
            "physics_validate",
            {
                "material_id": "Water",
                "process": "sph_fluid_stepping",
                "initial_state": {"mass_kg": 1, "temperature_K": 300, "heat_energy_J": 1000},
                "representation": "active_sph_patch",
                "execution_environment": "spf_core_cpp",
            },
        )
        out["issues"] = c.call_tool("physics_known_issues", {"subsystem": "SPH"})
        out["experiment_list"] = c.call_tool("physics_list_experiments")
        out["experiment"] = c.call_tool(
            "physics_experiment", {"experiment_id": "thermal_water_fusion_partial"}
        )
        out["source_status"] = c.call_tool("physics_source_status")
        out["reference_search"] = c.call_tool(
            "physics_reference_search", {"query": "representation", "limit": 10}
        )
        out["reference_inspect"] = c.call_tool(
            "physics_reference_inspect", {"reference_id": "sofa"}
        )
        out["representation_test"] = c.call_tool(
            "physics_test", {"suite": "representation_prototype"}
        )
        out["material_property"] = c.call_tool(
            "material_property_evaluate",
            {"material_id": "Copper", "function_id": "Copper.thermal_conductivity"},
        )
        out["material_property_list"] = c.call_tool("material_property_list")
        out["physics_snapshot"] = c.call_tool(
            "physics_snapshot",
            {
                "material_id": "Water",
                "mass_kg": 1.0,
                "initial_temperature_K": 300.0,
                "heat_energy_J": 42170.0,
                "runs": 2,
            },
        )
        out["sph_reference_test"] = c.call_tool(
            "physics_test", {"suite": "sph_reference"}
        )
        out["sph_pressure_energy_test"] = c.call_tool(
            "physics_test", {"suite": "sph_pressure_energy"}, timeout=120.0
        )
        out["sph_mixed_resolution_test"] = c.call_tool(
            "physics_test", {"suite": "sph_mixed_resolution"}, timeout=120.0
        )
        out["sph_uniform_patch_policy_test"] = c.call_tool(
            "physics_test", {"suite": "sph_uniform_patch_policy"}
        )
        out["matter_separation_test"] = c.call_tool(
            "physics_test", {"suite": "matter_separation"}, timeout=120.0
        )
        out["sar_contract_hardening_test"] = c.call_tool(
            "physics_test", {"suite": "sar_contract_hardening"}, timeout=120.0
        )
        out["contract"] = c.call_tool("physics_get_contract", {"subsystem": "thermal_enthalpy"})
        out["evidence"] = c.call_tool("physics_evidence", {"subsystem": "Thermodynamics", "limit": 5})
        out["predict"] = c.call_tool(
            "physics_predict",
            {"material_id": "Copper", "mass_kg": 1.0, "initial_temperature_K": 300.0, "heat_energy_J": 44450.0},
        )
        out["benchmark"] = c.call_tool(
            "physics_benchmark",
            {"material_id": "Water", "mass_kg": 1.0, "initial_temperature_K": 300.0, "heat_energy_J": 42170.0, "iterations": 1},
        )
        out["replay"] = c.call_tool(
            "physics_replay",
            {"material_id": "Copper", "mass_kg": 1.0, "initial_temperature_K": 300.0, "heat_energy_J": 44450.0, "runs": 1},
        )
        # Exercise physics_snapshot action=restore through MCP with the snapshot from the create call.
        create_res = out["physics_snapshot"]
        create_payload = create_res.get("structuredContent")
        if not isinstance(create_payload, dict):
            content = create_res.get("content") or []
            create_payload = json.loads(content[0]["text"]) if content else {}
        snapshot_obj = create_payload.get("snapshot", create_payload.get("result", {}).get("snapshot"))
        out["physics_snapshot_restore"] = c.call_tool(
            "physics_snapshot",
            {"action": "restore", "snapshot": snapshot_obj, "delta_energy_J": 1000.0, "replay": True},
        )
        out["resources_list"] = c.request("resources/list", {})
        out["prompts_list"] = c.request("prompts/list", {})
        out["transcript"] = c.transcript
    finally:
        out["close"] = c.close()
    out["messages"] = c.messages
    return out
