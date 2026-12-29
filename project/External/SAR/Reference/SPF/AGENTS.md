# SPF AGENTS.md — compact rules for AI agents

SPF = Sangius Physics Framework, root `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework`.
Current status: read `SPF-STATUS.md` and `SPF-NEXT.md`. Onboarding: MCP `physics_describe` + `physics_get_guide(name="START_HERE")` or `Data/Guides/*.md`.

## Iron rules
1. **Original Sangius Terra repo is READ-ONLY**: `C:/Users/Hasee/Desktop/projekt/Game`. Allowed: read files, `git log/show/ls-tree/cat-file/status/rev-parse`. Forbidden: writes, commits, checkout/reset/clean/stash, snapshot, moving files, modifying configs, hardlinks/symlinks to original files. Never attach SPF plugin to original game.
2. **Honesty over green**: keep data/implementation/verification/availability independent. Never transfer historical Terra PASS to SPF without re-run. Never turn NOT_IMPLEMENTED/BLOCKED into AVAILABLE. Never return fabricated PASS from `physics_validate`.
3. **Do not change physical formulas during migration.** Separate migration from defect fixes. Record local modifications in `SOURCE-MANIFEST.json`/`source_migration.json`.
4. **No second solver / second mass-energy source** for a body. Unreal/Chaos owns contacts/rigid dynamics/rendering/sleep-wake; SPF owns material state/laws/contracts/geometry transforms/persistence.
5. **No stubs pretending to execute physics.** MCP optional tools only when real backend exists. Blocked SPH/terrain algorithms stay blocked and production SPH stepping stays off.
6. **No secrets/credentials/caches/UE assets** in repo. No arbitrary shell/filesystem tools via MCP. No hidden background processes. Do not run conflicting UE builds; if editor/build running, record blocker (exit 11) and do not interfere.
7. **ANTI-LOOP**: two failed attempts of one cause -> record both, stop, write blocker. No third variation.
8. **Do not weaken tests/asserts** to make green. Preserve original tests in `Reference/`; current evidence lives in `Evidence/`.

## Working commands
```powershell
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1
python -m unittest discover -s Tests -v
python Tools/verify_all.py
python CLI/spf.py describe
python MCP/Server/server.py
```
UE plugin build (only if no UnrealEditor/UBT/LiveCoding process):
```powershell
powershell -ExecutionPolicy Bypass -File Tools/build_ue_plugin.ps1
```

## Where to look
- Material data: `Data/Materials/materials.csv` (single source), schema `schema.json`, metadata `catalog-metadata.json`.
- Catalog/query Python: `Core/python/spf/` (`catalog.py`, `capabilities.py`, `knowledge.py`, `oracle.py`, `experiments.py`).
- Thermal C++ core: `Core/include/spf/ThermalMaterial.h`, `Core/src/ThermalMaterial.cpp`, `Core/src/MaterialCsv.cpp`, `Core/cli/main.cpp`, `Core/tests/test_thermal.cpp`.
- Knowledge/contracts/evidence/issues/experiments: `Data/Knowledge/*.json`.
- Guides: `Data/Guides/*.md` (also MCP resources/prompts/tool).
- MCP: `MCP/Server/server.py`; OpenCode example `MCP/OpenCode/opencode.example.json`.
- External technology registry: `EXTERNAL-TECH-REGISTRY.json`, `EXTERNAL-TECH-COMPARISON.md`, `SPF-REPRESENTATION-MAPPING.md`, `SPF-SOLVER-COUPLING.md`, `SPF-PHYSICAL-RESIDENCY.md`, `SPF-SPH-REFERENCE-PLAN.md`, `SPF-MATERIAL-FUNCTIONS.md`, `SPF-ADAPTIVE-INDICATORS.md`; MCP `physics_reference_search` / `physics_reference_inspect`.
- SPF-REP-1 prototype: `Core/include/spf/RepresentationMapping.h`, `Core/src/RepresentationMapping.cpp`, `Core/tests/test_representation.cpp`, `Core/python/spf/representation.py`; policy only, not UE/Chaos verified.
- Unreal plugin: `Unreal/Plugins/SangiusPhysics/`; test project `Unreal/SangiusPhysicsTest.uproject`; boundary doc `Integration/Unreal/README.md`.
- Provenance: `SOURCE-MANIFEST.json`, `Evidence/reference-copy.json`, `Evidence/isolation-baseline.json`, `Evidence/source-check.json`.

## Current blocker snapshot
- SPH: `SPH-PRESSURE-SI-1` BLOCKED; next gate `SPH-PRESSURE-ENERGY-1`; CFL/resolution/REST open; known-red: `Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`, `Game.Water.SphSleepFullPath`.
- Chaos finding: collider swap wakes dormant body in tested fixture; both orders failed; candidates A1/A2/B unaccepted.
- Terrain support: `TERRAIN-SUPPORT-1` BLOCKED (6/8 support tests; transient 41/40; limits project-specific), `LAKE-CONTACT-TUNNEL-1` blocked/unisolated.
- SPF core working: catalog + lumped thermal enthalpy/phase (single-phase, fusion, boiling) + isolated SPF-REP-1 representation/residency policy prototype only; all other subsystems reference-only/blocked. External tech reuse requires license/owner review; no commercial SDK or external code copied.
