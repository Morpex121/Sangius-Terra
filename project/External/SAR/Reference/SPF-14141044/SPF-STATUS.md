# SPF-STATUS — SPF-CLIENT-1 + CORE-EXPANSION (2026-12-16)

Source snapshot: Sangius Terra commit `de595b56cc575e41d6549271fbfd3178204b9417` (read-only; parallel agents may move original HEAD).
SPF version: `0.1.0`. Combined verification suite **PASS**; the wider SPF programme is **PARTIAL** because production SPH/REST/fields/terrain/persistence and UE physics bridges remain blocked or unimplemented. UE plugin is now compiled/loaded/runtime-verified for its **catalog-only** scope in an isolated test project.

| Area | Status | Evidence |
|---|---|---|
| Source isolation / copy | DONE | `Evidence/reference-copy.json`, `Evidence/isolation-check.json`; source only read |
| Source reproducibility | DONE | `Reference/` 898 files exact git blobs; `SOURCE-MANIFEST.json`; `Tools/verify_reference.py` |
| Catalog integrity | VERIFIED | 5286 rows, 38 columns, SHA-256 `4d1e1bbb...`; `Evidence/catalog-integrity.json` |
| Material query/inspect/pagination | WORKING | `Core/python/spf/catalog.py`, CLI, MCP `material_search/inspect` |
| Capability honesty | WORKING/VERIFIED | `Tests/test_capabilities.py`; Water SPH blocked, Copper missing t_boil blocked |
| MCP server + protocol | WORKING/VERIFIED | Python `mcp==1.30.0`; raw/SDK protocol evidence; **21 tools** (18 baseline preserved + 3 additive) |
| Real OpenCode client (SPF-CLIENT-1) | **VERIFIED (CLI)** | opencode-cli v2.4.5 `--standalone`; project-local `opencode.json`; independent `deepseek/deepseek-flash` session `ses_d85069e0fffeluTl2AY0K7rUU0`, 14 tool calls, `physics_describe` + `material_capabilities(Water)` → final JSON version 0.1.0, 18 baseline tools, SPH BLOCKED. `Evidence/opencode-client.json`, raw `Evidence/opencode-onboarding-session.jsonl`. Not a GUI session. |
| MCP isolated venv / reproducibility | DONE | `MCP/Server/.venv` (Python 3.14.7, gitignored), pinned `MCP/Server/requirements.lock.txt` (`mcp==1.30.0`), exact `MCP/OpenCode/opencode.json`; `Tests/test_client_config.py` |
| Thermal API edge audit | VERIFIED | `Tests/test_thermal_contract.py`: invalid mass/T/heat/NaN/Inf/huge heat, malformed CLI numbers, missing properties, partial/full fusion/boiling, cooling clamp ledger, roundtrip, unavailable backend |
| Thermal snapshot/replay contract (SPF-THERMAL-SNAPSHOT-1) | **IMPLEMENTED / CORE_VERIFIED** | C++ `snapshot` command + Python canonicalization/checksum oracle + MCP `physics_snapshot`/CLI `snapshot`; Model/State/Solver, material revision, inputs, energy ledger, FNV-1a64 checksum, replay metadata; `Evidence/thermal-snapshot.json` |
| Material property functions (SPF-MATERIAL-FUNCTIONS-1) | **IMPLEMENTED / CORE_VERIFIED** | C++ single evaluator + versioned JSON extension + independent Python oracle + CLI/MCP `material_property_evaluate`/`material_property_list`; 39/39 C++ checks; production catalog-derived only; synthetic families fixture-only; catalog untouched; `Evidence/material-functions.json` |
| Historical owner artifact provenance | REGISTERED | `HistoricalResearch/OwnerHistorical/Факты и технологии.txt` (77,358 B, SHA-256 `163952c0...`, UTF-8-sig, 1561 lines); `HistoricalResearch/OWNER-HISTORICAL-PROVENANCE.json`; manifest verified |
| External technology registry | EXPANDED / VERIFIED | `EXTERNAL-TECH-REGISTRY.json`: **26 technologies**, 11 categories incl. `visual`; 3 PROTOTYPED / 2 ADAPTATION_CANDIDATE / 21 REFERENCE_ONLY / 0 VERIFIED; no code copied; `Evidence/external-tech-research.json`; `Tests/test_references.py` |
| SPF-SPH-REFERENCE-1 benchmark corpus/oracles | **IMPLEMENTED / PASS (research-only)** | 8/8 cases, `Data/Reference/sph_reference_cases.json`, `Core/python/spf/sph_reference.py`, `Tests/test_sph_reference.py`; `Evidence/sph-reference.json`; production SPH stepping **OFF**, blockers preserved, no C++ SPH changes |
| Representation 3D / dormant / fairness research | **RESEARCH_ONLY / PASS** | `Core/python/spf/representation_3d.py`, `SPF-REPRESENTATION-3D-RESEARCH.md`, `Tests/test_representation_3d_research.py`, `Evidence/representation-3d-research.json`; no C++/UE integration |
| SPF-REP-1 2D policy prototype | PROTOTYPED | 8/8 C++ checks + independent Python oracle; `Evidence/representation-prototype.json`; UE/Chaos A1 still unverified |
| Unreal 5.8 plugin (catalog-only) | **COMPILED / LOADED / RUNTIME_VERIFIED** | Isolated `Unreal/SangiusPhysicsTest`; plugin DLLs built; `UnrealEditor-Cmd` loaded `SangiusPhysicsRuntime`+`SangiusPhysicsEditor`, both module-start logs present; automation `SangiusPhysics.Catalog.CanonicalCsvParity` Result={Success}, exit code 0, catalog rows=5286; `Evidence/ue-plugin.json`, `Evidence/ue-automation.json`, `Evidence/ue-build-attempts.json` |
| UE thermal/Chaos bridge / editor panel | NOT IMPLEMENTED | catalog-only loader/API; no solver bridge, no Chaos adapter, no Lab UI |
| C++ standalone tests | PASS | thermal 16/16, representation 8/8, property-functions 39/39; `Evidence/cpp-core-tests.json`, `Evidence/representation-prototype-tests.txt`, `Evidence/property-functions-tests.txt` |
| Python tests | PASS | 82 tests via `Tests/` (includes client config, thermal contract, material functions, SPH reference, 3D research); `Evidence/python-tests.log` |
| Full verify suite | PASS | `python Tools/verify_all.py`; `Evidence/verify-all-summary.json` |

