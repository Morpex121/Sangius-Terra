# SAR Development Guide

## Build / test commands

```
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1
python -m unittest discover -s Tests -v
python Tools/verify_all.py
python CLI/sar.py test --suite all
```

## Layout

- `Core/include/sar`, `Core/src`, `Core/cli`, `Core/tests`: C++17 standalone Core + CLI + tests. No UE/GPU/Python dependency in Core.
- `Core/python/sar`: CLI/MCP access layer, independent Python oracle, knowledge, safe trace validation.
- `CLI/sar.py`: standalone CLI (works without MCP).
- `MCP/Server/server.py`: local stdio MCP server (`mcp==1.30.0`), OpenCode example in `MCP/OpenCode/`.
- `Data/Knowledge`, `Data/Guides`, `Data/Traces`, `Data/Profiles`.
- `Reference/Game`, `Reference/SPF`, `HistoricalResearch`: committed read-only snapshots + hashes; never auto-included in Core.
- `Evidence`: generated run evidence (tests, oracle, benchmark, replay, scenarios, manifest check).
- `Unreal`: source skeleton only (not built in bootstrap).

## Rules

1. Original `Game` and `SPF` repos are READ-ONLY. Only `git show/ls-tree/rev-parse/status` and file reads. Never write/checkout/reset/snapshot them or modify configs.
2. No second physics engine/solver or Chaos sleep/merge logic. Physical caps/support are read-only for SAR.
3. Do not weaken asserts/tests to get green. Keep DATA/IMPLEMENTED/VERIFIED/AVAILABLE separate.
4. Synthetic mock/trace results must be labelled SYNTHETIC and never presented as UE FPS or real savings.
5. New dependencies require license/commit pin + notices; Core stays standard library only unless justified.
6. Do not add arbitrary shell/path tools to MCP; keep trace allowlist and bounded sizes.
7. Snapshot updates from sources are explicit owner-approved acts; never silently sync `Reference/`.
8. ANTI-LOOP: two failed attempts of one cause -> record evidence and stop.
9. One writer per repository; historical PASS is not current runtime PASS.
