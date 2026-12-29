# SPF Architecture Overview

The detailed agent-facing contracts live in `Data/Guides/` and `Data/Knowledge/contracts.json`. This file maps implementation paths to responsibilities.

## Working SPF bootstrap implementation
```
Data/Materials/materials.csv  (canonical source, byte-identical to Terra de595b56)
        |
        +-- Core/src/MaterialCsv.cpp (C++ row reader + source fallback mapping)
        |        |
        |        +-- Core/src/ThermalMaterial.cpp (adapted MaterialProfile enthalpy/phase formulas)
        |                 |
        |                 +-- Core/cli/main.cpp -> Core/bin/spf-core.exe (JSON experiment/self-test)
        |
        +-- Core/python/spf/catalog.py (search/filter/inspect/pagination)
                 +-- capabilities.py (data x implementation x verification x availability matrix)
                 +-- knowledge.py (contracts/evidence/issues/guides/source status/describe)
                 +-- experiments.py (allowlisted C++ backend invocation + oracle comparison)
                 +-- oracle.py (independent double-precision verification only)
                          |
                          +-- CLI/spf.py
                          +-- MCP/Server/server.py (stdio MCP)
                          +-- Unreal/Plugins/SangiusPhysics/... (catalog-only runtime loader, source)
```
`Reference/` is intentionally outside the Core build: it contains the unchanged original source/tests/docs for provenance and porting study, not duplicate compiled subsystems.

## Authority and boundaries
- SPF owns material data, material state, thermal/phase laws and contracts, fields, adaptive representation contracts, geometry transforms and persistence contracts.
- Unreal/Chaos owns native contacts, collisions, friction, supported rigid dynamics, physics scene, rendering, animation, Niagara, audio and native sleep/wake.
- `Integration/Unreal` documents the boundary; `Integration/Chaos` summarizes the observed collider-swap wake finding and candidate status.
- `Data/Knowledge/known_issues.json` records physical/numerical/engine/performance/representation limits and unverified hypotheses as separate categories.

## Status truth
`SPF-STATUS.md` is the current honest acceptance snapshot. Historical Terra evidence (`Reference/...` and `Data/Knowledge/evidence.json` `HISTORICAL_TERRA_RESULT`) is never treated as SPF verification; current results are `CURRENT_SPF_RESULT` entries backed by files in `Evidence/`.
