# TerraLab Handoff — State and Transaction Ownership

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Scope:** authoritative state per supported model, identity/lineage, ownership, prepare/commit/abort, replay/conflict/stale, bounded journal, snapshot and thermal-sink exactly-once semantics. WMS owns durable persistence; SPF owns supported physical state; integration coordinator owns cross-system commit protocol (proposed, not ratified).

## System authority split

| Concern | Authoritative owner | SPF boundary |
|---|---|---|
| Supported SPF physical/material state in memory | SPF (`StatefulFacade` sessions or stateless caller-owned protocol/result) | Sessions own explicit state and revision; no hidden global state |
| Durable persistence, durable envelope, backup/recovery, eviction/reload | WMS (proposed provider interface; not integrated in Gate C) | SPF produces/consumes bounded physical snapshot `spf.state.v1`; WMS wraps it in its durable envelope |
| Cross-system commit protocol | Integration coordinator (proposed, not ratified; see `integration-boundaries.json`) | SPF `prepare/commit/abort` is local atomic publication only |
| Rigid-body contacts, dynamics, rendering, native sleep-wake | Unreal/Chaos (adapter future isolated stage; no live integration) | SPF does not run a second motion solver for one body |
| Live Adaptive Matter/SPH production state | Game/AM owner (production SPH OFF) | SPF supported models/contracts only; no production SPH stepping |
| ARS/LOD presentation/representation | ARS/LOD owner | Presentation changes must not mutate physical state; `FRepresentationController` policy prototype only |
| SAR budgets/adapters | SAR owner | Advisory budget proposal only; no schema change, no actuator |

## Per-model authoritative state

### `CoupledE2Session` (`model_id = "coupled_e2_slider"`, header `Core/include/spf/StatefulFacade.h`)

- **Envelope/identity:** `StateEnvelope Env` (`SchemaVersion = spf.state.v1`, `StateId` safe nonempty <=128 chars `[A-Za-z0-9_.:-]`, `ModelId`, `Revision >=1` starting at 1, `SimulationTimeS >=0`, `Units="SI"`, `Capability`, `JournalMaxEntries in [1,256]`). Identity is caller-chosen `state_id`; no cross-process uniqueness registry in SPF. No lineage/tombstone in SPF; WMS/coordinator owns lineage.
- **Protocol parameters (authoritative config):** `ECapacityJ`, `EAvailableJ` initial, `VocV`, `RintOhm`, `RcoilOhm`, `RloadOhm`, `ImaxA`, `PterminalMaxW`, `L0H`, `LqHPerM`, `MassKg`, `QMin/QMax`, `VMax`, thermal sink mass/T0/valid-max, `ThermalCatalogCsv`, `JournalMaxEntries`. `L(q)=L0+Lq*q > 0` on bounds enforced.
- **Dynamic physical state:** `EAvailableJ` (finite reservoir energy, J), `I` (A), `V` (slider velocity m/s), `Q` (slider position m), cumulative `WSourceTotalJ`, `QInternalTotalJ`, `QCoilTotalJ`, `QLoadTotalJ`, `ThermalCumulativeHeatJ`; `ThermalSinkView Thermal` + `FThermalSession ThermalSession` (existing verified Copper sink: material id `Copper`, mass kg, initial T, valid max K, cumulative heat J, float32 temperature/internal energy/phase view). Slider mass `MassKg` is a protocol parameter (no mass transfer); generalized momentum `MassKg*V` evolves via reciprocal EMF/force balance; no external mechanical work input except source/load; external prescribed field closed reservoir is absent/refused.
- **Material IDs:** thermal sink material id is hardcoded `"Copper"` for this Gate B/C facade; thermal catalog path is configurable in `CoupledE2Protocol` (no snapshot serialization of path). No other material sink selection claimed.
- **Charge/current state:** lumped current `I`; positive discharge-only quadrant (`I>=0`, terminal power `(Voc-Rint*I)*I>=0`); negative current/recharge/regeneration refused atomically with admissible lower bound where available.
- **Energy ledger:** per accepted request `W_source_oc = ΔWmag + ΔK + Q_internal + Q_coil + Q_load` (RK4 residual tolerance `1e-5 + 1e-6*scale`), `W_terminal = W_source_oc - Q_internal`, `Q_joule = Q_internal + Q_coil + Q_load`; `compensation_J=0`; no double counting; `E_available` decreases by source open-circuit work; thermal sink receives `Q_joule` exactly once per committed request.
- **Journal:** `std::vector<CoupledJournalEntry>` bounded to `JournalMaxEntries <=256`; deterministic FIFO eviction of oldest when full; entry stores request id, payload signature (FNV-1a over request id + duration + expected revision), and full `TxResult`; replay identical payload returns cached result with `bIdempotentReplay=true`, `bStateChanged=false`, no mutation/heat; different payload same id returns `REFUSED_REQUEST_ID_CONFLICT`; stale expected revision returns `REFUSED_STALE_REVISION`; stale prepared token returns `REFUSED_STALE_PREPARED_REVISION`.
- **Prepare/commit/abort:** `Prepare(request_id, duration, expected_revision?, OutPrepared, OutSignature, OutCandidate, OutIsReplay, St)` computes a complete candidate copy with no mutation of `*this`; `Commit(request_id, signature, Candidate, OutResult, St)` verifies pending token id/signature and `Candidate.Env.Revision == Env.Revision + 1` (stale prepared refused) then publishes atomically `*this = Candidate` and updates bounded journal; discarding candidate/`abort` is no-op on source session. `Step` = Prepare + Commit. Replay is returned at Prepare before constraints, so identical journaled request does not invoke thermal sink again.
- **Failure rollback:** any validation/constraint/ledger/thermal-sink failure occurs before publication; source session revision, energy, current, velocity, position, cumulative heats and thermal sink remain unchanged. Failed thermal sink (valid range exceeded) is tested atomic.

