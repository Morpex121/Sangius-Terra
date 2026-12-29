# SPF MCP Server

Local Python stdio MCP server implementing the official `mcp` Python SDK (`mcp==1.30.0`).

## Install (reproducible isolated environment)
```
python -m venv MCP/Server/.venv
MCP/Server/.venv/Scripts/python.exe -m pip install -r MCP/Server/requirements.lock.txt
```
`MCP/Server/.venv/` is ignored by git; `requirements.lock.txt` records the exact environment used for verification (`mcp==1.30.0`, Python 3.14.7 on the verification host). The server uses no paid service, no network calls, and no credentials.

## Run
```
MCP/Server/.venv/Scripts/python.exe MCP/Server/server.py
```
Protocol JSON-RPC uses stdout; logs/diagnostics go to stderr. Stop by closing stdin / sending EOF.

## OpenCode local config
Copy `MCP/OpenCode/opencode.json` into your project root as `opencode.json` (project-local, not global). It launches the isolated venv interpreter explicitly:
```
{
  "mcp": {
    "servers": {
      "sangius-physics": {
        "type": "local",
        "command": [
          "C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/MCP/Server/.venv/Scripts/python.exe",
          "C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/MCP/Server/server.py"
        ],
        "cwd": "C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework",
        "timeout": {"startup": 30000, "catalog": 30000, "execution": 120000}
      }
    }
  }
}
```
`opencode.example.json` keeps the portable `python` placeholder. No credentials or tokens are included. Do not modify the global OpenCode config.

Verified with real OpenCode Desktop CLI v2.4.5 (`--standalone`): project `opencode.json` is discovered after a few seconds by the standalone server/watcher, `/api/mcp` reports `pending` then `connected`, and `opencode run --format json --model deepseek/deepseek-flash` invoked `tools["sangius-physics"].physics_describe` and `material_capabilities` from an independent agent session. Evidence: `Evidence/opencode-client.json` and `Evidence/opencode-onboarding-session.jsonl`. Note: `opencode --standalone mcp list` exits before the asynchronous config/MCP startup finishes, so it can print `No MCP servers configured` even when `opencode run` and `/api/mcp` show the connected server; wait for the connection or use `opencode run` as the verification path.

## Tools
Mandatory first-version tools:
- `physics_describe`
- `material_search`
- `material_inspect`
- `material_capabilities`
- `physics_validate`
- `physics_get_contract`
- `physics_evidence`
- `physics_known_issues`
- `physics_list_experiments`
- `physics_source_status`
- `physics_reference_search` (external technology registry search/filter/pagination)
- `physics_reference_inspect` (full external technology entry + license/obligations/SPF adaptation/prototype link)

Additional working tools (real backend):
- `physics_get_guide` (also available as resources `spf://guide/<NAME>` and prompts)
- `physics_experiment` (compiled C++ core + independent oracle)
- `physics_predict`
- `physics_test` (allowlisted suites only, including `representation_prototype` for SPF-REP-1)
- `physics_benchmark`
- `physics_replay`
- `physics_snapshot` (thermal snapshot v1 contract create/restore/replay + independent checksum verify + optional signed-energy continuation; NaN/Inf sentinel strings accepted for structured error parity; MCP addition)
- `material_property_evaluate` / `material_property_list` (SPF-MATERIAL-FUNCTIONS-1; MCP additions)
- `physics_test` allowlisted suites now also include `sph_reference` (SPF-SPH-REFERENCE-1 8-case corpus; production SPH stepping OFF)

Current tool count: **21** (the original 18 baseline tools remain present; three tools were added for the new verified contracts).

Not implemented as stubs (intentionally absent): `physics_inspect_matter`, `physics_inspect_support` live backends; they are listed in `SPF-NEXT.md`.

## Safety
- Read-only knowledge/catalog calls plus isolated computations inside SPF.
- No arbitrary shell command tool, no unrestricted filesystem tool, no writes to source Sangius Terra.
- Experiments accept only numeric material parameters and allowlisted C++ core arguments.
