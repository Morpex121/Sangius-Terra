# TerraLab Handoff — Integration Test Plan and Minimal Vertical Slice

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Rule:** no production enablement from this handoff; separate tests are not an end-to-end proof. The minimal vertical slice below is proven from native public API with separate tests for each boundary; unimplemented cross-model coupling is not claimed.

## Minimal vertical slice (proven locally at Gate C)

**Slice:** finite discharge-only source + translational reluctance E2 slider + existing verified Copper thermal sink heat staging + supported constant-C conduction graph step/snapshot/restart + closed ledger.

- **Native C++ public API proof:** `Integration/TerraLab/consumer/main.cpp` linked against installed `spf::core` in a clean directory (Release and Debug): `coupled_supported_step` -> `coupled_closed_ledger_copper_sink_staged_once` (Copper thermal cumulative heat staged once, ledger residual tolerance, compensation 0, terminal work not double counted), `snapshot_roundtrip_restore`, `restart_continuation_matches`, `restart_continuation_deterministic`, `conduction_constant_c_conservation`, `conduction_snapshot_roundtrip`, `conduction_replay_no_evolution`, plus typed refusals with unchanged state. 28/28 checks PASS per configuration.
- **What is proven separately vs end-to-end:** the coupled source+slider+Copper sink+snapshot is proven in one native stateful flow; the constant-C conduction transaction is proven separately as its own native flow; both are linked through the same public consumer/target, but there is **no implemented cross-model coupling** that feeds the coupled Copper sink temperature field into the constant-C conduction graph automatically. Caller must perform explicit temperature/geometry handoff at integration time; do not claim an automatic end-to-end thermal field coupling.
- **Negative controls:** corrupt/truncated/unknown-schema/oversized/malformed-edge snapshot refusals unchanged; negative terminal power/recharge refused unchanged; failed thermal sink atomic rollback; stale prepared token; conflict; stale revision; invalid edge snapshot; stateless vs stateful separation; ARS/LOD policy does not mutate physical state; magnetic cut state transfer refused.
- **Rollback:** SPF prepare/commit/abort local atomic publication; failed sink/ledger/constraint refusal leaves state unchanged; no partial publication; no silent energy compensation. Cross-system rollback protocol is proposed only (coordinator owner).

## Test layers (current Gate C)

| Layer | Command/evidence | Expected |
|---|---|---|
| Preflight baseline | `python Tools/run_spf_integration_readiness_gate_c_preflight.py` (already run; evidence `Evidence/spf-integration-readiness-gate-c-preflight.json`) | baseline `7b8a8d7...`; 254 Python tests; 403 unique native Release checks; Debug separate; Gate A/B audit; historical Evidence manifest 232 unchanged/0 changed/0 missing; 2 CRLF working-byte exceptions recorded |
| Public consumer clean build/run | clean dir configure/build Release+Debug against installed prefix; run consumer twice per config diff | build rc 0 both; 28/28 checks each; output bytes identical per config; no Python/CLI subprocess |
| Native scoped tests | `powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug`; run all 14 native test executables Release and Debug (Debug separate, never summed) | Release unique 403 baseline + 34 Gate C contract = 437 (if new count unchanged; exact recorded in evidence), Debug separate; all rc 0/ALL TESTS PASSED |
| Public facade/consumer bench | external consumer `spf-terralab-bench.exe <catalog>`; raw `Evidence/spf-integration-readiness-consumer-benchmark-raw.json` | warmup 5 repeats 30 single-thread; cases 1/10/100/1000 steps/cells/snapshots; conduction 1..10000 cells; raw_ms arrays length 30; labels/limits recorded |
| Sanitizers | isolated clang-cl ASan on Gate C contract TUs + consumer if supported; UBSan attempt exact reason if unavailable | ASan PASS scoped; UBSan PASS or NOT_RUN with exact reason; no full-suite/fuzzing claim |
| Full preserving verify_all | `python Tools/run_verify_all_preserving_evidence.py ...` with additive Gate C paths | `VERIFY_ALL_RC=0`, summary overall PASS; all pre-existing Evidence restored byte-identical; Python suite count recorded |
| Archive reproducibility | temp `GIT_INDEX_FILE` archive precommit tree; extract twice byte-compare offline; offline consumer build from extracted archive install | extract twice identical; offline consumer Release/Debug build+run PASS; JSON/manifest parse offline; archive hash computed after final commit externally (no self-referential hash in repo) |
| Handoff validation | `Tests/test_integration_readiness.py` + manifest validation script | required files present; manifest paths exist and sha256 match; capability labels allowed; acceptance C01-C16 all pass; preserved flags exact; no self-referential archive hash |

## Integration stages (ordered; see `CODEX-INTEGRATION-TASK.md` for full per-stage controls)

1. Clean consumer build from extracted archive/installed prefix.
2. Isolated UE adapter: unit conversion SI<->UE, coordinate/principal-axis/Chaos inertia oracle, public API only; owner slot required; no live Game attach.
3. SPF+AM ownership split; no second mass/energy source; material catalog authority pin; AM mixed resolution refused; production SPH stays OFF.
4. WMS snapshot/save/restart/rollback: durable envelope/provider; SPF snapshot as physical payload; eviction/restart replay semantics; blocker B1/C1/D1/D2/E1/F/PROV-1; no active WMS merge/opt-in without owner.
5. WGS materialization: plan -> material authority resolution -> staging -> WMS commit; water shape `BLOCKED_SHAPE_CONTRACT`; no v2.2/actuator; no real apply.
6. SAR/ARS/LOD advisory integration: advisory cost metadata only, no schema change/v2.2/actuator; ARS/LOD presentation must not mutate physical state; no distance-only culling/stored-energy drop.
7. Actual UE runtime and packaged acceptance: owner slot required; isolated UE build/PIE/RHI/packaging tests, real oracle readbacks, rollback; UE R1 PARTIAL not upgraded; no UE speedup/FPS claim.

Each stage requires negative controls, explicit rollback, owner slot and external blockers resolved; stages 2-7 are **NOT_RUN** in Gate C. No production integration or automatic physics gate is authorized after Gate C.

## Required owner slots and external blockers (summary)

- Independent fresh read-only review of exact Gate C candidate SHA: **PENDING** (owner/reviewer slot; not self-awarded).
- UE isolated adapter/runtime/packaged acceptance slot: required; Chaos inertia oracle open; UE R1 PARTIAL preserved.
- SAR owner decisions F-02, F-04, F-05, F-06, F-07, F-09, F-10, F-11, F-12, F-13 unresolved; no v2.2 publication/new pin/actuator.
- WMS owner blockers B1/C1/D1/D2/E1/F/PROV-1; WMS contract not ratified; no durable activation.
- WGS water shape contract `BLOCKED_SHAPE_CONTRACT`; catalog authority mismatch NOT RESOLVED; no production generation/apply.
- AM/SPH candidate pending owner/UE rebaseline; production SPH OFF; mixed resolution unsupported; REST/water blockers preserved.
- ARS representation contract not ratified; LOD cross-system contract not found (UNKNOWN/NOT_VERIFIED); no live integration.
- Python-only journal not native; verified-material native stateful conduction NOT_CLAIMED; prescribed external field closed REFUSED; ngspice/Magpylib not installed.
