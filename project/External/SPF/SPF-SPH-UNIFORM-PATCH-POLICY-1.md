# SPF-SPH-UNIFORM-PATCH-POLICY-1

Status: **UNIFORM_PATCH_REFERENCE_POLICY = VERIFIED** (reference policy only); **MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED**; **CANDIDATE_ACCEPTANCE = NONE_ACCEPTED** (previous gate preserved); **PRODUCTION_INTEGRATION = NOT_STARTED_OFF**; **PRODUCTION_SPH_STEPPING = OFF**; **ACTUATOR_GRANT = NONE_IN_THIS_GATE**, `automatic_actuator=false`; SAR migration **PARTIAL**, `SAR_SCHEMA_MATCH` not claimed.

Parent HEAD `09c25ba` (SPF-SPH-MIXED-RESOLUTION-1); research baseline `9d61d19`; Game and SAR read-only, untouched by SPF. No UE run, no production solver/schema/Game/SAR changes.

## 1. Predeclared specification

- Spec: `Data/Reference/sph_uniform_patch_policy_spec.json`
- Predeclared before implementation: `created_before_implementation=true`; change log: empty; spec SHA-256 `2aa7689ff7be459248e85cef78845912ef78f4fd83c1cd765b329c1b47a15cff`.
- Units SI, double precision; origin for angular momentum default `[0,0,0]`; fixed compact support `H_i=2*r_i` (Poly6 support radius, **not** particle radius); `m=rho0*dx^3` convention in reference physics.
- Acceptance matrix A–N predeclared with exact fixtures, tolerances and expected statuses.
- Tolerances: resolution-class equality relative `1e-9`; overlap strict `d < max(H_i,H_j)` with boundary tolerance `0` (`d==max` safe); epsilon fixtures `1e-9 m`; conservation abs/rel `1e-12`; energy accounting abs `1e-12 J`; max particles 4096, max operations 256, max interval `1e6 s`.
- Physical resolution class is derived from `H_i`/kernel model `poly6_h2r`, **not** patch ID or visual LOD. Same-class physical differences in mass/density/pressure/velocity are allowed within the declared mechanical scope; different H/kernel conventions, unknown classes, unknown forecast data or accelerations fail closed. Temperature/thermal enthalpy coupling is outside this mechanical reference policy and is not accepted by it.

## 2. Reference evaluator API

Module: `Core/python/spf/sph_uniform_patch_policy.py` (pure deterministic, no world writes, no Game/SAR mutation).

- `resolution_class_of(particle)` → class descriptor `{class_id: "H=<value>", H_m, kernel_model, definition}`.
- `evaluate_state(state)` → validates full state: all pairs of distinct physical classes must satisfy `d_ij >= max(H_i,H_j)`. Same class → `UNIFORM_INTERACTION_SUPPORTED`; different classes noninteracting → `SEPARATE_RESOLUTIONS_NO_OVERLAP`; any overlap → `MIXED_RESOLUTION_UNSUPPORTED` with deterministic sorted conflict list and `mixed_physics_computed=false`/`physics_values=None`; malformed input → `INVALID_INPUT`. No mixed physics is computed.
- `evaluate_interval(state, interval_s)` → kinematic risk over `[0,T]`:
  - constant support + linear velocities: exact minimum distance on closed interval and earliest entry time into `d < max(H)` for distinct-class pairs; `PREDICTED_MIXED_RESOLUTION_CONFLICT` / `NO_CONFLICT_ON_INTERVAL`.
  - declared support change with explicit `H_end_m` (linear H(t) assumption): conservative upper bound `H_max=max(H0,HT)` plus linear relative motion; if classes can differ and conservative distance bound overlaps → predicted conflict; this is conservative, not an exact proof for arbitrary H(t).
  - missing velocity/H bound/`H_change_may_occur` without endpoint → `INDETERMINATE_INSUFFICIENT_DATA`; nonzero acceleration or unknown `trajectory_model` → `UNSUPPORTED_TRAJECTORY_MODEL`; invalid interval → `INVALID_INPUT`. Arbitrary accelerations/trajectories are not promised.
