# SPF-STATUS — SPF-BOOTSTRAP-1 + SPF-EXTERNAL-TECH-1 (2026-12-15)

Source snapshot: Sangius Terra commit `de595b56cc575e41d6549271fbfd3178204b9417` (read-only).
SPF version: `0.1.0`. Full acceptance is **PARTIAL**: priorities 1–3 are working; priority 4 UE plugin source is created but not compiled/loaded/runtime verified (see below).

| Area | Status | Evidence |
|---|---|---|
| Source isolation / copy | DONE | `Evidence/reference-copy.json`, `Evidence/isolation-check.json` (no hardlinks/symlinks; source only read) |
| Source reproducibility | DONE | `Reference/` 898 files exact git blobs; `SOURCE-MANIFEST.json`; `Tools/verify_reference.py` |
| Catalog integrity | VERIFIED | 5286 rows, sha256 `4d1e1bbb...`, `Evidence/catalog-integrity.json`, `Tests/test_catalog.py` |
| Material query/inspect/pagination | WORKING | `Core/python/spf/catalog.py`, `CLI/spf.py`, MCP `material_search/inspect` |
| Capability honesty | WORKING/VERIFIED | computed matrix; tested Water/Copper/Granite/Acacia; `Tests/test_capabilities.py` |
| Knowledge base (contracts/evidence/issues) | WORKING/VERIFIED | `Data/Knowledge/*.json`; `Tests/test_knowledge.py` |
| MCP server + protocol | WORKING/VERIFIED | Python `mcp==1.30.0`; raw protocol transcript `Evidence/mcp-protocol.json`; official SDK client test; 18 tools (incl. reference search/inspect) |
| Agent onboarding | WORKING/VERIFIED | 14 guides via tool/resources/prompts; `physics_describe`; guide map |
| C++ standalone vertical slice | BUILT + CORE_VERIFIED | `Core/bin/spf-core.exe`, `spf_core_tests.exe`; CMake Release MSVC; tests pass |
| Real physical experiments + oracle | VERIFIED | 9 registered experiments vs independent double oracle; `Evidence/oracle-experiments.json` |
| Unreal 5.8 plugin source | **SOURCE_CREATED** | `Unreal/Plugins/SangiusPhysics/`; catalog-only runtime + editor skeleton; `Evidence/ue-plugin.json` |
| Plugin compiled | **NO — BLOCKED_BY_RUNNING_EDITOR** | `Tools/build_ue_plugin.ps1` returned exit 11: active `LiveCodingConsole:3008, UnrealEditor:14176` from another session; no conflicting build launched |
| Plugin loaded | NO | requires COMPILED first |
| Plugin runtime verified | NO | no runtime/automation test in bootstrap |
| UE Editor panel (Sangius Physics Lab) | NOT IMPLEMENTED | future scope |
| External technology registry | WORKING/VERIFIED | `EXTERNAL-TECH-REGISTRY.json` (9 techs, licenses/commits); `Tests/test_references.py`; `Evidence/external-tech-research.json` |
| MCP reference tools | WORKING/VERIFIED | `physics_reference_search`, `physics_reference_inspect`; raw/SDK protocol evidence `Evidence/mcp-protocol.json` |
| Representative research docs | DONE | `EXTERNAL-TECH-COMPARISON.md`, `SPF-REPRESENTATION-MAPPING.md`, `SPF-SOLVER-COUPLING.md`, `SPF-PHYSICAL-RESIDENCY.md`, `SPF-SPH-REFERENCE-PLAN.md`, `SPF-MATERIAL-FUNCTIONS.md`, `SPF-ADAPTIVE-INDICATORS.md` |
| SPF-REP-1 prototype (representation mapping/residency/dirty volumes) | **PROTOTYPED** (isolated C++ policy, 8/8 checks + independent oracle) | `Evidence/representation-prototype.json`, `Evidence/representation-prototype-tests.txt`, `Core/src/RepresentationMapping.cpp`, `Tests/test_representation_prototype.py` |
| SPF-REP-1 UE/Chaos runtime verification | NOT DONE / NOT CLAIMED | policy prototype only; Chaos collider-swap wake remains engine-level risk; A1 unverified |
| Verification suite (SPF-EXTERNAL-TECH-1) | PASS | `Evidence/verify-all-summary.json`; 57 Python tests OK; C++ thermal 16/16 + representation 8/8; `Evidence/representation-prototype.json` |

## Acceptance checklist (A–K)
- A SOURCE ISOLATION — PASS (read-only copy; verify script checks target files not symlinks/hardlinks and source status only read).
- B SOURCE REPRODUCIBILITY — PASS (committed `de595b56` blobs; research provenance separate).
- C CATALOG INTEGRITY — PASS (hash + shared row set; independent CSV vs loader).
- D MATERIAL QUERY — PASS (search/filter/inspect/pagination tests).
- E CAPABILITY HONESTY — PASS (Water SPH blocked; Copper boiling missing t_boil blocked; Granite nonmetal matrix; conditional phases).
- F KNOWLEDGE INTEGRITY — PASS (categories; historical vs current; blockers vs candidates).
- G MCP TRANSPORT — PASS (initialize/tools/list/tools/call clean EOF exit code 0; raw + SDK client).
- H AGENT ONBOARDING — PASS (physics_describe + guide + materials + validation reasons).
- I PHYSICAL EXPERIMENT — PASS (C++ algorithm + independent oracle + CLI + MCP).
- J UNREAL PLUGIN — **PARTIAL / SOURCE_CREATED only**; compilation blocked by running editor process; not loaded/runtime verified.
- K REGRESSION SAFETY — PASS (original tests/docs/gates copied unchanged in Reference; tests/asserts not weakened; blockers preserved).

## Known blockers preserved
- SPH-PRESSURE-SI-1 BLOCKED; next gate SPH-PRESSURE-ENERGY-1; open CFL/RESOLUTION/REST; known-red: LakeSleepReturnsMass, SphLedgerThawLatticeStep, SphSleepFullPath; production SPH stepping disabled.
- CHAOS-COLLIDER-SWAP-WAKE observed; TERRAIN-SUPPORT-1 BLOCKED after 2 attempts; 6/8 support tests; transient 41/40; candidates A1/A2/B unaccepted.
- LAKE-CONTACT-TUNNEL-1 unisolated; CCD not proven.
- REST-THERMAL scope homogeneous single-phase water; PERSISTENCE AM-02 copper only; COLLECTIVE-MATTER unproven; AM-03B paused.
- SPF core does not implement SPH, fields, conduction/combustion, SLICE/fracture, terrain support, persistence, adaptive governor, UE runtime bridge or editor panel.
- SPF-EXTERNAL-TECH-1: no external code/data copied, no commercial SDK connected, no GPL/LGPL code used; SPF-REP-1 is a standalone policy prototype, not a physics solver or UE/Chaos adapter; same UE plugin status (SOURCE_CREATED, compilation blocked by active external UnrealEditor/LiveCodingConsole).
