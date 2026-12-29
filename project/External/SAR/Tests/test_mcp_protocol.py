from __future__ import annotations

import asyncio
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "MCP" / "Server" / "server.py"


class TestMcpRawProtocol(unittest.TestCase):
    def test_raw_initialize_tools_eof(self):
        p = subprocess.Popen([sys.executable, str(SERVER)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, encoding="utf-8", bufsize=1)
        parsed = []

        def send(msg):
            p.stdin.write(json.dumps(msg) + "\n")
            p.stdin.flush()

        def read_one():
            ln = p.stdout.readline()
            self.assertTrue(ln.strip(), "server closed stdout early")
            obj = json.loads(ln)  # every stdout line must be JSON-RPC JSON
            parsed.append(obj)
            return obj

        send({"jsonrpc": "2.0", "id": 1, "method": "initialize",
              "params": {"protocolVersion": "2024-11-05", "capabilities": {},
                         "clientInfo": {"name": "sar-raw-test", "version": "1.0"}}})
        r1 = read_one()
        self.assertEqual(r1.get("id"), 1)
        self.assertIn("result", r1)
        send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        send({"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}})
        r2 = read_one()
        self.assertEqual(r2.get("id"), 2)
        tools = [t["name"] for t in r2["result"]["tools"]]
        for needed in ("simload_describe", "simload_get_contract", "simload_list_profiles",
                       "simload_inspect_profile", "simload_reference_search", "simload_reference_inspect",
                       "simload_list_actuators", "simload_analyze_trace", "simload_simulate",
                       "simload_replay", "simload_test", "simload_benchmark", "simload_evidence",
                       "simload_known_issues", "simload_source_status", "simload_get_guide"):
            self.assertIn(needed, tools)
        send({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
              "params": {"name": "simload_describe", "arguments": {}}})
        r3 = read_one()
        self.assertEqual(r3.get("id"), 3)
        d3 = json.loads(r3["result"]["content"][0]["text"])
        self.assertIn("implemented", d3)
        send({"jsonrpc": "2.0", "id": 4, "method": "tools/call",
              "params": {"name": "simload_simulate",
                         "arguments": {"profile": "terralab_33ms", "trace": "trace_b_gpu_only.csv", "scenario": "B"}}})
        r4 = read_one()
        self.assertEqual(r4.get("id"), 4)
        d4 = json.loads(r4["result"]["content"][0]["text"])
        self.assertTrue(d4.get("ok"), d4.get("error"))
        subs = {s["action_id"]: s for s in d4["sar"]["final_subsystems"]}
        self.assertLess(subs["gpu_decor_quality"]["level"], 4)
        self.assertEqual(subs["cpu_work_quota"]["level"], 0)
        p.stdin.close()  # EOF -> clean server exit
        rc = p.wait(timeout=30)
        stderr = p.stderr.read()
        self.assertIn("sar-mcp", stderr)  # diagnostics stderr only
        self.assertEqual(rc, 0)


class TestMcpOfficialSdkClient(unittest.TestCase):
    def test_official_sdk_client(self):
        from mcp import ClientSession, StdioServerParameters
        from mcp.client.stdio import stdio_client

        async def run():
            params = StdioServerParameters(command=sys.executable, args=[str(SERVER)], cwd=str(ROOT))
            async with stdio_client(params) as (read, write):
                async with ClientSession(read, write) as session:
                    init = await session.initialize()
                    self.assertTrue(init.serverInfo.name)
                    tools = await session.list_tools()
                    names = [t.name for t in tools.tools]
                    self.assertIn("simload_simulate", names)
                    res = await session.call_tool("simload_list_profiles", {})
                    txt = res.content[0].text
                    data = json.loads(txt)
                    self.assertEqual(len(data["profiles"]), 3)
                    res2 = await session.call_tool("simload_known_issues", {"query": "RHI"})
                    d2 = json.loads(res2.content[0].text)
                    self.assertGreaterEqual(d2["total"], 1)
                    res3 = await session.call_tool("simload_analyze_trace", {"trace": "../Game/README.md"})
                    d3 = json.loads(res3.content[0].text)
                    self.assertIn("error", d3)
                    self.assertEqual(d3.get("code"), "PATH_DENIED")

        asyncio.run(run())


if __name__ == "__main__":
    unittest.main()
