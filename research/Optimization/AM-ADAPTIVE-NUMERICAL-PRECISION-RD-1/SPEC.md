# AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 — FROZEN SPEC (predeclared before implementation)

Status: `SPEC_FROZEN_PRE_IMPLEMENTATION`
Baseline: `terralab/spf-am-unified-matter-core-1 @ b9582e2bd83840fd21ba852cd843882cf9cf3415` (SPF-AM-UNIFIED-MATTER-CORE-1 handoff; content `5ae0b88e77c14468bfbbf8ecee3739a15553cd5c`, SPEC freeze `4ded723fab83da829b8a3f2b9662e8a154a02635`, ancestor master `edf378e7f6949f5e3a51b5ea863ffaf34461367d`). New worktree `C:/Users/Hasee/Desktop/projekt/Game-AdaptivePrecision`, branch `terralab/am-adaptive-numerical-precision-rd-1`.
Isolation: docs/R&D-only package under `Game/docs/R&D/AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1/`; no production/Config/Content/asset edits; no merge/push; foreign worktrees (Codex `Game-CentralIntegration`, `Game-AM-SPH-CANDIDATE`, `Game-SPH-ADAPTIVE-WATER-RD-1`, `Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2` locked, SMS/ARS/WGS/WMS/SAR, SPF) read-only only. CPU-only; no UE/UBT/GPU/Monolith runs.
Change log: frozen and committed FIRST, before any prototype/tests/evidence. Post-result criterion changes are forbidden without a separate protocol preserving old verdict; any failure is reported FAIL.

## 0. Purpose and non-claims

Find minimal sufficient numerical precision for a scalable physical TerraLab world (target RTX 3060 Laptop 6 GB, i5 10th gen, 32 GB RAM) without artificial gameplay limits and without substituting rounding for physical correctness. This is offline CPU R&D only: not production acceptance, not contract ratification, not GPU PASS, not independent review (`REVIEW_PENDING`). `mc.state.v1` remains a candidate, not ratified. SAR only within its observe-only MEMORY/MB contract; no actuator is introduced.

## 1. Pinned candidates / source authorities (read-only; verified at preflight)

- SPF-AM-UNIFIED-MATTER-CORE-1: content `5ae0b88e77c14468bfbbf8ecee3739a15553cd5c`, manifest `4dc76d5e38a2fb0425ae608d1ae73b7b4231f1c3`, handoff `b9582e2bd83840fd21ba852cd843882cf9cf3415` (baseline of this worktree).
- SPH-ADAPTIVE-WORLD-WATER-RD-1: `1d30178d4d621edb0cf54ff137e4eed317d905ba` (archive manifest; content candidate `1c703a00`; worktree `Game-SPH-ADAPTIVE-WATER-RD-1`); known FAILs preserved: B2 resting bath (vmax 11.45 cm/s, pressure error 87.6%), B4 SPH dam break (front error 75.5%); production SPH stepping OFF.
- SMS-RD1-RD2-REMEDIATION-1: `0313e4ebf0d18251c3908dcce2105a9e6d46e231` (content `d2152ab1`; `REMEDIATION_CANDIDATE_LOCAL · REVIEW_PENDING`; Gate B FAIL: PD NOT_REACHED/FEM FAIL; Gate C FAIL; D/E/F PARTIAL; fracture objectivity open; solver not selected).
- Game baseline `edf378e7`: `WaterSphCore.h/.cpp`, `MaterialProfile.h/.cpp`, `MaterialStateComponent.h/.cpp`, `RunePhysicsTypes.h`, `RuneEffects.h`, `RuneMatrix.cpp`, `RuneEffectSolver.cpp`, `RunePhysicsComponent.h/.cpp`, `PhysicalUnits.h`, `ZoneBodyPersistence.cpp`, `Game/docs/data/materials.csv` (Water row id=Water: rho 1000, cp_s 2217, cp_l 4217, cp_g 2067, Tm 273, Tb 373, Lf 350016, Lv 2350080, kth 0.6; approved catalog authority per AM-SPH freeze decision; PROPERTY_SOURCE_SPLIT remains open).
- SPF `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8` (matter separation core sha256 `3e38b06ea53aa9471fc4b8a82668e85bd3786389a738f62ed5de0b544675bb30`); SAR `20b3162ca1ce0ee64bca16523cc376f42d8fab24` (`SAR_SCHEMA_MATCH=false`, `actuator_grant=NONE_IN_THIS_GATE`); AM-SPH worktree `de40b0c4aa66c237bbd8961d499fc17f162c620d` (production stepping OFF); ARS `f7a0f5334cdf2386c60c95ef5162bf5f51074d6f` (representation only/open blockers); WGS `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa` (TEST_ONLY candidate); WMS `d46865db81fd4430a82ced03110fbd3233087123` (`WMS_INTEGRATION_READY_BLOCKED`, confirmed scope only, do not rewrite tree IDs).

