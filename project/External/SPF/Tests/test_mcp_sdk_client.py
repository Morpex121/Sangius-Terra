from __future__ import annotations

import asyncio
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "MCP" / "Server" / "server.py"

try:
    from mcp import ClientSession
    from mcp.client.stdio import StdioServerParameters, stdio_client
except Exception:  # pragma: no cover
    ClientSession = None  # type: ignore[assignment]


@unittest.skipIf(ClientSession is None, "official mcp Python SDK not installed")
class McpSdkClientTests(unittest.TestCase):
    def test_official_sdk_stdio_roundtrip(self) -> None:
        async def run() -> dict:
            params = StdioServerParameters(
                command=sys.executable,
                args=[str(SERVER)],
                cwd=str(ROOT),
            )
            async with stdio_client(params) as (read, write):
                async with ClientSession(read, write) as session:
                    init = await session.initialize()
                    tools = await session.list_tools()
                    call = await session.call_tool("physics_describe", {})
                    return {
                        "server": init.serverInfo.name,
                        "tool_count": len(tools.tools),
                        "call_is_error": call.isError,
                        "structured": call.structuredContent,
                    }

        res = asyncio.run(run())
        self.assertEqual(res["server"], "sangius-physics-framework")
        self.assertGreaterEqual(res["tool_count"], 10)
        self.assertFalse(res["call_is_error"])
        self.assertEqual(res["structured"]["version"], "0.1.0")
        self.assertEqual(res["structured"]["status"], "OK")


if __name__ == "__main__":
    unittest.main()
