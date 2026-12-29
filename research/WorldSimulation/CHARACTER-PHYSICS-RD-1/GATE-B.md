# Gate B — frozen specification (before implementation)

`SPEC.json` in this directory is the frozen, machine-readable specification. It was written and
committed **before** any experiment/model code was created. Baseline: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
on branch `terralab/character-physics-rd-1`.

## Model summary

- **Units:** SI internally (`m, kg, s, rad, N, N*s, J, Pa, kg*m^2`); UE boundary is cm via
  existing `Physics/PhysicalUnits.h` (`1 m = 100 cm`). UE `CharacterMovement` default
  `-980 cm/s²` is a separate legacy constant and is not claimed equal to `StandardGravity=9.81`.
- **Candidates:**
  - `K` kinematic — prescribed pose/root, no momentum/contact authority;
  - `P` PD/impedance active ragdoll — rigid inertial DOFs, joint torque
    `tau = clamp(Kp*(q_des-q) - Kd*qdot + tau_ff, ±tau_max)`, sequential impulse contacts;
  - `H` hybrid — authoritative reduced-order physics state + PD/impedance actuators + contact
    solver; clips/IK are visual/target pose only; animation↔physics handoff copies pose and
    velocity; impulses and local gravity are explicit recorded events.
- **Inputs:** scenario parameters in `SPEC.json` (masses, lengths, dt, initial state, seeds,
  push/impulse values, friction/restitution, controller gains).
- **Outputs:** per-scenario measured metrics, raw JSON, p50/p95 timing, memory, hashes, PASS/FAIL.
- **Assumptions / limits:** reduced-order 1-DOF/2-DOF/planar models, ideal sensors/actuators
  with declared saturation; no skin/soft tissue, no full humanoid muscles, no GPU/Chaos runtime.
  Closed-game internals are not modelled or assumed. Criteria are deliberately predeclared
  tolerances (not fitted to results).
- **Alternatives compared:** kinematic vs PD active ragdoll vs hybrid across tracking, push,
  impact, transition, gravity/dash, wall/fall and cost; output in `REPORT.md` / acceptance matrix.
- **Error model:** analytic oracles where possible (small-angle pendulum, static gravity torque,
  law-of-cosines IK, restitution formulas, rigid-body impulse identities); independent
  high-resolution RK4 / mass-matrix Lagrangian RHS where analytic closed form is not practical;
  negative mutations in S11 and negative controls inside S3/S5/S8/S10.
- **Budgets:** offline CPU budget is measured, not a UE frame budget; `S9_COST` records p50/p95
  and memory for 1/10/50 characters. UE/GPU cost remains `NOT_RUN`, GPU estimates marked
  HYPOTHESIS in the report.

## Criteria freeze

All numeric PASS/FAIL thresholds are in `SPEC.json` `criteria` arrays. They are not modified
after the freeze commit. Any future change must be an explicit entry in `SPEC_CHANGELOG.md` with
reason and a new commit; results are reported against the frozen version `1.0.0-frozen`.

## Scenarios

`S1_PENDULUM`, `S2_TWO_LINK`, `S3_PD_STABILITY`, `S4_IMPACT`, `S5_BALANCE`, `S6_TRANSITION`,
`S7_LOCAL_GRAVITY_DASH`, `S8_CONTACT_TUNNEL_LIMITS`, `S9_COST`, `S10_WALL_RECOVERY`,
`S11_MUTATIONS`. See `SPEC.json` for exact parameters and criteria.

## Status

Gate B: **PASS** (spec frozen in a dedicated commit before implementation; see git log for
`CHARACTER-PHYSICS-RD-1: Gate B freeze SPEC.json`).
