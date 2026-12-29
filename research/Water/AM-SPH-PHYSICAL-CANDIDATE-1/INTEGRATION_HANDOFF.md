# AM-SPH-PHYSICAL-CANDIDATE-1 — self-contained handoff to Codex

Status: **`OFFLINE_VERIFIED_PENDING_OWNER_AND_UE_REBASELINE`**. Production SPH stepping **OFF**.
No Game production source changed; no merge/push; no UE/UBT/RHI/Monolith run (`LEASE_BLOCKED`).
Owner report (RU): `REPORT.md`. Manifest: `manifest.json`. Dependency map: `DEPENDENCY-MAP.json`.

## 1. Candidate lineage / scope

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`
- Branch: `terralab/am-sph-physical-candidate-1`
- Base commit: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (includes accepted diagnostic preflight)
- Predeclared spec commit: `77879ebc3889f16bc2ae305d4e4f9e42d20a27e2`
- Implementation/research commit: `5de008ae`; contracts commit: `53d59a13`; review remediation
  commit (C2 per-substep policy, tolerance grouping, gravity/T10 matrix, SAR/WMS checks):
  `37700454`; reviewed candidate SHA `377004545ea54cff1089f810b3b72f3162b5c713` (manifest
  `candidate_commit`); final docs/evidence commit SHA in handoff message.
- **In scope v1:** C1 force inside uniform patch (OPT-F1), C2 uniform-patch policy with atomic
  `MIXED_RESOLUTION_UNSUPPORTED` refusal (OPT-M2), local CFL with explicit work-budget refusal
  (OPT-C1/C2), standalone C++17 reference candidate + native tests, independent Python oracle, SPF
  committed-reference parity, legacy CFL reproducer, REST/topology research, migration/WMS/ARS/SAR
  contract proposals.
- **Exclusions:** production stepping, UE port/runtime, mixed-resolution physics, EOS/integrator
  change, physical dissipation/sleep closure, foreign repo edits, runtime bridges/actuators,
  automatic coarsening, material migration implementation.

## 2. Mathematical specification (frozen; full text `MATH-SPEC.md` + `SPEC.json`)

- SI double precision: m, kg, s, m/s, m/s², kg/m³, Pa, J; fixed `H_i=2r_i`, `H_ij=max(H_i,H_j)`.
- Poly6 `W(r,H)=315/(64πH^9)(H²−r²)^3`, `grad_i W=−945/(32πH^9)(H²−r²)²(x_i−x_j)`; Tait
  `P=B((ρ/ρ0)^γ−1)` B=2000 Pa γ=7 ρ0=1000; `u(ρ)=(B/ρ0)[(s^{γ−1}−1)/(γ−1)+1/s−1]`.
- C1 density `ρ_i=m_iW(0,H_i)+Σ_{j≠i}m_jW(r_ij,H_ij)`; C1 force
  `F_i=−Σ_{j≠i}m_i m_j(P_i/ρ_i²+P_j/ρ_j²)grad_iW(r_ij,H_ij)`, pair applied opposite.
- C2 policy: same class if `|H_i−H_j|≤1e-9 max(H_i,H_j)`; interacting if `d<max(H)` strict;
  any interacting mixed pair -> atomic `MIXED_RESOLUTION_UNSUPPORTED` (no physics computed/state
  publication); gap `d≥max(H)` allowed `SEPARATE_RESOLUTIONS_NO_OVERLAP`; near pair `d≤1e-9 m`
  -> `REFUSED_NEAR_COINCIDENT_PARTICLES`. Policy is re-checked on the tentative post-integration
  state before post density/EOS publication each substep: if a SEPARATE gap closes into mixed
  overlap during a substep, that substep is rolled back atomically and `MIXED_RESOLUTION_UNSUPPORTED`
  is returned with conflicts (state at last completed substep). Resolution classes are grouped by
  the declared relative tolerance (not printf keys), so near-equal supports within `1e-9*max(H)`
  remain one uniform class.
- Integrator retained explicit kick-drift Euler `v←v+a·dt_sub; x←x+v·dt_sub` (integrator change
  NOT authorized); boundary FBox same production semantics in SI (impact threshold 1 m/s, e=0.2).
- Local CFL per substep: `dt_acoustic=0.4 H_min/c_max`, `dt_advective=0.4 H_min/v_max`,
  `dt_viscous=0.125 H_min²/ν`, `dt_accel=sqrt(0.25 H_min/a_max)`; safety 0.8; post-substep
  acoustic ratio ≤1 else `CFL_POST_CHECK_FAILED` (atomic substep restore); budget refusal
  `CFL_WORK_EXHAUSTED` reports remaining time/substeps/visits, never overrides CFL.
- Transitions: explicit SPLIT/MERGE proposal only; result-config policy first; M/P/L about origin
  tol `max(1e-12, 1e-12·max(1,|before|,|after|))`; invariants fail -> atomic refusal; allowed
  reports `delta_U_J`, `pressure_energy_jump_Pa`, `compensation_J=0`, safe_for_auto=false.

## 3. R0 legacy vs C1/C2 candidate comparison (evidence-backed)

| Aspect | R0 legacy production | Candidate C1/C2 + local CFL |
|---|---|---|
| density/force | `W(H_j)` / common-H `(P_i+P_j)/(ρ_iρ_j)gradW(maxH)` | symmetric pair support `W(H_ij)`, variational C1 `(P_i/ρ_i²+P_j/ρ_j²)gradW(H_ij)` |
| instantaneous power residual (F1 pair) | normalized `4.277e-3` (`evidence/oracle-parity.json`) | `9.0e-17` (native/residual 0); FD force vs −dU/dx `3.18e-10` |
| mixed resolution | computes mixed physics | atomic `MIXED_RESOLUTION_UNSUPPORTED`; state unchanged |
| CFL | HMax, N once; legacy fixture acoustic ratio `2.567` on compressed uniform | independent per-substep limits; accepted ratios `≤0.8` start/`≤1.0` post; violent fixture explicit `CFL_POST_CHECK_FAILED` (1.02894) |
| energy | D2 fixed; tests historical blocked | closed patch dE order `0.959/0.980`, finest `6.83e-4 J` (explicit Euler, first order) |
| parity | historical own tests | Python oracle max rel `1.45e-16`; SPF C1 committed parity `6.07e-16..1.38e-15`; SPF C2 policy 5/5, transitions match (`delta_U −0.407124104 J`, pressure `+20.59121333 Pa`) |
| REST | known-red 497/512 etc; R0 mirror bath 26/27 active vmax 11.29 cm/s with tuned viscosity, 24/27 vmax 221.75 cm/s without | no dissipation model; candidate C1 with gravity −9.8 m/s² bath 27/27 active vmax `0.9486 m/s`, L-column 64/64 vmax `1.019 m/s`; sleep/REST criteria untouched, no zeroing; gravity Ug nonzero |

## 4. Minimal API example (standalone candidate core; not linked into UE)

```cpp
#include "candidate/sph_candidate.h"
using namespace WaterSphCandidate;
Core C;
C.Particles = {
  {1, Vec3(0,0.011,0.007), Vec3(), 0.008, 0.02, 0, 0},
  {2, Vec3(0.03,0.011,0.007), Vec3(), 0.008, 0.02, 0, 0}}; // equal H uniform patch
