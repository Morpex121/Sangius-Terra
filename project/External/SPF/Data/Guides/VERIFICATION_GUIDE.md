# VERIFICATION_GUIDE

Independent status dimensions (never one linear scale):
1. Data: `DATA_PRESENT` | `DATA_MISSING` | `DATA_UNCERTAIN`.
2. Implementation: `IMPLEMENTED` | `NOT_IMPLEMENTED`.
3. Verification: `CORE_VERIFIED` | `INTEGRATION_VERIFIED` | `RUNTIME_VERIFIED` | `NOT_PROVEN`.
4. Availability: `AVAILABLE` | `BLOCKED` | `CONDITIONALLY_AVAILABLE`.

Rules:
- Material parameters present do not prove algorithm correctness.
- Algorithm implemented does not prove integration.
- Historical Terra test PASS does not transfer automatically to SPF; adapted code must be re-run.
- Each confirmation records source commit, config, material, representation, process, test name, evidence path, applicability boundaries.
- Never return fake PASS from `physics_validate`; use `NOT_IMPLEMENTED`, `BLOCKED`, `CONDITIONAL`, `INVALID_INPUT` honestly.
- Visual gates require RHI frame with object in frame + camera aim proof; NullRHI flag checks are not visual proof.
- Known-red baseline: keep red tests visible; do not weaken asserts to green.
- Anti-loop: after two failed attempts of the same check, record both and stop; no third variation.

SPF current evidence: `Evidence/` contains real command outputs, oracle comparison, C++ tests, catalog integrity, MCP protocol transcript, isolation check. Historical evidence paths point to `Reference/Game/...` and recorded run IDs; external Earth logs from `C:/Temp/ue-runs` are not claimed as local SPF files.

Allowlisted `physics_test` / CLI `test` suites include `sph_reference` (SPF-SPH-REFERENCE-1 8-case reference corpus), `sph_pressure_energy` (SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 independent conservative pressure-work/energy corpus A–J, `RESEARCH_ONLY`, production SPH stepping OFF) , `sph_mixed_resolution` (SPF-SPH-MIXED-RESOLUTION-1 bounded 3D mixed-resolution reference selection, `RESEARCH_ONLY`, `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`; outcome `MIXED_RESOLUTION_UNSUPPORTED` + safe uniform-patch policy reference) and `sph_uniform_patch_policy` (SPF-SPH-UNIFORM-PATCH-POLICY-1 pure deterministic uniform-patch reference policy, `UNIFORM_PATCH_REFERENCE_POLICY=VERIFIED`; local statuses, no actuator/world mutation) and `matter_separation` (SPF-MATTER-SEPARATION-1 reference convex SLICE flat-plane partition no kerf + homogeneous/piecewise-homogeneous material regions + independent rational oracles + technology scout, `MATTER_SEPARATION_REFERENCE=VERIFIED`; `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `UE_SPEEDUP=NOT_MEASURED`, `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, no actuator/world mutation) and `sar_contract_hardening` (SPF-SAR-CONTRACT-HARDENING-1 normative SPF-SAR-2.1 contract + strict JSON parser + independent semantic reference; `SPF_CONTRACT_HARDENED_LOCAL`, `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`, `SAR_migration=PARTIAL`, no actuator). Native C++ core port `SPF-MATTER-SEPARATION-CORE-PORT-1` runs in verify_all step `matter_separation_core` (Release+Debug build/native tests, 176-case differential parity/ledger/negative controls/determinism, benchmark protocol; evidence `Evidence/matter-separation-core-port.json`; sanitizer ASan/UBSan NOT_RUN with reason, not claimed PASS). Research reference PASS does not clear production SPH/Terra/SLICE blockers.
