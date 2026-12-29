# CONTRACT-CANDIDATE — adaptive numerical precision representation (proposed, NOT ratified)

Status: `CANDIDATE / REVIEW_PENDING / NOT_RATIFIED_BY_AGENT`. Offline CPU R&D only; no production acceptance, no GPU PASS, no contract ratification. `mc.state.v1` remains a candidate; SAR stays observe-only MEMORY/MB (no actuator).

## 1. Existing API vs Proposed API vs BLOCKED

Existing (do not rename/rebind; read-only verification pinned):
- SPF `spf.state.v1` stateful facade (`Core/include/spf/StatefulFacade.h/.cpp`, pin `f57118e`): typed envelope, prepare/commit/abort/stale/replay, bounded journal; `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `NATIVE_STATEFUL_FACADE=VERIFIED_SCOPED`.
- Game `FMaterialProfile` / `UMaterialStateComponent` / `RunePhysicsComponent` / `WaterSph::FCore` `FVolume/FLedgerEntry`; `PhysicalUnits.h`; `ZoneBodyPersistence` (current types in `PRECISION-MATRIX.csv`).
- WMS envelope schema vNext (copper-only confirmed scope; WMS_INTEGRATION_READY_BLOCKED), WGS TEST_ONLY entity/plan adapters (candidate `291facc1`/manifest `4da50c0d`), ARS representation-only (open blockers), SAR observe-only MEMORY/MB (`SAR_SCHEMA_MATCH=false`, `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`).
- `mc.state.v1` from SPF-AM-UNIFIED-MATTER-CORE-1 content `5ae0b88e` / handoff `b9582e2b` — candidate, not ratified.

Proposed (new, research only):
1. Precision descriptor in the candidate envelope: `precision_level` enum `{FP64, FP32, MIXED_FP32_FP64RES, QUANTIZED_BOUNDED}`, `residual` (FP64, optional; must be owned with state), `err_bound`, `owner`, `revision`, `epoch`, `metadata_bytes`, `microstate_loss_declared`.
2. Hysteresis policy (frozen in SPEC): upgrade FP32→MIXED when tracked rounding error would exceed `0.8×budget` (crossing step carried in residual); upgrade critical events (`|delta| > 100×budget`) to FP64; downgrade FP64→MIXED only after `hold=5` quiet steps; MIXED→FP32 only when `|residual| < 0.2×budget`, quiet hold satisfied and `err_bound + |residual| < 0.2×budget`. Measured E6: hysteresis max T error `4.01e-4 K` (≤1e-3 budget), 3 transitions; naive no-hysteresis 5 transitions and drops precision during critical impulses.
3. Residual accounting: `value = stored + residual`; conversion FP64↔MIXED carries residual exactly; conversion must never double count residual; single owner of state+residual (`owner` token mismatch refuses); residual and err_bound bytes counted (25 B scalar metadata, 17 B/parcel in prototype).
4. Transactions: `prepare(tx_id, base_revision, payload_hash)` → `commit`/`abort`; exact same `tx_id`+payload hash = `NOOP_EXACT_REPLAY` and byte-identical state; same `tx_id` different payload = `REFUSED_TX_CONFLICT`; `base_revision != current` = `REFUSED_STALE_REVISION`; wrong owner/epoch = refuse; invalid precision transition/precision overflow = atomic refusal, state unchanged. Tested in E6 (commit/replay/conflict/stale/abort/reload all true) and Gate F mutations (`invalid_owner_transition` detected).
5. Unload/reload and adaptive refine/coarsen: 50 cycles + unload/reload tested with no hidden particle copy; aggregate snapshot holds mass/H/p/COM/precision metadata (FP64 105 B; MIXED 122 B; FP32 140 B; metadata 1024/2176/512 B per cycle). MIXED preserves mass/H exactly (errors 0) and COM 4.0e-10 m; FP32 drifts H 0.0506 J (fails 1e-2 budget) and mass rel 4.8e-8 (fails 1e-12 rel); FP64 reference exact. Microstate positions/velocity variance lost on coarsen are declared `microstate_loss_declared=true`; exact lost microstate is never claimed recoverable. Worst-case cost per refine/coarsen pass is O(N); conversion cost is linear O(N) in cells/values (C++ conversion microbench 1e3/1e5/1e6 p50 0.0035/0.361/3.476 ms; throughput ~2.9e8 conversions/s in-process; emulated, native CPU only).
6. Same-task same-accuracy comparison: FP64 vs MIXED (FP32 h + FP64 H residual) on 50-cycle refine/coarsen at error ≤ budget: FP64 cycle p50 0.106 ms vs MIXED 0.302 ms (Python reference; MIXED slower and larger metadata/serialization here). Therefore MIXED is only a candidate when storage bandwidth dominates, not a proven speed win; FP64 stays default for ledgers/authoritative state.

BLOCKED / NOT CLAIMED:
- No production integration, no UE/GPU evidence, no GPU FPS/VRAM claims, no independent review (REVIEW_PENDING).
- Production SPH stepping OFF; SPH resting bath B2 and dam break B4 remain FAIL in every precision variant (E7); precision cannot fix model/CFL/REST blockers.
- SMS fracture objectivity open; Gate B/C FAIL preserved; only E8 synthetic elastic/damage sensitivity within remediation formula, no solver selection, no SMS PASS.
- WMS water provider/quiescence absent; WMS tree IDs not rewritten; WGS water shape not ratified; ARS/SAR read-only scopes only, no actuator.
- Pressure/pV/EOS not modeled; FP64 not automatically truth (independent Decimal/analytic oracles used; E4 FP64 model error 0.0223 K recorded).
- FP16/BF16/INT16/fixed unbounded and global 0.1/0.01/0.001 rounding are BLOCKED as general physics formats; only bounded fixed/quantized candidates with explicit overflow refusal (rune field deltas int32 1e-3 K, mass int64 1e-3 kg, energy int64/int32 mJ within tested bounds) and explicit residual are candidate-grade.

## 2. Per-field recommendation summary (full matrix in PRECISION-MATRIX.csv)

- KEEP_FP64: active thermal T/enthalpy accumulators; mass ledger; WaterSph FVolume/ledger doubles; SPH pressure/density/velocity compute (until model blockers solved); rune material thermal state, MagicInjection ledger; SPF geometry/separation/stateful scalars/properties; WMS/WGS IDs/revisions/checksums/JSON numbers; SAR MEMORY/MB exact; merge p/L/COM/inertia; contact energy ledger; diffusion reference; `mc.state.v1` ledger fields.
- FP32: contact intermediate arithmetic (precision vs FP64 ≤2.24e-4 K), diffusion field storage/compute (rel L2 7.2e-6), ARS presentation transforms/LOD, UI temperature display.
- MIXED: thermal scalar storage FP32+FP64RES candidate (only with residual); rune resonance cost accumulator (FP32+RES 9.96e-9 rel); local-frame positions (FP32 local + FP64 origin); adaptive precision candidate with hysteresis/residual; derived temperature/fraction readout; residual metadata.
- QUANTIZED_CANDIDATE: rune field integer deltas (INT32 1e-3 K exact in E3); mass storage INT64 1e-3 kg (exact in E5); UI phase fraction display; bounded fixed energy (INT64/INT32 mJ E2); never global.
- BLOCKED: FP16/BF16 general compute/storage (overflow/precision failures E1/E2/E3/E4/E7/E8/E9); INT16/unbounded INT32 fixed (overflow E9); global quantization 0.1/0.01/0.001 (E1/E4/E3 failures); world-absolute FP32 positions beyond local range (E5 100 km fails); SPH production integration; SMS elastic/damage/fracture production; WMS water provider; GPU claims.