PolicyResult P = C.EvaluateState();      // UNIFORM_INTERACTION_SUPPORTED
StepResult S = C.Step(1.0/60.0);         // local CFL substeps; explicit status/refusals
// mixed pair: change pid2 radius to 0.04 -> EvaluateState/Step return MIXED_RESOLUTION_UNSUPPORTED
// and state remains byte-unchanged (no density/force publication).
```
UE port proposal: keep Game storage cm/float, add candidate path behind default-OFF flag, explicit
unit constants and float-safe parity tolerances; see `UE-REBASELINE-PLAN.md`.

## 5. Tests, evidence and exact offline commands

All checks passed (`evidence/offline-summary.json`, exit 0). Run from worktree root:
```powershell
powershell -ExecutionPolicy Bypass -File Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/tools/build_native.ps1
$tmp = "C:\Users\Hasee\AppData\Local\Temp\opencode\am-sph-cand"
& "$tmp\candidate_tests.exe" --out Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/evidence/native-tests.json
& "$tmp\candidate_tests.exe" --emit-fixtures Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/evidence/candidate-fixtures.json
& "$tmp\research_runner.exe" --out Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/evidence/rest-research.json
$g = "Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1"
python -B "$g/tools/oracle.py" --fixtures "$g/evidence/candidate-fixtures.json" --out "$g/evidence/oracle-parity.json"
python -B "$g/tools/spf_parity.py" --fixtures "$g/evidence/candidate-fixtures.json" --native-results "$g/evidence/native-tests.json" --out "$g/evidence/spf-parity.json"
python -B "$g/tools/legacy_cfl_compare.py" --out "$g/evidence/legacy-cfl-reproducer.json"
python -B "$g/tools/rest_research_compare.py" --rest-research "$g/evidence/rest-research.json" --out "$g/evidence/rest-research-comparison.json"
python -B "$g/tools/material_migration.py" --out "$g/evidence/material-migration.json"
python -B "$g/tools/wms_contract_check.py" --out "$g/evidence/wms-contract.json" --write-fixtures
python -B "$g/tools/ars_contract_check.py" --out "$g/evidence/ars-contract.json" --write-fixtures
python -B "$g/tools/sar_contract_check.py" --out "$g/evidence/sar-contract.json" --write-fixtures
python -B "$g/tools/summarize.py" --out "$g/evidence/offline-summary.json"
```
Evidence: `evidence/native-tests.json`, `candidate-fixtures.json`, `oracle-parity.json`,
`spf-parity.json`, `legacy-cfl-reproducer.json`, `rest-research.json`,
`rest-research-comparison.json`, `material-migration.json`,
`wms-contract.json`, `ars-contract.json`, `sar-contract.json`, `offline-summary.json`, build/run
logs. Native tests cover T1,T2,T4,T5,T6,T7,T8,T9,T11; T3 parity via oracle/SPF scripts; T10 research
in `rest-research.json` + `rest-research-comparison.json` + `REST-TOPOLOGY-RESEARCH.md` (R0 mirror
with/without baseline viscosity plus candidate C1 gravity columns; no sleep/viscosity in candidate).

## 6. Contracts / migration plan (proposal only, owner ratification required)

- **Material catalog**: SPF `Data/Materials/materials.csv` @ `d737d47...` is target authority;
  `water.catalog_v1` fingerprint `7fafe215...`, `water.legacy_make_v1` `f84fd49c...`; explicit
  migration receipts/energy-shift decision or preserve-energy temperature solve; no silent
  replacement; see `contracts/MATERIAL-CATALOG-MIGRATION.md`.
- **WMS water provider**: schema `contracts/wms_water_provider.snapshot.v1.schema.json`; snapshot
  includes volume/particles/frozen cells/ledger aggregates/profile ref; ownership/quiescence/
  mutation admission/quiescence fence/restore staging/rollback/conservation (FrozenCells subset of
  Volume.MassKg, never double-counted); no WMS worktree edit.
- **ARS read-only visual port**: schema `contracts/ars_water_visual_snapshot.v1.schema.json`;
  stable entity_id/generation/visual_revision/state_revision, invalidation, tombstones, NoCollision
  visual-only, no physics authority; no ARS worktree edit.
- **SAR read-only telemetry/budget**: schema `contracts/sar_am_telemetry_budget.v1.schema.json`;
  SPF-SAR-2.1 status/unit vocabulary, MEMORY/MB-only proposal, `cfl_override=false`,
  `physical_caps_modified=false`, actuator NONE; maps only to existing SimLoadGovernor levels
  0..3; no runtime bridge/actuator.

## 7. Dependency map / blockers / rollback

- Pins observed read-only: SPF `d737d47a...` (C1/C2 committed blobs), SPF-SAR v2.1 tag
  `4333410...`, SAR `20b3162c...`, WMS `d46865db...`, ARS `538e9766...`; details in
  `DEPENDENCY-MAP.json` + `evidence/spf-parity.json` hashes. Foreign worktrees untouched.
- Blockers: LEASE_BLOCKED (no UE evidence); REST non-termination / no physical dissipation model;
  merge/split Uc jump policy owner decision; integrator unchanged (first-order energy drift);
  contracts proposal-only/unratified; no mixed-resolution support; no production code/API port.
- Rollback: candidate branch is docs/standalone only; revert/delete `Game/docs/AM-SPH-PHYSICAL-
  CANDIDATE-1/` returns to base `edf378e7`; future UE feature flag default OFF; never auto-rollback
  WMS durable revision/tombstone; no foreign edits.

## 8. UE re-baseline plan & review

Exact plan (commands, file port map, affected test re-baseline list, acceptance criteria,
rollback): `UE-REBASELINE-PLAN.md`. Heavy execution requires a separate exclusive slot. Fresh
independent exact-pin review record: `evidence/independent-review.md`; reviewed candidate
`37700454` verdict **ACCEPT_WITH_NOTES** (round 1 BLOCKED_REVIEW on `69bcf67e` was remediated in
`37700454`; round 2 LOW notes documented). Not owner acceptance; production SPH stepping stays OFF.