## 2. Precision representation candidates (all emulated on CPU unless stated)

1. `FP64_REF` — IEEE-754 binary64; reference path.
2. `FP32` — IEEE-754 binary32, rounded after every arithmetic step/op.
3. `FP16` — IEEE-754 binary16 storage/compute emulated in software (Python struct/numpy or C++ software conversion); **emulation is not hardware acceleration**; overflow to inf / underflow to subnormal/zero must be explicitly detected and reported, never clamped silently.
4. `BF16` — bfloat16 (1+8+7 bits) software round-to-nearest-even; range as FP32, precision 8 bits; emulated.
5. `FIXED_INT16/32/64` — fixed-point with explicit per-field/block scale and round-to-nearest; overflow/saturation counted and reported (never hidden); signedness explicit.
6. `QUANT_STEP` — round state to integers or 0.1/0.01/0.001 (per candidate field, never a global rule), with `round_every_step` and residual-preserving variants compared.
7. `MIXED_FP32_FP64RES` — FP32 stored state plus FP64 residual accumulator (residual committed/used when it exceeds storage ulp or on flush); single owner of state+residual; no double count.
8. `LOCAL_FRAME` — origin+local coordinates (FP32 local values + FP64/high-precision origin, or int64 fixed at declared scale) to avoid world-coordinate cancellation.
9. `BLOCK_SCALED` — per-block shared exponent/scale + narrow payload (FP16/int16) with explicit scale metadata; used for thermal/energy/position blocks where block range is bounded.

Rules: FP16 storage != FP16 compute (report separately where a representation stores FP16 but computes in FP32). Software emulation != hardware acceleration. FP64 is not automatically truth: analytic/Decimal/rational oracles are ground truth where available; for SPH/SMS only FP64 reference is used and model FAILs are preserved.

## 3. Field inventory scope (Gate B)

For each field/compute path of SPF/AM/SPH/SMS/WMS/WGS/ARS/SAR and candidate `mc.state.v1`, document in `PRECISION-MATRIX.csv`: units, physical/observed range, dynamic range, accumulation behavior, critical thresholds, current type (from source), single owner, reducibility, decomposition category (UI / serialization / active-state storage / intermediate arithmetic / accumulator), and final recommendation (`KEEP_FP64` / `FP32` / `MIXED` / `QUANTIZED_CANDIDATE` / `BLOCKED`). Source types must be verified from files (e.g. `FMaterialProfile` floats; `WaterSph` mixed double `FVector`/`double MassKg,TemperatureK,EnthalpyJ` + float `MassKg/Density/Pressure/EnergyJ`; `FFieldState`/`RuneTuning` floats; SPF doubles; WMS JSON integer revisions/epochs + SHA-256 strings; WGS uint/int seeds/ids; SAR integer MEMORY/MB; ARS presentation-only). Do not invent types.

## 4. Error budgets and observability justification (Gate C, frozen)

