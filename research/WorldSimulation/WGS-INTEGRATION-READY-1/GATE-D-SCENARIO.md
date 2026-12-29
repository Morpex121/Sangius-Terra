# WGS-INTEGRATION-READY-1 — Gate D offline Codex scenario

**Status:** `GATE_D_OFFLINE_SCENARIO_LOCAL_TEST_ONLY`
**Tests:** `tools/wgs/tests/test_integration_scenario.py`
**Smoke:** `tools/wgs/integration_candidate_smoke.py`

## Minimal Codex scenario (offline, TEST_ONLY adapters)

The scenario uses the real pinned `metal_lab` and `water_lab` goldens and the
existing reference preparation/material/exclusion components; adapters are the
Gate C `TestOnly*` doubles only. No UE/WMS/SPF/ARS/SAR runtime is called and
no production flag is raised.

1. **Create laboratory**: `metal_lab` from pinned golden plan -> test-only
   WMS authority reports virgin; full flow commits at revision 1 with 10
   entities matching plan feature IDs and transaction id
   `wgstx-...`; report flags `production_authorized=false`,
   `physical_apply_allowed=false`, `runtime_called=false`,
   `durable_store_implemented=false`, `actuator_grant=NONE_IN_THIS_GATE`.
2. **Repeat after copper edit**: `edit_entity` on `metal_stock` copper
   attribute; replay/rematerialization is refused
   `REGION_ALREADY_GENERATED_EDITED`; WMS state hash unchanged; edited
   attribute preserved; zero terrain staging attempts.
3. **Deleted tree**: synthetic tree entity installed and deleted (tombstone,
   revision 2); replay refused `REGION_ALREADY_GENERATED_DELETED` (diagnostics
   contain both edited/deleted when both present); tombstone remains, never
   resurrected; state hash unchanged.
4. **WMS unavailable**: state `unavailable` fails closed
   `REGION_UNAVAILABLE` before staging/commit; no receipt, no mutation.
5. **Second recipe without C++ changes**: `water_lab` runs through the same
   Python orchestrator/adapters and stops at the still-open
   `BLOCKED_SHAPE_CONTRACT` (water disc shape/occupancy/temperature/material/
   energy contract not ratified); no WMS receipt/mutation, no C++ or recipe
   special-case change. `metal_lab` still commits through the same path.

The same scenario is exercised by the executable smoke:
`python tools/wgs/integration_candidate_smoke.py` (prints a JSON summary,
exit 0 only on `COMMITTED_TEST_ONLY` + exact-repeat no-op, revision 1,
10 entities, test-only receipt and all prohibition flags false).

## Evidence

- Scenario test command:
  `python -m unittest tools/wgs/tests/test_integration_scenario.py -v`
  -> 1 test OK, exit 0, log
  `tools/wgs/evidence/integration_ready_gate_d_scenario.log`
  (sha256 `546b615723627422fbc18f2ea2bb7a7a6ce1c863123fa7ed9d603b54e151d4db`).
- Smoke command: `python tools/wgs/integration_candidate_smoke.py`
  -> exit 0, log `tools/wgs/evidence/integration_ready_gate_d_smoke.log`
  (sha256 `ed6e9af21afed1ce72c6ad1d29e83c195773eb93b935a76a6f38ead41b8cce48`),
  transaction `wgstx-1e7228381fb5f1c7b8fd28565acf04a4`, status
  `COMMITTED_TEST_ONLY`, repeat `NOOP_EXACT_REPEAT_NO_MUTATION`.
- Machine evidence:
  `tools/wgs/evidence/integration_ready_gate_d_scenario.json`.

This is **not** UE/native integration PASS: native behavior was not executed.
The only native PASS remains the historical scoped `ea071e20` evidence noted
in the existing readiness handoff; new C++ was not compiled/run and no owner
slot exists. Independent read-only review verdict is recorded in
`wgs-integration-ready-manifest.json` / `REPORT.md`.
