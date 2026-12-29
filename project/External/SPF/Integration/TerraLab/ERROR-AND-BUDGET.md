# TerraLab Handoff — Errors, Refusals, Budgets and Idle/Defer Policy

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Related:** `cost-budget.json`, `SAR-ADAPTER-PROPOSAL.md`, `PERFORMANCE.md`, `SNAPSHOT-SCHEMA.md`.

## Error/refusal model

- Native API returns `false` with structured `spf::em::EmStatus` (`Code`, `Message`) or `TxResult` (`bOk=false`, `StatusCode`, `Reason`, optional `AdmissibleIntervalS`, `Envelope`) and leaves authoritative session state unchanged on refusal. `compensation_J=0` on supported ledgers (no silent energy compensation).
- Python reference API raises `ValueError` with a typed code for constructor/restore errors and returns structured dict statuses for step refusals; Python journal scope is separate.

### Native refusal/status taxonomy (observed in code/tests)

| Code | Meaning / example | Atomicity |
|---|---|---|
| `OK` | Accepted/committed or idempotent replay (`TxResult.bIdempotentReplay`) | State changes only on committed new request |
| `REFUSED_INVALID_SOURCE_ID` | state_id/request_id empty, >128, or unsafe chars | Unchanged |
| `REFUSED_NONFINITE` | NaN/Inf input parameter/field | Unchanged |
| `REFUSED_NUMERIC_DOMAIN` | Out-of-domain bounds (E<0, E>Ecap, R<0, L(q)<=0, q bounds, initial bounds, duration outside range, invalid conduction cells/edges) | Unchanged |
| `REFUSED_BUDGET_EXCEEDED` | journal_max_entries outside [1,256]; hysteresis history/snapshot bounds; snapshot >65536 in serialize; Python oversize snapshot code | Unchanged |
| `REFUSED_SOURCE_DEPLETED` | Coupled reservoir depleted / reservoir boundary violated | Unchanged |
| `REFUSED_SOURCE_OVERCURRENT` | Current exceeds `ImaxA` during substep | Unchanged; admissible interval when available |
| `REFUSED_SOURCE_OVERPOWER` | Terminal power exceeds `PterminalMaxW` | Unchanged; admissible interval when available |
| `REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER` | Terminal power `(Voc-Rint*I)*I < 0` (negative/recharge quadrant) | Unchanged; admissible interval when available |
| `REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED` | Current would become negative (recharge/regeneration) | Unchanged; admissible interval when available |
| `REFUSED_INSUFFICIENT_SOURCE_ENERGY` | Source energy/velocity/position constraint exceeded during RK4 substep | Unchanged; admissible interval when available |
| `REFUSED_DT_STABILITY_BUDGET` | Required conservative substeps >1000 (coupled) or no stable step | Unchanged |
| `REFUSED_ENERGY_LEDGER_RESIDUAL` | RK4 closed-ledger residual exceeds tolerance | Unchanged, no publication |
| `REFUSED_THERMAL_SINK_FAILURE` | Existing thermal sink refuses/clamps/out-of-valid-range heat | Unchanged; source and sink pre-failure state preserved |
| `REFUSED_REQUEST_ID_CONFLICT` | Same request id reused with different payload signature | Unchanged |
| `REFUSED_STALE_REVISION` | Supplied expected revision != current revision | Unchanged |
| `REFUSED_STALE_PREPARED_REVISION` | Prepared candidate committed after base revision changed | Unchanged |
| `REFUSED_INVALID_PROTOCOL` | Invalid topology/operation/prepared token mismatch/model mismatch | Unchanged |
| `REFUSED_SNAPSHOT_INVALID` | Corrupt/truncated/unknown schema-model/oversized/nonfinite/missing/bounds-invalid/invalid edge snapshot (native) | Restore target unchanged |
| `REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED` | Cut magnetic state transfer refused (kernel, tested) | No state loss/reinit; caller must not assume transfer |
| `REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN`, `REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED`, `REFUSED_FINITE_MAGNET_COUPLING_NOT_SUPPORTED` | Magnetic kernel scope refusals | Unchanged |
| `REFUSED_NEAR_FIELD_OR_COINCIDENT`, `REFUSED_NEAR_COINCIDENT_PARTICLES`, `MIXED_RESOLUTION_UNSUPPORTED` | Other SPF model boundaries (historical scope) | Preserved per evidence |

No hidden clamps/fallback: saturated/constraint cases refuse or report explicit tolerance; no zeroed inductor current to hide depletion; no fabricated pass.

## Capacity and budget bounds (native)

