# Sangius Physics Framework (SPF) 0.1.0

Independent physics toolkit derived from the committed snapshot `de595b56` of Sangius Terra.

SPF is a **working, extensible foundation**, not just copied files or documentation:
- **Material catalog**: full committed `materials.csv` (5286 rows, sha256 `4d1e1bbb...`), search/filter/inspect/pagination via Python library, CLI, MCP and UE plugin source bridge.
- **Material Capability System**: computes independent DATA / IMPLEMENTATION / VERIFICATION / AVAILABILITY dimensions per material × process × representation × environment from real catalog data, contracts, evidence registry and blockers.
- **Knowledge base**: machine-readable contracts, evidence (historical vs current separated), known physical/numerical/engine/performance/representation limitations and unverified hypotheses.
- **Standalone C++17 vertical slice**: adapted Sangius Terra `MaterialProfile` enthalpy/phase algorithm (`Core/`), CMake build, C++ tests, CLI `spf-core`, and 9 real runnable experiments across Copper, Granite, Quartz, Water, including single-phase, fusion and boiling plateaus; each experiment checked by an independent double-precision Python oracle.
- **MCP server** (`MCP/Server/server.py`, official `mcp` Python SDK, stdio) with mandatory tools + real allowlisted `physics_experiment`/predict/test/benchmark/replay; verified with a real raw protocol sequence and official SDK client.
- **Unreal Engine 5.8 plugin source** (`Unreal/Plugins/SangiusPhysics/`): catalog-only runtime + editor module skeleton. Status in `SPF-STATUS.md` (honest: SOURCE_CREATED; not runtime verified).
- **Research preservation**: `Reference/` (unchanged committed source/tests/docs/data at `de595b56`), `HistoricalResearch/` (TERRALAB audit, Qwen skills, orchestrator reports) with separate provenance; source repo was read-only and never modified.
- **External technology registry (SPF-EXTERNAL-TECH-1)**: `EXTERNAL-TECH-REGISTRY.json` + 7 comparison/design documents covering SOFA, Genesis, AGX, PySPH, DualSPHysics, COMSOL, MOOSE, Newton, Noita; read-only MCP tools `physics_reference_search` / `physics_reference_inspect`; no external code/data copied. Independent C++17 prototype **SPF-REP-1** (stable Matter ID + representation mapping + physical residency/budget/dirty-volume policy) with independent Python oracle.

## Quick start

```powershell
# Build standalone C++ core
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1

# Run all SPF tests
python -m unittest discover -s Tests -v

# CLI examples
python CLI/spf.py describe
python CLI/spf.py material search --query Water --limit 5
python CLI/spf.py material inspect Copper
python CLI/spf.py capabilities --material Water --process sph_fluid_stepping
python CLI/spf.py validate --material Copper --process thermal_single_phase_heating --mass 1 --t0 300 --heat 44450
python CLI/spf.py experiment list
python CLI/spf.py experiment run thermal_water_fusion_partial
python CLI/spf.py reference search --query representation
python CLI/spf.py reference inspect sofa
python CLI/spf.py representation
```

## MCP server

Requires `mcp==1.30.0`:
```powershell
python -m pip install -r MCP/Server/requirements.txt
python MCP/Server/server.py
```
OpenCode local config example: `MCP/OpenCode/opencode.example.json`. No credentials, no paid service, no global config changes. Logs go to stderr; stdout is protocol-only.

Main tools: `physics_describe`, `physics_get_guide`, `material_search`, `material_inspect`, `material_capabilities`, `physics_validate`, `physics_get_contract`, `physics_evidence`, `physics_known_issues`, `physics_list_experiments`, `physics_source_status`, `physics_reference_search`, `physics_reference_inspect`, `physics_experiment`, `physics_predict`, `physics_test`, `physics_benchmark`, `physics_replay`.

## Layout

| Path | Purpose |
|---|---|
| `Reference/` | Unchanged committed snapshot at `de595b56` (source, tests, docs/contracts/gates, configs, Monolith docs/MCP reference; no images/binaries/assets) |
| `Core/` | Standalone CMake C++17 thermal core, C++ tests, CLI, and Python `spf` package |
| `Data/` | Single-source material catalog + schema/metadata, physical constants, knowledge JSON, 14 agent guides |
| `MCP/` | Python stdio MCP server, requirements, OpenCode example config |
| `CLI/` | Human CLI over the same Python access layer/C++ binary |
| `Tests/` | Catalog, capability honesty, knowledge, oracle/experiments, MCP raw + SDK protocol tests |
| `Tools/` | Reproducible build, copy, verification, manifest/provenance scripts |
| `Evidence/` | Actual test logs, oracle report, MCP transcript, isolation/source checks, plugin status |
| `HistoricalResearch/` | Historical audit/Qwen reports with separate provenance and classification |
| `EXTERNAL-TECH-REGISTRY.json` + root `SPF-*.md`/`EXTERNAL-TECH-COMPARISON.md` | External technology research, comparison, representation/coupling/residency/SPH/material/adaptivity designs |
| `Unreal/` | Independent UE 5.8 plugin source + minimal separate test project (not linked to Sangius Terra) |
| `Integration/` | Unreal/Chaos responsibility boundary documentation |
| `SPF-STATUS.md`, `SPF-NEXT.md`, `CHANGELOG.md`, `AGENTS.md` | Status, next gate, changelog, compact agent rules |

## Honest boundaries (read before using)
- Only the lumped thermal material state is adapted and verified in SPF core (`CORE_VERIFIED`). Not UE runtime verified.
- SPF-REP-1 is an isolated representation/residency policy prototype (`PROTOTYPED`), not a physics solver and not UE/Chaos runtime verification; Chaos collider-swap wake remains an engine-level risk.
- External technology statuses are registry declarations, not automatic adoption: no external code/data copied, no commercial SDK connected, LGPL/BSD/Apache obligations recorded.
- SPH production stepping is disabled; `SPH-PRESSURE-SI-1` is BLOCKED; known-red REST tests remain.
- `TERRAIN-SUPPORT-1` is BLOCKED after two failed collider-swap attempts; candidates A1/A2/B are unaccepted hypotheses.
- SPF does not replace Unreal/Chaos contacts, rigid dynamics, rendering or native sleep/wake.
- This bootstrap does not implement a volumetric planet, general collective matter, general persistence, fields solver, SLICE/fracture solver in SPF core, or the UE Editor panel.
- Source repository `C:/Users/Hasee/Desktop/projekt/Game` is strictly READ-ONLY for SPF.

See `Data/Guides/START_HERE.md` and `SPF-STATUS.md`.