Budgets are derived from observable physics/gameplay thresholds and must not mask model error:
- Temperature (active state): absolute error vs oracle ≤ `1e-3 K` (10× below SleepTemperatureToleranceK 0.01 K and far below phase-plateau observability; R2 shows 0.01 K display quantization 260.18 K; 0.037 K/step weak heat must be preserved: 0.037 K is 37× the budget per single step). FP64 target residual ≤ `1e-6 K` over declared runs.
- Phase fractions/partial phase: absolute error ≤ `1e-4` (HUD ice/vapor observability integer % = 0.01; keeps boundary timing unchanged at declared step); phase label and transition step must match oracle exactly (no wrong phase); events must not reorder.
- Enthalpy/energy for active state/closed cycles: integral drift ≤ `1e-2 J` per 1 kg water trajectory (0.01 J ~ 2.4e-6 K; << 1 J cast/ignite margins; << 350016 J latent), relative ≤ `1e-9` for FP64 reference; h references per kg ≤ `1e-3 J/kg`; latent transfer error ≤ `1e-3 J`.
- Mass/ledger: total-mass absolute error ≤ `1e-6 kg` (1 mg) for ledgers containing 800000 kg + 512×0.008 kg; mass relative ≤ `1e-12` for reference. Micro-grain 0.008 kg must not be lost (float32 at 8e5 loses it: ulp 0.0625 kg).
- Position/COM: local active physics position absolute ≤ `1e-2 cm` (100× below grain radius 2 cm / contact proximity 10 cm, visible deformation threshold); COM ≤ `1e-6 m`; world-coordinate accuracy across 1–2 km map must be evaluated with local frame (FP32 world at 2 km has ulp ~0.012 cm > 0.01 cm; local frame required candidate). Quantization 0.01/0.001 cm candidates evaluated per field.
- Momentum/angular/inertia: momentum/angular conservation absolute ≤ `1e-9 kg·m/s`, `1e-9 kg·m²/s`; inertia relative ≤ `1e-6`; K/energy ledger ≤ `1e-6 J` for reference.
- Rune fields/cost: field deltas (Fehu/Isa/Raidho constants) exact integers with zero tolerance (order/grouping classification exact); cast-mapped temperature ≤ `1e-4 K` for R2 points; shock threshold comparisons (80 preview, fracture 30/50/120/999) must not flip; resonance cost sum(M^1.2) relative error ≤ `1e-6`, resonance tracked separately from material temperature.
- SPH/SMS/adaptive: precision change must not promote known FAILs (SPH B2/B4 remain FAIL; SMS Gate B/C FAIL + REVIEW_PENDING; fracture solver not selected). Adaptive transitions must keep hysteresis (upgrade >0.8×budget, downgrade <0.2×budget with hold 5) and bounded transition count; mass/energy/COM drift within budgets above across ≥50 refine/coarsen + unload/reload cycles; microstate loss declared.
- Domain/overflow: any inf/NaN/overflow/silent saturation on a claimed-valid path fails that representation; explicit counted refusal/saturation may be proposed as guarded candidate only, never hidden clamp. Conversion error must be measured separately.

FAIL rules: a criterion fails if any declared budget is exceeded, any oracle parity check fails, any overflow/NaN/negative mass/energy creation appears on a claimed-valid path, any mutation is undetected, determinism across 3 repeats fails, or manifest/clean-status fails. A failed representation gets lower recommendation or BLOCKED; FAIL is preserved in evidence, never overwritten by tuning.

## 5. Experiment matrix (predeclared)

