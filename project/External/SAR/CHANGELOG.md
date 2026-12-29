# CHANGELOG

## 0.2.4 — SAR-SPF-AUDIT-REMEDIATION-1 (contract-only, local verified; 2026-12-16)

- Vendored exact pinned SPF-SAR-2.1 snapshot at SPF `433341086bc3736dafd903958c085bda9c60a774` (tag `spf-sar-contract-v2.1`): 61 byte-exact entries, schema/result schema/semantic spec (30 clauses)/50 fixtures/24 scenarios/trace matrix/migration packet; old v1.0/v2.0 retained immutable; `.gitattributes` `Data/SPFContract/** -text` byte preservation; historical SAR blob defect `c458...` recorded and fixed.
- New independent SPF-SAR-2.1 Python boundary/engine `Core/python/sar/spf_contract_v21.py` + checks `spf_contract_v21_checks.py`: strict UTF-8 JSON parser and safe-integer domain, real `jsonschema==4.26.0` Draft2020-12 validation, result schema + DECISION output validation, operation/message_type routing, trusted owner/authority/provider tables, full epoch/locality on all messages + epoch refresh/reissue, transaction binding/replay/conflict/notice_id, immutable terminal lifecycle, mandatory failed ACK support preservation, derived overcommit recompute/truthful actual reconcile, mandatory over-cap wire refusal, exact MEMORY/MB integer accounting.
- Public raw C++ bypass removed: `sar-core spf-v2-session` now refuses with `LEGACY_V2_SESSION_DISABLED` exit 2 before stdin/mutation; historical v2.0 test-only ledger isolated as explicit `spf-v2-session-legacy` / historical `sar.spf_contract_v2`; UE legacy shadow unchanged/disconnected.
- Local verification: 50/50 fixtures (14+/36-; 36 parsed/14 raw), legacy v1 defect 2 errors reproduced, 23/23 state-machine scenarios + D-14 conformance, D-01..D-14 remediation regressions 14/14, 8 deterministic seeded sequences PASS, C++ 23/23, Python 54/54; cross-repo audit PASS. Evidence: `Evidence/spf-adapter-v21*.json`, report `SPF-SAR-AUDIT-REMEDIATION-1-REPORT.md`.
- Flags: `SAR_REMEDIATION_VERIFIED_LOCAL=true`; **`SAR_SCHEMA_MATCH=false` not claimed**; `runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false`. MEMORY/MB accounting only; sequential in-process; offline trusted-context model only. Fresh independent audit next.

## 0.2.3 — SAR-ADAPTER-V2-MIGRATION-1 (contract-only, local verified; 2026-12-16) — SAR-ADAPTER-V2-MIGRATION-1 (contract-only, local verified; 2026-12-16)

- Canonical SPF-SAR-2.0 migrated at SAR boundary: vendored pinned SPF 68edae4 snapshot in `Data/SPFContract/**` (34 entries + provenance manifest + immutable legacy-v1 + pinned MIT `jsonschema==4.26.0` deps); legacy v1.0 2-error `NOT_MEASURED_UE` defect reproduced unchanged.
- New C++17 adapter/ledger `Core/include/sar/SpfContractV2.h`, `Core/src/SpfContractV2.cpp`, `Core/include/sar/JsonValue.h`, CLI `sar-core spf-v2-session`; Python wire boundary `Core/python/sar/spf_contract_v2.py` with real Draft 2020-12 validation, explicit version reject, canonical DECISION serialization/validation; CLI `spf-v2-scenario`/`spf-v2-check`.
- Legacy mock `SpfContract`/`SpfScenario`/`scenario-spf` isolated as LEGACY_TEST_ONLY historical regression (no fallback).
- Verified locally: 26/26 fixtures (10+/16−), legacy defect 2 errors reproduced, 14/14 canonical behavioral scenarios through real C++ adapter, 6/6 additional SAR regressions; C++ 23/23, Python 39/39; cross-repo read-only provenance PASS (pinned SPF blobs 34/34, SAR baseline blobs 10/10 at bbed321).
- Flags: local `SAR_V2_SCHEMA_VALIDATED=true`; **`SAR_SCHEMA_MATCH=false` not claimed**; `runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false`; SPF/Game unmodified by SAR; no UE run.
- Evidence: `Evidence/spf-adapter-v2.json`, `Evidence/spf-adapter-v2-cross-repo.json`, report `SPF-SAR-ADAPTER-V2-REPORT.md`; INC-001..INC-012 + 8 actions traced. Next: independent cross-repo verification/acceptance.

## 0.2.2 — SAR-UE-SHADOW-RHI-1 (PARTIAL blocked process conflict, 2026-12-16) — SAR-UE-SHADOW-RHI-1 (PARTIAL blocked process conflict, 2026-12-16)

