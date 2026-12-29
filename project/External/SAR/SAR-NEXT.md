# SAR-NEXT

## Current gate status

- **SAR-SPF-AUDIT-REMEDIATION-1** completed locally: **`SAR_REMEDIATION_VERIFIED_LOCAL`** (contract-only; self-executed; NOT independent acceptance).
  - Pinned SPF **`433341086bc3736dafd903958c085bda9c60a774`** / tag `spf-sar-contract-v2.1` verified exact; 61 vendored artifacts byte-exact; old v1.0/v2.0 snapshots retained; baseline target `e08ef546...`.
  - Flags: **`SAR_SCHEMA_MATCH=false`**, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.
  - Verified: 50/50 fixtures (14+/36-; 36 parsed/14 raw), legacy defect 2 errors reproduced, 23/23 state-machine scenarios + D-14 conformance, D-01..D-14 remediation checks, 8 deterministic seeded sequences with invariants; C++ 23/23, Python 54/54; cross-repo audit PASS.
  - Current public wire boundary: `Core/python/sar/spf_contract_v21.py::V21Session.apply_wire` and `python CLI/sar.py spf-v21-session` (strict JSON parse + v2.1 schema + route + trusted sender/authority + semantics before mutation; result schema + DECISION schema validated). Trusted local ops only via `apply_local` with SPF authority.
  - `sar-core spf-v2-session` **disabled** (exit 2 `LEGACY_V2_SESSION_DISABLED` before stdin parse/mutation); historical v2.0 ledger only via explicit test-only `spf-v2-session-legacy` / historical `sar.spf_contract_v2` module, isolated from v2.1. Legacy UE shadow adapter unchanged/disconnected.
  - Accounting scope: MEMORY/MB only; unsupported dimensions fail closed `UNSUPPORTED_RESOURCE_DIMENSION`; fractional accounting rejected. Sequential single-threaded in-process; offline trusted-context model only, no runtime authentication/transport.
  - Evidence: `Evidence/spf-adapter-v21.json`, `Evidence/spf-adapter-v21-cross-repo.json`, `Evidence/spf-adapter-v21-baseline.json`, `Evidence/spf-adapter-v21-baseline-probes.json`, `SPF-SAR-AUDIT-REMEDIATION-1-REPORT.md`.
  - D-14 clean final-commit archive + clean checkout verification is executed after commit and saved as external post-commit report (no self-referential commit SHA in tracked evidence).
- Historical gates retained: v2.0 adapter tests/evidence (isolated historical), legacy v1.0 defect, UE shadow historical PARTIAL (no runtime integration/actuator).

## Next bounded gate (OWNER-APPROVED, fresh independent auditor)

1. **Independent re-audit** of SAR-SPF-AUDIT-REMEDIATION-1:
   - Use exact final committed SAR HEAD reported external handoff (not mutable working tree) and pinned SPF `433341086bc3736dafd903958c085bda9c60a774` (tag `spf-sar-contract-v2.1`; read-only git objects).
   - Verify clean archive + clean checkout bytes, no `.git` injection, `.gitattributes` byte preservation; run:
     - `powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1`
     - `python -m unittest discover -s Tests -v`
     - `python Tools/audit_spf_v21_cross_repo.py --write`
     - `python Tools/run_spf_adapter_v21_gate.py`
     - `python Tools/verify_spf_v21_clean.py --root <clean-checkout-or-archive> --run-tests`
   - Replay original audit D-01..D-14 (adversarial probes, parser probes, resource/sequence probes), search new counterexamples; do not auto-mark `SAR_SCHEMA_MATCH=true`.
2. Only after fresh independent acceptance may owner decide compatibility status. Do not start runtime bridge, UE integration, actuator, performance tuning, multi-resource accounting expansion, or next optimization gate from this session.
3. Global acceptance remains owner-controlled; no automatic next gate.
