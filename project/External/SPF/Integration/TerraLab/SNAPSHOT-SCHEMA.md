# TerraLab Handoff — `spf.state.v1` Snapshot Schema and Replay Semantics

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Implementations:** `Core/src/StatefulFacade.cpp`, `Core/include/spf/StatefulFacade.h`, `Core/python/spf/stateful_facade.py`, `Core/include/spf/PublicApi.h`.  
**Scope:** physical state snapshot payloads for the supported native sessions; **not** a durable persistence envelope (WMS owns durable envelope/checkpoint/tombstone; SPF does not implement durable storage). No schema migration chain: v1 only; unknown schema/model/version refused.

## Common envelope fields

Every snapshot JSON object is a compact JSON string (no whitespace required) with at least:

| Field | Type/allowed | Meaning |
|---|---|---|
| `schema_version` | string exactly `"spf.state.v1"` | Schema/version; any other value refused |
| `state_id` | string, nonempty <=128, chars `[A-Za-z0-9_.:-]` | Stable caller-provided identity for this session |
| `model_id` | string exact model id | `coupled_e2_slider` / `rlc_state` / `magnetic_play_memory` / `conduction_graph_const_c` |
| `revision` | integer >=1 | State revision, increments once per committed accepted request; starts at 1 |
| `time_s` | finite number >=0 | Model time (s): coupled/RLC simulation time, magnetic step-count time convention, conduction TSim |
| `units` | string exactly `"SI"` | All physical quantities SI (see `UNIT-CONTRACT.md`) |
| `capability` | string | Capability label for the model/session |
| `journal_max_entries` | integer [1,256] | Bounded journal capacity parameter |
| `journal_size` | integer >=0 | Serialized metadata of current journal length (not restored into a journal) |
| `last_request_id` | string | Coupled snapshot only: newest journal entry id (or empty); not restored/enforced |
| `last_payload_signature` | string | Coupled snapshot only: newest journal entry payload hash (or empty); not restored/enforced |

## Model payload fields

- **`coupled_e2_slider`:** `E_capacity_J`, `E_available_J`, `VocV`, `RintOhm`, `RcoilOhm`, `RloadOhm`, `ImaxA`, `PterminalMaxW`, `L0H`, `LqHPerM`, `MassKg`, `QMin`, `QMax`, `VMax`, `Q0`, `V0`, `I0`, `ThermalMassKg`, `ThermalInitialK`, `ThermalValidMaxK`, `current_Q`, `current_I`, `current_V`, `W_source_total_J`, `Q_internal_total_J`, `Q_coil_total_J`, `Q_load_total_J`, `thermal_cumulative_heat_J`. Thermal sink is reconstructed on restore from catalog + thermal cumulative heat (Copper hardcoded); catalog path is **not** serialized (pass explicit path via `DeserializeSnapshot(Json, CatalogCsvPath, St)` or use default relative path).
- **`rlc_state`:** `topology` (`rlc|rc|rl`), `Rcoil`, `Rload`, `L`, `C`, `Vsource`, `Q`, `I`, `flux`, `Qcoil_cum`, `Wsrc_cum`, `thermal_mass`, `thermal_init_T`, `thermal_valid_max`, `thermal_cum_heat`. (`flux` is derived/checked semantically, not an independent state input.) RLC snapshot carries `journal_size` metadata only (no last_request_id/last_signature fields). Thermal sink reconstructed from cumulative heat/catalog path as above.
- **`magnetic_play_memory`:** `N_demag`, `chi`, `volume`, `thermal_mass`, `thermal_init_T`, `thermal_valid_max`, `H_applied`, `Qdiss_cum`, `weights`, `thresholds`, `history` array (<=256 wrapper bound), `thermal_cum_heat`. Magnetic snapshot carries `journal_size` metadata only. Play memory is reconstructed deterministically from `history`; thermal sink reconstructed from cumulative heat.
- **`conduction_graph_const_c`:** `cells`, `C` array, `Tmin` array, `Tmax` array, `temperature` array, `edges_count`, `edges` array of strings `"i:j:G_WPerK"`, `thermal_cum_heat` absent (no thermal sink). Conduction snapshot carries `journal_size` metadata only (`last_request_id`/`last_payload_signature` are not emitted).

## Canonicalization, bounds, parsing and refusal

