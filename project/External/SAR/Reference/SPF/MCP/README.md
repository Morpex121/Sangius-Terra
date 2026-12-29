# SPF MCP Server

Local Python stdio MCP server implementing the official `mcp` Python SDK (`mcp==1.30.0`).

## Install
```
python -m pip install -r MCP/Server/requirements.txt
```
The server uses no paid service, no network calls, and no credentials.

## Run
```
python MCP/Server/server.py
```
Protocol JSON-RPC uses stdout; logs/diagnostics go to stderr. Stop by closing stdin / sending EOF.

## OpenCode local config
Copy the block from `MCP/OpenCode/opencode.example.json` into your project-local config (not global config):
```
{
  "mcp": {
    "servers": {
      "sangius-physics": {
        "type": "local",
        "command": ["python", "C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/MCP/Server/server.py"],
        "cwd": "C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework"
      }
    }
  }
}
```
No credentials or tokens are included. Do not modify the global OpenCode config.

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

Not implemented as stubs (intentionally absent): `physics_inspect_matter`, `physics_inspect_support` live backends; they are listed in `SPF-NEXT.md`.

## Safety
- Read-only knowledge/catalog calls plus isolated computations inside SPF.
- No arbitrary shell command tool, no unrestricted filesystem tool, no writes to source Sangius Terra.
- Experiments accept only numeric material parameters and allowlisted C++ core arguments.