### `RlcTxSession` (`model_id = "rlc_state"`)

- **Envelope/identity:** same `StateEnvelope`; safe `StateId`, `Revision` from 1, `SimulationTimeS=T`, `SI`; `Topology` in `rlc|rc|rl`.
- **Dynamic state:** `T` (s), `Q` (C), `I` (A), cumulative `QCoilCumulativeJ`, `WSourceCumulativeJ`, `ThermalCumulativeHeatJ`, `ThermalSinkView` + `FThermalSession` (Copper; configurable `ThermalCatalogCsv`), journal.
- **Authoritative transitions:** each accepted request runs Gate A exact RLC kernel for one step with protocol constant `RCoil/RLoad/L/C/VSource`; rejects via kernel typed code atomically; `Q_coil` staged once to Copper sink; `Q_load` not staged into sink in this transaction (kernel metric `Q_load_J` reported; document limit); snapshot records thermal cumulative heat and state; replay/conflict/stale same semantics as coupled; snapshot restore rebuilds thermal sink from cumulative heat (catalog path needed via overload/default). No external prescribed field/source waveform/topology event in transaction wrapper beyond constant source/topology; no battery chemistry/recharge.

### `MagneticTxSession` (`model_id = "magnetic_play_memory"`)

- **Envelope/identity:** same envelope; safe `StateId`; `SI`; `Revision` from 1; T increments by 1 per accepted field step (wrapper convention) and `Env.SimulationTimeS=T`.
- **Dynamic state:** `History` of applied field knots (<=256 enforced; kernel `kMagMatMaxHistoryKnots=10000`), `HApplied` current applied field (A/m), `QDissCumulativeJ`, Copper thermal sink cumulative heat/view/session, journal.
- **Memory/lineage:** hysteresis play memory is encoded by `History` plus implicit play states recomputed deterministically from history via `SimulateMagneticMaterial` (`HystHistory`, `Play`); snapshot serializes `history` array and computed cumulative dissipation; restore+continuation deterministic tested. No cut/representation magnetic state transfer (`REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED`); no catalog magnetic parameters/Curie/vector/FEM claimed. Dissipation increment is staged once to Copper sink; replay no double heat.

