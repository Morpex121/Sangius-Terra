# START_HERE — Sangius Physics Framework (SPF) 0.1.0

SPF is an independent physics toolkit derived from the committed snapshot `de595b56` of Sangius Terra.
It is **not** a replacement for Unreal Engine or Chaos. SPF owns material data/laws/state, thermal state, fields, adaptive representations and persistence contracts; Chaos owns native contacts, collisions, friction, supported rigid dynamics, physics scene, rendering, animation, audio and native sleep/wake.

## What works in this bootstrap
- Full committed material catalog: 5286 rows, exact copy (`Data/Materials/materials.csv`, sha256 `4d1e1bbb...` in `Data/Materials/catalog-metadata.json`).
- Catalog search/inspect/filter/pagination with machine-readable schema.
- Capability matrix computed from data + implementation + verification + known blockers (independent dimensions).
- Knowledge/contracts/evidence/known-issues registry, including blocked SPH and Chaos collider-swap findings.
- Standalone C++17 vertical slice: adapted `MaterialProfile` enthalpy/phase algorithm (`Core/`), built with CMake, CLI `spf-core`, real experiments + independent Python oracle.
- MCP server (Python, stdio) exposing mandatory tools plus real allowlisted experiment/test/predict/benchmark/replay tools.
- UE plugin source skeleton (honest status in `SPF-STATUS.md`; not runtime verified unless stated there).

## First agent flow (use ordinary MCP tools if resources/prompts are not auto-loaded)
1. Call `physics_describe` — architecture, version, source commit, subsystems, environments, blockers, guide map.
2. Call `physics_get_guide` with `START_HERE` (or any guide name).
3. Call `material_search` / `material_inspect` — e.g. `Copper`, `Water`, `Granite`.
4. Call `material_capabilities` — see what the material can physically do, in which representation/environment.
5. Call `physics_validate` before proposing an operation — it refuses fake PASS and explains blockers/missing data.
6. Call `physics_list_experiments`, then `physics_experiment` or CLI for a real calculation.
7. Call `physics_known_issues`, `physics_get_contract`, `physics_evidence` before relying on a feature.
8. Call `physics_source_status` for provenance/migration/divergences.
9. Call `physics_reference_search` / `physics_reference_inspect` for external technology research, licenses and SPF adaptation status.
10. Run `physics_test(suite='representation_prototype')` or CLI `python CLI/spf.py representation` to verify isolated SPF-REP-1 policy prototype.

## Hard boundaries
- Historical Terra PASS is **not** current SPF verification.
- SPH production stepping is disabled; SPH-PRESSURE-SI-1 BLOCKED; known-red REST tests remain.
- TERRAIN-SUPPORT-1 is BLOCKED after two failed swap attempts; candidate A1/A2/B are not contracts.
- Only the lumped thermal material state is adapted and verified in SPF core right now.
- Do not modify the original Sangius Terra repository from SPF; it is READ-ONLY.

## CLI quick start
```
python CLI/spf.py describe
python CLI/spf.py material search --query Water --limit 5
python CLI/spf.py material inspect Copper
python CLI/spf.py capabilities --material Water
python CLI/spf.py experiment list
python CLI/spf.py experiment run thermal_water_fusion_partial
python CLI/spf.py experiment raw --material Copper --mass 1 --t0 300 --heat 44450
```