- `evaluate_transition(state, proposal)` → applies proposed `SPLIT`/`MERGE`/`CHANGE_SUPPORT` operations to copies, validates the **full resulting configuration**; conflict with any third particle/region → `TRANSITION_REFUSED_MIXED_RESOLUTION` atomically; split/merge checks exact M, linear P and angular L about declared origin (`1e-12` abs/rel), detects invariant violation (`TRANSITION_REFUSED_INVARIANT_VIOLATION`), computes separate barotropic reference energy/pressure accounting (C2/R1 uniform mechanical model; `delta_U`, `pressure_energy_jump_Pa`, `compensation_J=0`, `thermal_energy=NOT_MODELED`, `physical_cutting_work=NOT_MODELED`). On allowed transition `status=TRANSITION_REFERENCE_ALLOWED`, `configuration_status=ALLOWED`, `operation_invariants.status=PRESERVED`, but **`safe_for_automatic_adaptation=false`** and `physical_acceptability=NOT_ESTABLISHED_BY_MECHANICAL_REFERENCE_SCOPE` because no physical cutting/resolution-change law is established. Input state is never mutated; refusal has no partial result.
- Local DTO fields include reason, conflicts/affected_ids, resolution classes, policy scope, configuration/operation/invariant status, energy accounting, local `cost_measurement {status:"NOT_MEASURED", environment:"UNKNOWN", value:null}`, `actuator_grant="NONE_IN_THIS_GATE"`, `automatic_actuator=false`, `canonical_sar_payload_created=false`. Local statuses are **not** added to canonical SPF-SAR-2.0 schema/enum.
- Independent simple brute-force oracle (pair loops; interval corroboration) implemented separately for small deterministic fixtures; tests also contain an inline independent nested-pair oracle.

## 3. Acceptance matrix results (Evidence/sph-uniform-patch-policy.json)

All 14 mandatory acceptance fixture groups PASS; all oracle checks PASS; `UNIFORM_PATCH_REFERENCE_POLICY=VERIFIED`.

| Item | Check | Measured result |
|---|---|---|
| A | Uniform interacting env + existing uniform reference physics preserved | policy `UNIFORM_INTERACTION_SUPPORTED`; uniform fine density offset `0.0097751668946853` unchanged (within 1e-12), max force `~1.3e-15 ≤1e-12` |
| B | Different classes with gap `d=0.10 > max(H)=0.06` | `SEPARATE_RESOLUTIONS_NO_OVERLAP`, no conflicts |
| C | Different classes overlap `d=0.02 < 0.06` | `MIXED_RESOLUTION_UNSUPPORTED`, conflict pair `["coarse","fine"]`, `mixed_physics_computed=false`, `physics_values=None` |
| D | `d=max(H)`, `max(H)±1e-9`, unequal H, argument order, same-class overlap | `d=0.06` safe; `0.06-1e-9` refused; `0.06+1e-9` safe; order symmetric; same class overlap `UNIFORM_INTERACTION_SUPPORTED` |
| E | Dynamic approach: safe start, invalid end on declared horizon | horizon `0.1s` → `PREDICTED_MIXED_RESOLUTION_CONFLICT`, first conflict `~0.04s`; horizon `0.02s` → `NO_CONFLICT_ON_INTERVAL` |
| F | Safe endpoints, crossing inside interval; non-crossing control; zero relative velocity | crossing at `t~0.4s`, first conflict `~0.34s` → `PREDICTED`; offset control and zero relative velocity → `NO_CONFLICT_ON_INTERVAL` |
| G | H change without motion, joint motion+H change, insufficient bounds/acceleration | H change no motion → `PREDICTED`; joint motion+H change → `PREDICTED`; missing H bound → `INDETERMINATE_INSUFFICIENT_DATA`; missing velocity → `INDETERMINATE`; nonzero acceleration → `UNSUPPORTED_TRAJECTORY_MODEL` |
| H | Patch ID ignored, chain, false patch-center safety | same-patch different-H overlap detected; chain conflicts `["pA","pB"],["pB","pC"]` (not far `pD`); permutation identical; matches independent oracle; affected `["pA","pB","pC"]` |
| I | Transition/class change creates conflict with third particle | result config conflict `["p1","p3"]` → `TRANSITION_REFUSED_MIXED_RESOLUTION`, input unchanged, no partial result |
| J | Allowed reference split/merge accounting | coarse→8 fine and inverse `TRANSITION_REFERENCE_ALLOWED`; M error `0`, P error `0`, L error `~4.3e-19 ≤1e-12`; `delta_U_J ~ -0.171755`, `pressure_energy_jump_Pa ~ +20.591` measured separately; `compensation_J=0`, ledger error `0`; `safe_for_automatic_adaptation=false`, `thermal_energy/physical_cutting_work=NOT_MODELED`; input unchanged |
| K | Determinism/permutation/repeat/input immutable | repeated state/interval results equal; reversed particle order same status/conflict order; refused/allowed transition input objects unchanged |
| L | Invalid H (`<=0`, NaN, Inf), duplicate/empty IDs, bad pos/vel, unknown kernel, negative mass, missing forecast data | all fail closed as `INVALID_INPUT` / `UNSUPPORTED_TRAJECTORY_MODEL` / `INDETERMINATE`; never PASS |
| M | SPF-SAR-2.0 boundary | canonical schema hash matches migration packet; positive canonical fixture validates with real jsonschema; migration `PARTIAL`, `sar_schema_match=false`, `runtime_integration=false`; local statuses absent from canonical schema; no actuator grant; `NOT_MEASURED` cost has `value=null`, `environment=UNKNOWN`; no invented UE measurement/savings |
| N | Regressions preserved | previous mixed evidence still `RESEARCH_EXECUTED PASS`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, C1 FAIL, C2 `PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED`; known-red/blockers statuses unchanged (`SPH-PRESSURE-SI-1` BLOCKED, ENERGY/CFL/RESOLUTION OPEN, SLEEP KNOWN_RED); production stepping OFF |

