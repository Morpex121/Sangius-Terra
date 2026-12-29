# Sangius Adaptive Runtime (SAR) MCP server

Local Python stdio MCP server using the official `mcp` Python SDK (`mcp==1.30.0`).
Protocol stdout is JSON-RPC only; diagnostics go to stderr. No credentials, no network calls,
no arbitrary shell or filesystem tools, no runtime control of Unreal or original repositories.

## Install / run

Local environment (gitignored, separate from system site installation):
```
python -m venv .venv --system-site-packages
.venv\Scripts\python.exe -m pip install -r MCP/Server/requirements.txt
.venv\Scripts\python.exe MCP/Server/server.py
```
or simply (when mcp==1.30.0 is already installed):
```
python -m pip install -r MCP/Server/requirements.txt
python MCP/Server/server.py
```


Stop by closing stdin / EOF. Build the C++ core first: `powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1`.

## OpenCode local config

Copy the block in `MCP/OpenCode/opencode.example.json` into a project-local config only.
Do not edit global OpenCode config or other active sessions. OpenCode live agent loading is
`CLIENT_AGENT_UNVERIFIED`; raw protocol and official MCP SDK client are verified by tests.

## Verified SAR-UE-SHADOW-1 client evidence

- All 17 tools verified via official SDK client (valid results + structured refusals): `Evidence/mcp-all-tools.json`.
- Real independent OpenCode Desktop CLI v2.4.5 `--standalone` session `ses_d849490ddffeIfoLRivzOlTtdI` with project-local `opencode.json` in an isolated temp session dir and repository `.venv`: 8 tool calls, parsed final JSON (17 tools, contracts, trace D/F/G, scheduler E/I/J checks, replay K identical, UE limitations). Evidence/redacted transcript: `Evidence/opencode-client.json`, `Evidence/opencode-session.jsonl`; global config/credentials untouched.
- Pinned lockfile: `MCP/Server/requirements.lock.txt`; exact local config: `MCP/OpenCode/opencode.json`. GUI/desktop session not claimed.

## Tools

- `simload_describe`, `simload_get_contract`, `simload_list_profiles`, `simload_inspect_profile`
- `simload_reference_search`, `simload_reference_inspect`
- `simload_list_actuators`
- `simload_analyze_trace`, `simload_simulate`, `simload_replay`
- `simload_test` (allowlisted suites `core`, `oracle`, `all`)
- `simload_benchmark`
- `simload_evidence`, `simload_known_issues`, `simload_source_status`
- `simload_get_guide`, `simload_list_experiments`

## Safety boundaries

- Traces must be `.csv` inside `Data/Traces`, bounded to 5 MB / 200,000 rows; arbitrary paths are refused.
- Profiles and test suites are allowlisted.
- SIMULATE/REPLAY run the real compiled C++ backend; standalone outputs are synthetic model traces, not UE/RHI evidence.
- Historical snapshots under `Reference/` and `HistoricalResearch/` are read-only historical references.
