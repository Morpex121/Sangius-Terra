# SPF-AM-UNIFIED-MATTER-CORE-1 — FROZEN SPEC (predeclared before implementation)

Status: `SPEC_FROZEN_PRE_IMPLEMENTATION`
Baseline: `master @ edf378e7f6949f5e3a51b5ea863ffaf34461367d` (worktree `C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore`, branch `terralab/spf-am-unified-matter-core-1`)
Isolation: docs/R&D-only package; no production `Game/Source`, `Config`, `Content` change; CPU-only; no UE/UBT/GPU/Monolith; no merge/push of foreign branches.
Change log: this file is frozen and committed FIRST, before prototype/tests/evidence. Later changes must be recorded below with reason; post-result criteria changes are forbidden (a failed criterion is reported FAIL, not tuned away).

## 0. Purpose and scope

Establish a unified, testable contract over existing SPF, AM, SPH, SMS, WGS, WMS, ARS, SAR and rune-field authorities; deliver an isolated portable CPU reference candidate + evidence for later Alpha14 integration. This is research PASS_SCOPED only — not game/production acceptance, not UE verification, not contract ratification.

In scope:
- Gate A: physical-authority inventory, property-source split, legacy initialization/read hazards.
- Gate B: this frozen SPEC (state model, dimensions, oracles, criteria, calibration/holdout split).
- Gate C: numerical thermodynamics experiments (R2 regression, analytic oracle, melting/boiling/partial phase, 50 cycles, contact, 3 resolutions/dt).
- Gate D: reuse SPF material separation core (split), add tested merge/join semantics (MCS synthetic interface), identities/lineage, transactional rollback.
- Gate E: rune field composition for actually available operators Fehu/Isa/Raidho (44-rune enum audited; no invented effects), R2 observations treated as observations only.
- Gate F: subsystem contract map and candidate state-transfer transaction (existing vs proposed vs BLOCKED).
- Gate G: portable CPU reference core (Python + compiled C++17 parity), benchmarks, determinism, mutation tests with real-path faults.
- Gate H: handoff package under `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/`, manifest with raw/LF SHA-256 and git blob IDs, REVIEW_PENDING.

Out of scope / explicitly NOT claimed: production SPH stepping, UE/RHI/GPU FPS, physical cutting law/kerf, universal bond strength, chemical mixing/reaction equivalence, WMS tree ID rewrite, SMS solver selection or fracture-objectivity closure, actuator grants, owner ratification, independent review (remains REVIEW_PENDING until external check).

## 1. Pinned baseline and source authorities (read-only)