### `ConductionTxSession` (`model_id = "conduction_graph_const_c"`)

- **Envelope/identity:** same envelope; `StateId`; `SI`; `Revision` from 1; `SimulationTimeS=TSim`.
- **Protocol (fixed topology):** `Cells` 1..10000, `C_JPerK`, `TMinK`, `TMaxK`, edges `(i,j)` unique/non-self within `edges<=10000`, `G_WPerK>=0`, `JournalMaxEntries<=256`. Topology is protocol config, immutable during session; no dynamic topology revision in native transaction (Python Gate A graph state has topology revision separately; not promoted).
- **Dynamic state:** `T` cell temperatures (K), `U` internal energies (`C*T`), `TSim`; total internal energy conserved for closed graph; `external_reservoir_J=0` native transaction (no BCs in protocol), `energy_residual_J` reported; constant capacity only; verified-material native stateful **NOT_CLAIMED**.
- **Snapshot/replay/rollback:** snapshot stores cell config, temperature, edges, time/revision; invalid edge/snapshot refused unchanged; replay identical request returns cached result without evolution; stale/conflict typed; no thermal sink (conduction only).

### Python-only state (not native coverage)

- `Core/python/spf/spatial_thermal.py` `ThermalGraphState` (journal/replay/conflict/stale/topology revision/rollback/homogeneous split guard) is `VERIFIED_SCOPED_PYTHON`; `Core/python/spf/stateful_facade.py` `CoupledSession` is Python reference with Python `_ThermalSink` via oracle profile; neither is used on native critical path and neither promotes native verified-material stateful conduction or Python journal parity.

## Transaction contract and refusal semantics (all native sessions)

- **Typed envelope checks:** safe request/state ids (`REFUSED_INVALID_SOURCE_ID`), finite numeric domain (`REFUSED_NONFINITE` / `REFUSED_NUMERIC_DOMAIN`), duration bounds (`coupled/rlc: [1e-9,0.05] s`; conduction `[1e-9,1e6] s`), journal bounds `[1,256]` (`REFUSED_BUDGET_EXCEEDED`), snapshot bytes `<=65536` and schema/model/state/units/finite/bounds (`REFUSED_SNAPSHOT_INVALID`).
- **Unsupported cuts/representation changes:** magnetic/electrical state transfer across cuts is refused explicitly (tested `GC_cut_magnetic_state_transfer_refused`); representation/LOD changes must not mutate physical state (tested `GC_ars_lod_presentation_does_not_mutate_physical_state`); refusal rather than silent state loss/reinitialization.
- **No silent energy compensation:** `compensation_J = 0` on supported kernel ledgers; failed thermal sink/ledger residual refuses before publication; no clamps or zeroing of inductor current to hide depletion; admissible interval bound reported for constraint refusal where computed.
- **Exactly-once scope (bounded, not unbounded):** thermal sink apply occurs once per committed request within a live session because heat is staged during candidate preparation and committed state publishes once; replay within the bounded journal window returns cached result with no apply. **Eviction and restart break replay protection:** oldest journal entries are evicted at capacity; snapshots serialize only `journal_size`, `last_request_id`, `last_payload_signature` metadata and do **not** serialize or restore full journal entries (`DeserializeSnapshot` yields empty journal). Therefore after eviction or restart, reusing a previously accepted request id with the same payload is treated as a new request (revision advances, physical/thermal state evolves again). This is explicitly tested (`GC_replay_after_eviction_not_recognized_documented`, `GC_replay_after_restart_not_recognized_documented_no_unbounded_claim`) and must be handled by WMS/integration coordinator durable idempotency; **no unbounded exactly-once claim is made.**
- **Failed sink and restart:** failed thermal sink leaves source session byte-state fields unchanged; snapshot of failed session restores pre-failure state; a subsequent admissible request can proceed (tested `GC_failed_sink_atomic_rollback_unchanged`, `GC_failed_sink_state_snapshot_restart`, `GC_recovery_after_failed_sink_refusal`).