## Known blockers preserved (unchanged)

- `SPH-PRESSURE-SI-1` **BLOCKED**; next physical gate `SPH-PRESSURE-ENERGY-1`; open CFL/resolution/energy issues; known-red `LakeSleepReturnsMass`, `SphLedgerThawLatticeStep`, `SphSleepFullPath`; production SPH stepping **OFF**.
- CHAOS-COLLIDER-SWAP-WAKE observed; `TERRAIN-SUPPORT-1` BLOCKED; candidates A1/A2/B unaccepted; SPF-REP-1 2D policy prototype is not UE/Chaos verification.
- `LAKE-CONTACT-TUNNEL-1` unisolated; CCD not proven.
- REST-THERMAL homogeneous single-phase water; PERSISTENCE AM-02 copper only; COLLECTIVE-MATTER unproven; AM-03B paused.
- SPF Core does not implement production SPH, fields, conduction/combustion, SLICE/fracture, terrain support, persistence, adaptive governor, or UE runtime physics bridge/editor panel.
- Registry: no external code/data copied, no commercial SDK connected, no GPL/LGPL code used; licenses recorded, not legal advice.
- Snapshot checksum (FNV-1a64) is change detection for declared float32 solver output, not cryptographic security or cross-platform bitwise determinism proof.
- Mixed-resolution Gaussian interface case measured ~4.6% density jump amplified by Tait gamma=7 to ~0.375*B pressure difference; reported honestly under a 0.50*B sanity bound, strict continuity remains future SPH formulation work.
- SPF-SPH-REFERENCE-1 dam-break is a reduced 1D vertical invariant/analytic-bounce case; full 2D reference-data validation is not claimed.

## Artifact index (new in this session)

- `MCP/OpenCode/opencode.json`, `MCP/Server/requirements.lock.txt`, `Evidence/opencode-client.json`, `Evidence/opencode-onboarding-session.jsonl`
- `Core/include/spf/PropertyFunctions.h`, `Core/src/PropertyFunctions.cpp`, `Core/tests/test_property_functions.cpp`, `Data/MaterialFunctions/property_functions.json`, `Core/python/spf/material_functions.py`, `Core/python/spf/material_functions_oracle.py`, `Tests/test_material_functions.py`
- `Data/Reference/sph_reference_cases.json`, `Core/python/spf/sph_reference.py`, `Tests/test_sph_reference.py`, `Evidence/sph-reference.json`
- `Core/python/spf/representation_3d.py`, `SPF-REPRESENTATION-3D-RESEARCH.md`, `Tests/test_representation_3d_research.py`, `Evidence/representation-3d-research.json`
- `Tests/test_thermal_contract.py`, `Tests/test_client_config.py`, `Evidence/thermal-snapshot.json`
- `Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusPhysicsAutomationTests.cpp`, `Evidence/ue-automation.json`, `Evidence/ue-build-attempts.json`, `Evidence/ue-plugin.json`
- `HistoricalResearch/OWNER-HISTORICAL-PROVENANCE.json`, `Evidence/material-functions.json`, `Evidence/verify-all-summary.json`