Git worktree pins observed at preflight:
- Game master HEAD = `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; clean separate worktree created from it.
- SPF = `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8` (SPF-INTEGRATION-READINESS-1); matter-separation reference module pinned by SHA-256 in manifest.
- SAR = `20b3162ca1ce0ee64bca16523cc376f42d8fab24` (SAR-SPF-AUDIT-REMEDIATION-1; MEMORY/MB observe-only; SAR_SCHEMA_MATCH=false; actuator_grant=NONE).
- AM-SPH worktree HEAD = `de40b0c4aa66c237bbd8961d499fc17f162c620d` (candidate `377004545ea54cff1089f810b3b72f3162b5c713` frozen for central integration with open blockers).
- ARS = `f7a0f5334cdf2386c60c95ef5162bf5f51074d6f` worktree HEAD; source-tested 1747a35d...; frozen with open blockers, external contracts NOT_VERIFIED.
- SMS = `0313e4ebf0d18251c3908dcce2105a9e6d46e231` (manifest commit); REPORT status REMEDIATION_CANDIDATE_LOCAL · REVIEW_PENDING; Gate B FAIL, Gate C FAIL, Gate D/E/F PARTIAL.
- WGS = `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa`; candidate source `291facc1...`; WGS_INTEGRATION_CANDIDATE_READY (TEST_ONLY offline scope).
- WMS = `d46865db81fd4430a82ced03110fbd3233087123`; WMS_INTEGRATION_READY_BLOCKED; accepted historical code `89026028...`; current candidate `ca098220...` blocked review; confirmed scope not universal persistence.
- Game catalog CSV authority: `Game/docs/data/materials.csv` (5286 rows, 38 columns), approved by owner decision recorded in AM-SPH-FINAL-INTEGRATION-FREEZE-1 as target property authority; migration implementation separate.

Facts are extracted by scripts from these sources with file/line/commit/blob references; values not found in a source are BLOCKED/UNKNOWN, never guessed.

## 2. State model (canonical candidate units: SI doubles)

A matter state is a versioned envelope with identity/revision and optional solver-specific fields. Mandatory/optional split is explicit (not every field is mandatory for every solver):

Core (thermal/mechanical/transactional prototype):
- `state_id` (stable string), `revision` (uint, monotonically increasing), `schema_version` ("mc.state.v1").
- `components`: list of {`material_id`, `mass_fraction`, optional `phase`, `temperature_K`, `specific_enthalpy_J_per_kg`} summing mass fractions to 1 ± 1e-12; `mass_kg` > 0 finite; `total_enthalpy_J` = Σ m_i h_i (extensive, double).
- `volume_m3` > 0; `density_kg_m3` = mass/volume (checked); optional per-component volume.
- Reference state: `h_i(T=0 K) = 0 J/kg`, piecewise linear sensible heat with constant `cp_solid/cp_liquid/cp_gas` and latent plateaus `L_fusion`, `L_vaporization` at `T_melt`, `T_boil`. No pressure dependence is modeled unless a valid model is explicitly supplied; pressure/pV work is `NOT_MODELED` (no invented EOS).
- Derived thermal state: `temperature_K` from `h`; `phase` in {Solid, Liquid, Gas, Plasma(not modeled)}; `solid_fraction`, `liquid_fraction`, `gas_fraction` in [0,1], summing to 1; partial fractions linear across the fusion/boiling plateau.
- Linear momentum `p = (px,py,pz)` kg·m/s; angular momentum `L_about_origin` kg·m²/s; center of mass `com_m` m; velocity `v = p/m` m/s; `inertia_tensor_kgm2` optional (computed by separation core).
- Optional matter-structure fields (present for SMS/separation consumers only): `damage` scalar [0,1] (0 intact, 1 fully damaged), `plastic_deformation` scalar ≥ 0, `lineage` list of source IDs, `bond` list of synthetic MCS links {a,b,kind in {CONTACT,BOND,SEPARATE},strength="NOT_MODELED"}.
- Ledger: append-only entries {`event`, `source`, `delta_energy_J`, `delta_mass_kg`, `revision_before`, `revision_after`, `operation_id`}; energy sources/tags (Cast, Contact, Cooling, Reaction, InelasticMerge, Latent) are bookkeeping tags, never additional physical energy.

Explicit distinctions (Gate B): internal energy U vs enthalpy H; stored model quantity is enthalpy-like H_ref (heat at constant pressure). ΔU vs ΔH differs by Δ(pV); pV work is NOT_MODELED for condensed phase (documented approximation ΔU≈ΔH incompressible/constant-volume, and NOT claimed for gas pressure dynamics). Heat Q is energy in transit; external work W; dissipation/numerical residual are reported separately; history tags add no energy. Cast/Contact/Cooling history is accounting, not extra energy.

## 3. Property sources and no-silent-fallback rule

Two property sets are represented for the Water R2 audit:
- `APPROVED_SPF_CATALOG_WATER` (target authority): row `Water` in materials.csv: rho=1000, cp_s=2217, cp_l=4217, cp_g=2067, T_melt=273, T_boil=373, Lf=350016, Lv=2350080, kth=0.6; SI units.
- `LEGACY_MAKE_WATER_PROFILE`: MakeWaterProfile(): rho=1000, cp_s=2090, cp_l=4217, cp_g=2020, T_melt=273.15, T_boil=373.15, Lf=334000, Lv=2260000, kth=0.6. Reported side-by-side; NEVER used to tune APPROVED results.
Legacy profile defaults: Temperature_K=293, Phase=Solid, SolidFraction=1, InternalEnergy_J=0 before first AddHeatEnergy; first AddHeatEnergy lazily initializes E = mass*H(T). Reading Phase/SolidFraction before initialization returns stale Solid/1 (invalid Liquid at 293 K). Core must initialize from T/h explicitly; invalid reads return structured errors, no silent fallback. Requirement: result records must reject unknown material/phase/unit with error code, not default.

## 4. Independent oracles and calibration/holdout split

Calibration (allowed inputs; no fitting): approved CSV property values and definitions of H(T)/phase segments (declared physics law). Observation R2 (1 kg water 293→260.17572→293 K; 11Q 375.06 K Gas vs 1Q1Q 358.65 K Liquid) is a regression observation, NOT a physical standard; parameters are NOT tuned to it.

Holdout (never used to set any constant or tolerance): 50 freeze/thaw cycles; heating through melting and boiling with partial phase; contact of two isolated bodies with different cp; zero flux at equal T; phase transition with heat transfer; 3 spatial resolutions/time steps; separation of homogeneous/mixed/heterogeneous bodies; merge inelastic ledger; invalid transaction rollbacks; mutation tests; C++ parity; benchmarks.

Independent oracles (separate code paths, do not import core formulas):
1. Analytic piecewise enthalpy/phase oracle in `tools/analytic_oracle.py` using closed-form segment algebra and bisection for contact equilibrium, written independently of core.
2. SPF `matter_separation.compute_cut` pinned external reference for geometry partition, plus exact `fractions.Fraction` analytic cube cut oracle.
3. Rune field oracle = source-constant parity model derived from `RuneMatrix.cpp`/`RuneEffects.h`; parity verified against extracted source constants (not against a re-implementation of a mutated formula).

Criteria (pass computed from evidence, not hardcoded):
- T1 entropy/enthalpy: H(T) strictly nondecreasing; outside plateaus reversible; plateau heat equals exact m*L at T_melt/T_boil.
- T2 phase: partial fractions correct linear; at boiling plateau gas fraction rises 0→1 while T=T_boil; solid=0.
- T3 conservation: closed system |ΔH_total| ≤ max(1e-9 J, 1e-12*|H|); contact zero flux at equal T exactly 0; phase transition totals match oracle rel ≤1e-9.
- T4 R2 regression: core initialized at 293 K Liquid (solid_fraction=0) before first read; cooling to 260.17572 gives Solid/1.0; heating back gives 293/Liquid; energy reverse residual ≤1e-9 J; approved vs legacy values reported side-by-side; oracle parity rel ≤1e-9.
- T5 resolution/dt: diffusion L2 error monotonically decreases across 3 grids, observed order ≥1.5; contact final T error decreases monotonically with 3 dt refinements; no NaN/Inf, no negative mass, no spontaneous energy in any run.
- T6 50 cycles: no drift |ΔH| ≤ 1e-9 J; mass constant exactly (≤1e-12 rel); phase returns; no NaN.
- T7 separation (SPF core): homogeneous/mixture/heterogeneous cuts mass/volume/COM/inertia/invariants within SPF tolerances; input unchanged; invalid ops refuse atomically with no partial children.
- T8 join/merge: mass sum rel ≤1e-12; momentum & angular momentum about origin conserved abs ≤1e-9; K_before - K_after = dissipated heat added to ledger within 1e-9 J; damage/plasticity carried per declared rule; ID/lineage stable; replay idempotent; invalid transaction no partial commit; mechanical bond != mixing/chemical reaction (components stay separate).
- T9 rune parity: Fehu/Isa/Raidho solo/pair/triple/AB/BA/repeat/grouping values equal source constants within 1e-9; classification (order-dependent vs equivalent) computed per case; R2 numbers recorded only as observation.
- T10 C++ portability: C++17 compiles clean with clang++ (exit 0), parity vs Python rel ≤1e-9 on grid, deterministic bitwise over 3 repeats.
- T11 mutations: each injected fault in the real computation path is detected by ≥1 oracle criterion; restored run passes; record boolean computed from test outcomes.
- T12 performance/memory: p50/p95 from ≥3 repeats (after warmup) for Python and C++; actual process memory and serialized JSON bytes reported separately; scaling sizes 1/10/100/1000; no GPU FPS extrapolation.

Tolerances: double precision; energy abs 1e-9 J / rel 1e-12; temperature abs 1e-9 K; oracle rel 1e-9; separation uses SPF spec tolerances (vol rel 1e-9/mass rel 1e-9/COM abs 1e-9/momentum & angular abs 1e-9); C++ parity rel 1e-9.

## 5. Experiment matrix (predeclared)

C-A: R2 regression 293→260.17572→293 (approved + legacy comparison; oracle).
C-B: heating through melting 260→300 with steps; partial phase at mid-fusion H; boiling 360→380; partial phase mid-vaporization; cooling reverse.
C-C: 50 freeze/thaw cycles (293→260.17572→293 repeated) with H/phase/mass tracking.
C-D: contact two isolated bodies: (i) water 1 kg 350 K + water 2 kg 300 K different masses/cp (choose Water + Copper from approved CSV); (ii) equal T zero flux; (iii) hot Copper 500 K + Water 1 kg 260 K crossing water fusion (phase transition with heat transfer); 3 dt refinements.
C-E: 1D heat diffusion 3 grids N=10/20/40, dt=0.2*dx²/α, exact sine-mode oracle; L2 errors and observed order.
C-F: initial-state-before-first-read / legacy defect mirror.
D-A: SPF cut homogeneous cube central/off-center; mixture Water+Copper cut; heterogeneous regions.
D-B: merge two parts inelastic (com velocities), K loss ledger; repeated merge/split; dust/deletion tombstone; double-count; invalid rollback.
E-A: rune matrix for Fehu/Isa/Raidho combinations; AB/BA; chain vs separate casts; repeat/grouping; initial T, material, resonance factor, dt independence; R2 observation energy requirements.
E-B: source-constant extraction parity and 44-rune enum audit.
F-A: contract/authority matrix and state transfer transaction prepare/commit/abort/replay/stale.
G-A: Python+C++ parity, determinism, benchmark, memory; mutation suite (8 faults: wrong unit, double-count heat, mass loss, wrong phase, damage reset, stale revision, repeated transaction, wrong property source).

## 6. Change history

- v1 (frozen before implementation): initial predeclaration; no post-result changes.