E1 weak heat accumulation: 1 kg water-like thermal accumulator, delta 0.037 K/step (and equivalent 0.037·cp·m J/step); alternating signs and same-sign; N = 10^2, 10^3, 10^4, 10^5, 10^6 steps; all representations; exact analytic oracle (alternating net 0, same-sign N·0.037); record drift, slope, first-failure N, overflow.
E2 thermal phase: 50 freeze/thaw cycles 293→260.17572→293 K + partial fusion/vaporization states, approved Water properties, latent Lf/Lv; FP64 reference + Decimal analytic oracle; reps including FP16 J/kJ/MJ scaling, BF16, FP32, fixed µJ/mJ, residual accumulator; record H drift, phase timing/order, fraction error, FP16 overflow.
E3 rune precision: Fehu/Isa/Raidho solo/pair/triple, AB/BA, grouping chain vs separate casts, material response, R2 observation values, resonance cost ∑M^1.2; compare reps; exact integer field classification; event/phase threshold margins (e.g. 375.06 vs 373 boiling); resonance contribution isolated.
E4 contact + diffusion: two-body contact (Water 1kg 350 K + Water 2kg 300 K exact linear ODE; Copper+Water phase contact oracle) and 1D sine diffusion 3 grids; reps incl fixed/local/block-scaled; record T/e/H errors, L2, event timing, drift, finite checks.
E5 separation/merge/adaptive water ledger: SPF separation reuse mass/COM/inertia/p/L/energy values vs FP64 reference and analytic cube oracle; merge/split inelastic; weak mass ledger 800000 + 512×0.008 kg; coordinate scales 0/512/2000/100000 m local vs world; stable IDs/lineage exact; fixed/float candidates; record error/overflow.
E6 adaptive representation: ≥50 refine/coarsen + unload/reload cycles with precision transitions (FP64→FP32→MIXED/residual→downgrade), hysteresis, single owner, transaction prepare/commit/abort/replay/reload, residual accounting, no double count; measure metadata/residual bytes, conversion cost, worst-case O(N), RAM peak, serialization bytes, p50/p95, throughput, 3 repeats; compare same physical task fixed-FP64 vs adaptive at ≤ same error budget.
E7 SPH known-fail preservation: cite SPH-ADAPTIVE B2/B4 FAIL; run precision variants of resting-bath/dam-break reference scenario (or imported read-only model) with FP64/FP32/fixed/residual; require status remains FAIL (no promotion by precision), record vmax/pressure/front errors and overflow.
E8 SMS within verified models only: 1D elastic bar/uniaxial damage threshold timing precision sensitivity; mark SMS REVIEW_PENDING/Gate B FAIL; no fracture solver claim or SMS PASS; record threshold/time drift and overflow.
E9 extreme domain/representation checks: overflow/underflow/cancellation/NaN/signed/saturation/conversion (FP16 energy >65504 overflow, bf16 range, int16/int32 overflow, negative mass/sign, 0.1/0.01/0.001 step rounding, unit conversion cm↔m), real C++ `sizeof` structs, hardware-vs-emulation note.

## 6. Adaptive representation / contract candidate (Gate E)

Precision is a representation field in the candidate state envelope (not ratified): `precision_level`, `residual`, `owner`, `revision`, `epoch`, `metadata_bytes`, `microstate_loss_declared`. Transitions are transactions: prepare/commit/abort/replay; exact repeat = NOOP, same tx different payload = conflict, stale revision/epoch = refuse unchanged; single owner; no hidden duplicate state; residual carried across conversion and not double counted; downgrade only on hysteresis; reload/cold restore deterministic; lost microstate never claimed recoverable. Metadata/residual cost and conversion cost measured; worst case O(N) per pass; GPU NOT_RUN.

## 7. Mutation suite (Gate F, real computation path)

At least: dropped residual, hidden overflow clamp, wrong scale factor, damage reset, double heat/energy count, wrong sign, rounding every step, phase threshold shift, invalid owner/precision transition. Each must be detected by ≥1 declared oracle criterion; clean path passes; 3 deterministic repeats; raw evidence saved; negative results preserved.

## 8. Deliverables (Gate H)

`REPORT.md`, `SPEC.md` (+change history), `SPEC.json`, `SPEC.sha256`, `PRECISION-MATRIX.csv`, `ERROR-BUDGET.md`, `BENCHMARKS.csv`, `CONTRACT-CANDIDATE.md`, `OPEN-BLOCKERS.json`, `CODEX-HANDOFF.md`, `REPRODUCE.md`, `tests/`, `tools/`, `evidence/` raw JSON/CSV, `manifest.json` (git blob + raw/LF SHA-256), handoff commit record. Final recommendation per field: KEEP_FP64 / FP32 / MIXED / QUANTIZED_CANDIDATE / BLOCKED. Independent review of exact SHA required — status `REVIEW_PENDING`.

## 9. Change history

- v1 (frozen before implementation): initial predeclaration; no post-result criterion changes.