- Real RHI OFF attempt `Tools/run_ue_shadow_rhi.ps1` returned RESULT=11 EDITOR_OR_BUILD_RUNNING due foreign original Game UnrealEditor PID 11856 + LiveCodingConsole PID 4128; no process stopped, no polling; SHADOW_RHI_VERIFIED=false, real RHI telemetry unresolved, overhead not measured.
- SPF recheck at HEAD 9d61d19: schema/fixture unchanged from pinned 2169cdc, no new schema published, schema_match=false; discrepancy packet `Data/Knowledge/spf-sar-discrepancy-packet.json` + test (+1 Python = 28).
- Updated SAR-STATUS/NEXT, Evidence/ue-shadow-status.json, known issues; compiled/loaded/NullRHI baseline preserved.

## 0.2.1 — SAR-UE-SHADOW-1 continuation (PARTIAL, 2026-12-16)

- UE compiled/loaded: independent SangiusAdaptiveRuntimeTest project built OK (in-scope fixes: Build.cs relative Core path; SpfScenario.cpp in shared Core adapter); NullRHI scoped automation 5/5 Success exit 0 (TraceParity hashes match CLI, RecommendationFixturesAndIsolation, InvalidTelemetry, ProviderHonestyNullRhiOrReal, SpfContractMock).
- Telemetry source audit against installed UE 5.8.4: RenderTimer cycle scope/lag, GPU cycles atomic lagged/0=UNKNOWN, FPlatformMemory::GetStats throttled <=2Hz cache/age, DXGI adapter conservative metadata match against RHI GpuInfo (no public LUID; mismatch=UNKNOWN), texture stats separate. Source fixes applied; real RHI run blocked by foreign original Game UnrealEditor-Cmd PID 16540 -> SHADOW_RHI_VERIFIED=false.
- SPF-SAR interface reconciliation: new versioned `Reference/SPF-2169cdc` (15 files, pinned 2169cdc...); `Data/Knowledge/spf-sar-compatibility.json` verdict PARTIAL_SEMANTIC_MISMATCH_CONTRACT_ONLY_NOT_RUNTIME_INTEGRATION; discovered committed SPF fixture fails its own schema enum (`NOT_MEASURED_UE`, 2 errors) recorded as SPF proposal, SPF unmodified; tests `Tests/test_spf_sar_compatibility.py` (+3, 27 Python tests).
- SPF mock scenario exposes `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`; C++ 20 tests PASS.

## 0.2.0 — SAR-UE-SHADOW-1 (2026-12-16, one gate commit)

- Core: `AdaptiveController::SetRecommendationOnly` SHADOW mode (`RECOMMENDED_NOT_APPLIED`, no actuator dispatch/false APPLIED); SPF contract mock `SAR-SPF-CONTRACT-MOCK-1.0` + CLI `scenario-spf`; +2 C++ tests (20 total).
- UE source (independent test project/plugin): shared-Core build adapter including exact `Core/src/*.cpp`; real native telemetry provider (wall tick, RenderTimer cycle globals, RHI GPU frame cycles, FPlatformMemory, throttled DXGI QueryVideoMemoryInfo, RHI texture memory, UNKNOWN for missing); recommendation-only shadow runtime with bounded rings/report schema; fail-closed subsystem + `-SarAutoRun`/`-SarShadowEnabled=0` harness; scoped automation tests. **Not compiled/loaded: original Game UnrealEditor PID 3588 + LiveCodingConsole PID 5948 active -> RESULT=11; no foreign process stopped.**
- New versioned SPF snapshot `Reference/SPF-14141044` (base `Reference/SPF` untouched); `SPF-THERMAL-BRIDGE-1` not found discrepancy recorded.
- MCP: all 17 tools verified via SDK client (valid + structured refusals); requirements lockfile; project-local isolated OpenCode config; real OpenCode CLI v2.4.5 `--standalone` agent session verified (`Evidence/opencode-client.json`, redacted transcript).
- Updated contracts/registry/evidence/guides; final report separates CORE_VERIFIED / COMPILED / LOADED / TELEMETRY_VERIFIED / SHADOW_RHI_VERIFIED / ACTUATOR_VERIFIED.

## 0.1.0 — SAR-BOOTSTRAP / SAR-CORE-1 / SAR-MCP-1 (2026-12-16)

- Created independent git repository `SangiusAdaptiveRuntime`.
- Captured committed readonly snapshots of original `Game` (0bc29ecf...) and `SPF` (b184fffc...) into `Reference/` with `SOURCE-MANIFEST.json` SHA-256 verification and historical originals manifest.
- Implemented standalone C++17 Core: AdaptiveController, LegacyGovernor BASELINE_MODEL, WorkScheduler (DRR/bounded/reserve/generation/cancel), SYNTHETIC MockActuators with idempotent/pending/failed ACK semantics.
- Added fixed synthetic traces A-L generator, independent Python oracle, CLI, local stdio MCP server (mcp==1.30.0), OpenCode local example.
- Added contracts, guides, external tech registry, actuator registry, evidence generation tooling, Unreal plugin source skeleton (SOURCE_CREATED only, not compiled).