| Resource/operation | Bound in code | Refusal/notes |
|---|---|---|
| Snapshot serialized bytes | `<=65536` (`kStateMaxSnapshotBytes`) | Oversized/corrupt refused; restore target unchanged |
| Journal capacity | `<=256` entries (`kStateMaxJournalEntries`), FIFO eviction | Not restored across snapshot; no unbounded exactly-once |
| Coupled duration | `[1e-9, 0.05]` s | `REFUSED_NUMERIC_DOMAIN`; substeps <=1000 |
| Coupled source | `Ecap>0`, `0<=Eavail<=Ecap<=1e12`, `Voc>0`, `R>=0`, `Imax>0`, `Pmax>0`, L(q)>=1e-12, q range, |V|<=VMax, I0 in [0,Imax] | Typed refusals |
| Coupled ledger tolerance | `|residual| <= 1e-5 + 1e-6*scale` | `REFUSED_ENERGY_LEDGER_RESIDUAL`; compensation 0 |
| Coupled/ RLC/ magnetic thermal sink | Existing verified thermal valid range `T<=ThermalValidMaxK`, no clamp | `REFUSED_THERMAL_SINK_FAILURE` atomic rollback |
| RLC transaction duration | `[1e-9, 0.05]` s | typed refusal |
| Magnetic history | wrapper `<=256` knots; play elements `<=32`; kernel knots max 10000 | `REFUSED_BUDGET_EXCEEDED` / snapshot invalid; no truncation |
| Conduction transaction | cells `<=10000`, edges `<=10000`, journal `<=256` | `REFUSED_INVALID_PROTOCOL`/`BUDGET_EXCEEDED`; no partial publication |
| Spatial thermal graph kernel | cells `<=100000`, edges `<=500000`, bcs `<=100000`, steps `<=1000`, total substeps `<=1000000`, safety `0.5`, ledger tolerances 1e-3 abs/1e-4 rel | budget refusals; 10000 cells verified within bounds; arbitrary FEM/CFD not supported |
| Consumer bench max tested | coupled seq steps 1..1000; conduction cells 1..10000; snapshot roundtrip 1..1000; etc. | Measured raw only; no UE FPS claim |

## Allocation/memory methodology

- Native memory metrics in existing/current raw benchmarks: Windows working-set/peak process set bytes (`GetProcessMemoryInfo`); `allocation_counter = NOT_MEASURED_STDLIB` because standard library allocation counters were not instrumented; per-operation allocation bytes are **NOT_MEASURED** and must not be inferred. Threads = 1 for reported native cases. Python memory is `peak Python tracemalloc bytes` (separate, not comparable directly to native process working set); CLI subprocess memory is `NOT_MEASURED_SUBPROCESS_WALL_ONLY`. UE memory telemetry is separate and not a full GPU/frametime trace; `UE_SPEEDUP=NOT_MEASURED`.

## Idle eligibility, analytical decay, wake, event boundaries, conservation and defer policy

The detailed per-model proposal is machine-readable in `Integration/TerraLab/cost-budget.json`; summary:

- **Coupled E2 slider:** no general active idle skip; identical journaled replay returns cached result with no thermal apply/state change; new truthful request with changed state/revision mismatch wakes; no analytical decay/time-skip of stored energy; event boundary at duration limits and conservative substep stability; constraint refusal returns admissible interval where computed; closed ledger compensation 0, stored energy never dropped.
- **RLC:** RC/RL have exact analytic per-event-free subsegment; RLC nonzero resistance uses exact 2x2/4x4 monomial matrix exponential (no approximate energy truncation); zero-current/residual steady idle fixture can be no-op; active/underdamped/critical always evaluated; constant transaction source/topology only; no silent clamp; Q_coil staged once (Q_load reported separately, not staged in transaction wrapper); underdamped/critical RLC is costly (see PERFORMANCE.md) and should be budgeted/deferred by caller, not approximated or assumed frame-fitting; **E1 scalar unforced safe domain R*dt/L<=2 (R*dt/L <= 2) preserved, defaults unchanged**; known x>2 negative oscillation issue remains open (Pack 3 remediation diagnostic); no all-workloads-fit-frame claim.
- **Magnetic play:** no rate-independent hysteresis decay/skipping; history memory never silently discarded (>256 refused); changed field wakes kernel; dissipation delta staged once; cut state transfer refused; explicit fixture only (no catalog magnetic parameters/Curie).
- **Conduction constant-C:** exact uniform equilibrium is exact no-op substep; nonuniform active conduction evaluates all edges/cells; no distance-only culling; closed graph total internal energy conserved (external reservoirs separately ledgered in stateless kernel); automatic conservative substeps via `0.5*min(C/S)` with explicit budget refusal; verified-material native stateful NOT_CLAIMED.
- **No distance-only culling, no dropping stored energy:** any future SAR/LOD/budget adapter must follow `no_distance_only_culling=true`, `no_dropping_stored_energy=true`; SPF refuses or defers explicitly with typed code; mandatory physical state/energy preserved; advisory budget metadata only (`SAR-ADAPTER-PROPOSAL.md`, `cost-budget.json`), no SAR schema change/v2.2/actuator.
- **Defer/refusal policy:** caller/integration coordinator budgets expensive operations; if operation exceeds declared SPF bounds or external budget, refuse or defer without partial publication; do not approximate away stored energy or clamp state to fit a frame. RTX 3060 6GB/i5 10th gen/32GB is context only; no measured UE FPS guarantee.