- **Byte bound:** serialized snapshot must be **<= 65536 bytes** (`kStateMaxSnapshotBytes`). Oversized snapshots are refused without mutating the target session. Native C++ returns `REFUSED_SNAPSHOT_INVALID` for oversized/corrupt/truncated/unknown/nonfinite/missing/bounds-invalid snapshots; Python `CoupledSession.restore` raises `REFUSED_BUDGET_EXCEEDED` for >65536 and `REFUSED_UNKNOWN_SCHEMA_OR_VERSION`/`REFUSED_SNAPSHOT_INVALID` for others (exact per-implementation contract; both refuse).
- **Canonical string:** native C++ emits compact JSON with flat fixed field declaration order and `std::setprecision(17)` numbers; Python emits `json.dumps(..., sort_keys=True, separators=(",", ":"), allow_nan=False)`. Within each producer the output is deterministic for identical state; **cross-language raw byte equality is not claimed** (Gate B parity verifies fields/metrics within tolerance, not raw string parity). Snapshot canonicalization means the fixed schema + bounded compact JSON + deterministic field emission of that producer; no whitespace/pretty printing/extra fields are emitted by native C++.
- **Parsing validation:** strict `schema_version == spf.state.v1`, exact `model_id`, safe `state_id`, `units == SI`, finite numbers (`NaN`/`NaN`/`Infinity`/string `inf`/`nan` rejected conservatively), revision/time bounds, model numeric bounds (e.g. q in [QMin,QMax], I>=0, E_available in [0,E_capacity], thermal cumulative heat >=0, valid cell/edge topology), and required fields present. Unknown fields are ignored by native parser only if not affecting validation? Treat raw input as untrusted; no migration: unknown schema/model/version is refused, never upgraded/interpreted as v2.
- **Atomic restore:** native `DeserializeSnapshot` builds a temporary session and only assigns `*this` after full success; any refusal leaves the target session unchanged (tested for corrupt/truncated/unknown/oversized/nonfinite/bounds/invalid edge).
- **What is serialized vs not:** serialized: model protocol/params needed to continue physics, current dynamic physical state, cumulative ledger/thermal heat, magnetic play history, conduction temperatures; not serialized: full journal entries (only metadata size/last id/signature), thermal catalog file path (restored via catalog path argument/default), thermal material profile internals (reconstructed through existing catalog), cross-system durable envelope/checksum/tombstone/lineage/epoch/lock/lease (WMS/coordinator own these), Python-only journal state, arbitrary future schema fields.

## Journal capacity 256, eviction and replay implications (explicit, tested)

- Native journal capacity is parameter `journal_max_entries` in `[1,256]` (max constant `kStateMaxJournalEntries=256`). When full, insertion of a new request removes the oldest entry (deterministic FIFO) and appends the new entry; duplicate request id with identical signature replays cached result instead of adding an entry; duplicate with different signature is `REFUSED_REQUEST_ID_CONFLICT`.
- **Within live journal window:** identical replay returns cached result (`bIdempotentReplay=true`, `bStateChanged=false`) and does not apply heat/evolve state.
- **After eviction:** an evicted request id is no longer recognized; the same payload executes as a new request (state/revision/thermal advances again). Tested `GC_replay_after_eviction_not_recognized_documented`.
- **After restart/snapshot:** snapshots store `journal_size`/`last_request_id`/`last_payload_signature` metadata only; `DeserializeSnapshot` does **not** reconstruct journal entries. Restored session has empty journal; replaying a previously accepted request id after restore executes as new (tested `GC_replay_after_restart_not_recognized_documented_no_unbounded_claim`). Do **not** claim unbounded or cross-restart exactly-once; durable idempotency belongs to WMS/integration coordinator.
- **Strictly scoped exactly-once:** thermal sink apply occurs exactly once per committed request in a live session; failed sink/constraint/ledger residual refuses before publication; replay within journal window does not double-apply. No zeroing/clamping compensation, `compensation_J=0`.

## Test coverage map

- `Core/tests/test_stateful_facade.cpp` (28 checks): snapshot roundtrip coupled/RLC/magnetic/conduction; replay; invalid version/edge; bounded eviction.
- `Core/tests/test_integration_contract.cpp` (34 checks): metadata-not-journal; replay after eviction/restart; corrupt/truncated/unknown/oversized/nonfinite refusals unchanged; duplicate id single entry; failed sink rollback+restore+recovery; conduction invalid edge; cut transfer refusal; ARS/LOD non-mutation.
- `Integration/TerraLab/consumer/main.cpp` (28 checks): public consumer snapshot/restart/refusal determinism.
- `Tests/test_integration_readiness.py`: Python reference refusal/eviction/restart checks and manifest validation.
