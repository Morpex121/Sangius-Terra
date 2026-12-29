# DEVELOPMENT_GUIDE

Repository layout:
- `Reference/`: untouched committed snapshot from Sangius Terra `de595b56` (source, tests, docs/contracts/gates; no images/binaries).
- `Core/`: standalone C++17 thermal core (adapted MaterialProfile algorithm), CMake, C++ tests, CLI, Python `spf` package.
- `Data/`: material catalog (single source), schema, physical constants, knowledge JSON, guides.
- `MCP/Server/`: Python stdio MCP server (`mcp` SDK) importing `Core/python/spf`.
- `CLI/spf.py`: human CLI using the same Python package/C++ binary.
- `Tests/`: Python tests (catalog, capabilities, knowledge, oracle, MCP protocol).
- `Tools/`: copy/isolation/verification scripts; `Evidence/`: real outputs; `HistoricalResearch/`: audit/Qwen/orchestrator research.
- `EXTERNAL-TECH-REGISTRY.json` + root docs (`EXTERNAL-TECH-COMPARISON.md`, `SPF-REPRESENTATION-MAPPING.md`, `SPF-SOLVER-COUPLING.md`, `SPF-PHYSICAL-RESIDENCY.md`, `SPF-SPH-REFERENCE-PLAN.md`, `SPF-MATERIAL-FUNCTIONS.md`, `SPF-ADAPTIVE-INDICATORS.md`): external research/licences/adaptation designs; no external code copied.
- `Core/include/spf/RepresentationMapping.h`, `Core/src/RepresentationMapping.cpp`: isolated SPF-REP-1 representation/residency policy prototype (C++).

Build core:
```
powershell -File Tools/build_core.ps1
```
Run tests:
```
python -m unittest discover -s Tests -v
```
Run CLI:
```
python CLI/spf.py describe
python CLI/spf.py reference search --query representation
python CLI/spf.py representation
```
Run MCP stdio server:
```
python MCP/Server/server.py
```
OpenCode local config example: `MCP/OpenCode/opencode.example.json`.

Rules:
- Source repo `C:/Users/Hasee/Desktop/projekt/Game` is READ-ONLY. Only `git ls-tree/cat-file/rev-parse/status/log` reads allowed; never snapshot/commit/checkout/clean/stash there.
- Do not copy secrets/credentials/caches/assets; do not create hardlinks/symlinks to original files.
- Do not change physical formulas during migration; separate migration from defect fixes.
- Keep capability/evidence/status honest; add current SPF evidence for every newly verified module.
- No arbitrary shell/filesystem access via MCP; allowlist backend operations.
- Run UE builds only when no conflicting editor/build process exists; never connect SPF plugin to original Sangius Terra project in this bootstrap.