Independent oracle checks: state multi-conflict pairs match brute-force nested-pair oracle; interval approach/crossing/support-change conflict pairs and statuses match independent brute-force oracle.

## 4. Scope limits / no overclaim

- Reference evaluator only: no world mutation, no production scheduler, no freeze/force scaling/particle deletion, no forced merge, no mixed-resolution physics.
- Conflict refusal applies to proposed operation/admissibility, not to physically stopping water; no invisible walls.
- Forecast guarantee limited to declared model (constant-support linear velocity exact; declared linear H change conservative upper bound); arbitrary accelerations/trajectories or missing bounds fail closed.
- Split/merge transition reference-allowed only within uniform-resolution mechanics with exact M/P/L and measured nonzero pressure/energy jump; **not** accepted for automatic adaptation; no physical cutting/kerf/fracture/thermal law modeled (`NOT_MODELED`, `compensation_J=0`).
- Local cost/measurement is Python reference only: not UE measurement, `NOT_MEASURED`; no FPS/UE speedup claim.
- Canonical SPF-SAR-2.0 schema/migration unchanged; local statuses outside canonical payload; SAR migration remains PARTIAL; `SAR_SCHEMA_MATCH` not claimed; `ACTUATOR_GRANT=NONE_IN_THIS_GATE`; no runtime bridge.
- Previous mixed-resolution result preserved: `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`; `CANDIDATE_ACCEPTANCE=NONE_ACCEPTED`.

## 5. Artifacts / verification

- Spec `Data/Reference/sph_uniform_patch_policy_spec.json` (SHA-256 above; no post-result criteria changes)
- Module `Core/python/spf/sph_uniform_patch_policy.py`
- Tests `Tests/test_sph_uniform_patch_policy.py` (independent oracle/edge/fail-closed/atomic/determinism/SAR boundary; 8 new tests)
- Evidence `Evidence/sph-uniform-patch-policy.json`
- CLI/MCP allowlisted suite `sph_uniform_patch_policy`; MCP tools remain 21
- `python Tools/verify_all.py`: run and record results; prior evidence/contracts preserved except additive registration of new suite.
- Read-only workspace observation (evidence records exact observed heads/status hashes; external agents may move Game/SAR): Game and SAR were never modified by SPF (`spf_modified=false`).

## 6. For owner (short)

- Reference policy formally knows where uniform-resolution SPH is admissible and honestly refuses overlapping mixed resolutions before any unsupported physics.
- Dynamic linear forecast detects safe→unsafe approaches, interior crossings, and declared H changes; unknown/insufficient data fails closed.
- Split/merge in uniform scope preserves M/P/L and reports pressure/energy jump separately, but is not declared safe for automatic adaptation and does not model real cutting/thermal work.
- Mixed-resolution SPH remains unsupported; production integration not started; production stepping remains OFF; no actuator grant.
- Next gate (explicitly authorized by the task): `SPF-MATTER-SEPARATION-1` reference SLICE partition + technology scout, separate commit.
