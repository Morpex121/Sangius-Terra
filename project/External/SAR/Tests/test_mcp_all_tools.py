from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))

import mcp_all_tools_check  # noqa: E402


class TestMcpAllTools(unittest.TestCase):
    def test_all_17_tools_and_structured_refusals(self):
        res = mcp_all_tools_check.asyncio.run(mcp_all_tools_check._check())
        self.assertEqual(res["tools_declared"], 17, res.get("tool_names"))
        self.assertTrue(res["all_valid_calls_ok"], [x for x in res["valid"] if not x["ok"]])
        self.assertTrue(res["all_refusals_structured"], [x for x in res["refusals"] if not x["structured_refusal"]])
        self.assertTrue(res["ok"])


if __name__ == "__main__":
    unittest.main()
