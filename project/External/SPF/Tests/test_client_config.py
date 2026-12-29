from __future__ import annotations

import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ClientConfigTests(unittest.TestCase):
    def test_opencode_project_config_targets_isolated_venv_server(self) -> None:
        path = ROOT / "MCP" / "OpenCode" / "opencode.json"
        self.assertTrue(path.is_file())
        cfg = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(cfg["$schema"], "https://opencode.ai/config.json")
        server = cfg["mcp"]["servers"]["sangius-physics"]
        self.assertEqual(server["type"], "local")
        self.assertFalse(server.get("disabled", False))
        self.assertTrue(server["cwd"].endswith("SangiusPhysicsFramework"))
        self.assertEqual(len(server["command"]), 2)
        self.assertTrue(server["command"][0].replace("\\", "/").endswith("MCP/Server/.venv/Scripts/python.exe"))
        self.assertTrue(server["command"][1].replace("\\", "/").endswith("MCP/Server/server.py"))
        self.assertEqual(server["timeout"], {"startup": 30000, "catalog": 30000, "execution": 120000})

    def test_example_config_kept_portable_and_lockfile_pins_mcp(self) -> None:
        example = json.loads((ROOT / "MCP" / "OpenCode" / "opencode.example.json").read_text(encoding="utf-8"))
        server = example["mcp"]["servers"]["sangius-physics"]
        self.assertEqual(server["command"][0], "python")
        self.assertTrue(server["command"][1].replace("\\", "/").endswith("MCP/Server/server.py"))
        lock = (ROOT / "MCP" / "Server" / "requirements.lock.txt").read_text(encoding="utf-8")
        self.assertIn("mcp==1.30.0", lock)
        lock_lines = [ln.strip() for ln in lock.splitlines() if ln.strip() and not ln.strip().startswith("#")]
        self.assertTrue(lock_lines)
        self.assertTrue(all("==" in ln for ln in lock_lines), "lockfile must pin exact versions")
        # venv must not be tracked by git.
        ignore = (ROOT / ".gitignore").read_text(encoding="utf-8")
        self.assertIn(".venv/", ignore)
        self.assertTrue((ROOT / "MCP" / "README.md").is_file())

    def test_real_opencode_evidence_is_honest(self) -> None:
        ev = json.loads((ROOT / "Evidence" / "opencode-client.json").read_text(encoding="utf-8"))
        self.assertEqual(ev["status"], "PASS")
        self.assertEqual(ev["client"]["version"], "2.4.5")
        self.assertEqual(ev["client"]["mode"], "--standalone")
        self.assertTrue(ev["sessions"])
        self.assertTrue(ev["checks"]["real_opencode_agent_session"])
        self.assertTrue(ev["checks"]["mcp_tools_invoked_from_opencode"])
        self.assertTrue(ev["checks"]["onboarding_agent_final_json_parsed"])
        self.assertTrue(ev["checks"]["water_sph_reported_blocked"])
        self.assertTrue(ev["checks"]["schema_baseline_tools_18"])
        self.assertFalse(ev["config"]["credentials_modified"])
        self.assertFalse(ev["config"]["global_config_modified"])
        self.assertTrue((ROOT / ev["raw_transcript"]).is_file())
        # Evidence capture was the 18-tool baseline; tool additions later are additive and tested separately.
        self.assertEqual(ev["parsed_final"]["tool_count"], 18)
        self.assertEqual(ev["parsed_final"]["water_sph_status"], "BLOCKED")


if __name__ == "__main__":
    unittest.main()
