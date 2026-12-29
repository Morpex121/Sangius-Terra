# CODEX_HANDOFF — MASTER-REMEDIATION-1

Baseline native: `7abb51be6d543091abc9835c6a63f0f2b225ccae`; ancestry `edf378e7`.
Coupling source: `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`. Candidate SHAs in
`INPUT_LOCK.json`. No merge/push, no UE/UBT/C++ compile/GPU/cook, no production edit.

Port order / flags (default OFF):
1. D1 types/units; 2. ledger/ownership; 3. field/clock; 4. adapters; 5. scoped tests;
6. WMS providers test-only; 7. ARS observe/SAR advisory; 8. GPU/RHI; 9. TerraLab.
Feature flags as in coupling INTEGRATION_DAG; rollback by deleting new package/step.

Acceptance before production: compile GameEditor separately, run exact native/UE tests,
resolve OPEN_BLOCKERS owner decisions, pass real DFSPH S1/S5/C8, real S06 rerun,
nonconvex topology validation, native HIGH04 ledger, WMS/ARS/GPU measurements.
Do not treat CPU reference PASS as native acceptance. Successor coupling worktree
`Game-CrossSystemCouplingNative-2` refreshes lock/matrices/contracts and adds S17-S24.
