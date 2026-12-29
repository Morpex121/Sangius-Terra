# Open blockers — frozen candidate 37700454

Status vocabulary: `OPEN` = unresolved and must not be hidden; `APPROVED_DIRECTION_ONLY` = owner
approved future direction, implementation not started; `NOT_RATIFIED` = architecture proposal only;
`FORBIDDEN_IN_THIS_GATE` = explicitly prohibited by owner decision. Production SPH stepping OFF,
automatic actuator OFF, production acceptance false.

## Physical / model blockers

| ID | Blocker | Status after owner decision | Evidence / constraint | Required next action |
|---|---|---|---|---|
| B2 | REST non-termination / no bulk dissipation model | **OPEN; OPT-R2 approved as separate future direction, NOT started** | `REST-TOPOLOGY-RESEARCH.md`, `rest-research.json`, `rest-research-comparison.json`: R0 bath with tuned viscosity 26/27 active vmax 11.29 cm/s; without viscosity 24/27 vmax 221.75 cm/s; candidate gravity bath 27/27 vmax 0.9486 m/s, L-column 64/64 vmax 1.019 m/s; historical UE known-red 497/512, 477/512, 361/375 | Separate future gate for physical dissipation + thermal/enthalpy ledger with audited energy conversion and UE re-baseline; until then sleep/REST stays OFF, criteria/tolerances untouched, no artificial zeroing/damping/clamping |
| B3 | Merge/split Uc jump uncompensated/direction-dependent | **OPEN; diagnostic report compensation=0 allowed; automatic transitions violating energy invariants forbidden** | T11/SPF parity: isolated coarse↔8fine ΔU ±0.407124104 J, pressure jump ±20.59121333 Pa; legacy block Uc +0.021383 J; moving transverse merge L error 3.2e-5 refused | Only explicit transitions with M/P/L invariants and policy admission; no automatic compensation credit/physical cutting law claim; physical law requires separate owner decision |
| B4 | Mixed-resolution SPH | **OPEN / UNSUPPORTED by design** | `MIXED_RESOLUTION_UNSUPPORTED` atomic refusal T1/SPF C2 parity; noninteracting gap classes allowed only d≥max(H) | Do not expand scope; keep refusal; no mixed physics |
| B5 | Integrator explicit kick-drift Euler (first-order energy drift) | **OPEN / integrator change not authorized** | T6 order ~0.959/0.980, finest 6.83e-4 J; no velocity Verlet change | Separate owner decision if symplectic integrator required; do not alter silently in UE port |
| B6 | Material property source split / catalog migration implementation | **OPEN; SPF catalog target authority APPROVED; implementation NOT started** | MakeWaterProfile literals vs catalog Water row 3400: latent 334000 vs 350016, cp_solid 2090 vs 2217, t_melt 273.15 vs 273; contract 14/14; fingerprints legacy f84fd49c..., catalog 7fafe215... | Materials owner implements explicit versioned migration/provenance/receipts/historical replay; no silent parameter replacement; separate gate |

## Integration / contract blockers

| ID | Blocker | Status | Constraint / next action |
|---|---|---|---|
| B1 | UE port, UE tests, RHI/perf not executed | **OPEN / LEASE_BLOCKED; FORBIDDEN_IN_THIS_GATE** | Separate exclusive slot; default-OFF flag; exact plan `REBASELINE-COMMANDS.md` / `UE-REBASELINE-PLAN.md`; no production stepping |
| B7a | WMS water provider | **ARCHITECTURE_PROPOSAL_ACCEPTED; NOT_RATIFIED** | Verify current candidates of all sides; provider implementation separate; no WMS worktree edit; quiescence/admission/restore/rollback/conservation schema 21/21 |
| B7b | ARS visual port | **ARCHITECTURE_PROPOSAL_ACCEPTED; NOT_RATIFIED** | Read-only visual identity/version/invalidation/tombstones; NoCollision; no ARS worktree edit; validator 19/19 |
| B7c | SAR telemetry/budget | **ARCHITECTURE_PROPOSAL_ACCEPTED; NOT_RATIFIED** | Advisory MEMORY/MB only via existing SimLoadGovernor levels; CFL override forbidden; actuator OFF; SAR_SCHEMA_MATCH=false; validator 15/15 |
| B8 | SPF external head bookkeeping | **LOW OPEN NOTE** | External SPF head moved to `37e777ae...` during evidence; archived evidence records that head, but C1/C2 blobs/docs/material CSV equal pinned `d737d47a...`; future pin-constant hardening separate; no content drift |
| B9 | Production acceptance / stepping / merge | **FORBIDDEN_IN_THIS_GATE** | Production SPH stepping OFF; automatic actuator OFF; no production code edits, no merge/push; freeze docs-only and stop |

## Non-blocker accepted prerequisites

- Candidate `37700454` accepted only as offline/reference UE-port basis (owner OD1).
- C1/C2 uniform-patch + local CFL scope approved (OD2); merge/split diagnostic report approved
  (OD4); contracts accepted as architecture proposals (OD6) but explicitly not ratified.
