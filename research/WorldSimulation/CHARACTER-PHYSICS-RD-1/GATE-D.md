# Gate D — architecture mapping to real project interfaces (read-only)

Baseline `edf378e7f6949f5e3a51b5ea863ffaf34461367d`, branch
`terralab/character-physics-rd-1`. No production API was invented as existing; every existing
symbol below was read in baseline source. Proposed adapters are explicitly marked **PROPOSED**,
not implemented. No production file changed.

## D.1 Existing interfaces (OBSERVED)

### Character / movement

| Existing symbol | Location | Observed behavior / implication |
|---|---|---|
| `APlayerCharacter : ACharacter` (Abstract) | `Game/Source/Game/Characters/PlayerCharacter.h:24` | Root is UE `ACharacter` with `UCharacterMovementComponent`; not a skeletal-physics body. |
| Movement tuning | `Characters/PlayerCharacter.cpp:84-86` | `GravityScale = 1.6f`, `JumpZVelocity = 620.0f`, `AirControl = 0.35f`. Effective UE gravity scale differs from `PhysicalUnits::StandardGravity = 9.81` (world gravity is `-980 cm/s²` default; scaled by 1.6). This is a legacy gameplay choice, not changed here. |
| `JumpStarted` / `ExplosionJump` | `PlayerCharacter.cpp:379-390` (airborne branch `ExplosionJump`), `RuneParkour.cpp:22-23` | Second Space in air = double jump via `URuneParkour::ExplosionJump(Height=600)`; `LaunchCharacter(FVector(0,0,Height), false, true)` treats `Height` as a vertical launch velocity in cm/s, not a height in cm. Offline S7 uses `6.2 m/s` (620 cm/s) as the representative launch speed. |
| `HandleDashInput`, `HandleShiftInput` | `PlayerCharacter.cpp:318-351`; `RuneParkour.cpp:17-20`; `RunePhysicsTypes.h:100-107` | V dash: `VDashDistanceUU(R) = 200 + 126.5*sqrt(max(0,R))` passed to `Dash(Direction, Distance, ResonanceCost)`; double-Shift dash fixed `ShiftDashUU = 1200.0`, 0.3 s double-tap window. `Dash` calls `LaunchCharacter(Direction*Distance, true, true)`: despite the name `Distance`, UE `LaunchCharacter` takes a velocity vector (cm/s). Offline S7 uses `12 m/s` (1200 cm/s) per dash. Dashes spend resonance (`RuneParkour::Spend` default `ResonanceCost=20`; double-jump `15`), not stamina. |
| `TryMantle`, `HandleGrappleInput`, `HandleTeleportInput` | `PlayerCharacter.cpp:353-358,408-455`; `RuneParkour.cpp:24-86` | Mantle uses forward trace + `LaunchCharacter(FVector(dir*250, 650), true, true)`. Grapple applies additive `LaunchCharacter(ToTarget.GetSafeNormal()*GrapplePullSpeed, true, true)` each tick while active. Aether teleport validates free destination and calls `SetActorLocation(Destination,false)` plus cooldown. |
| `URuneParkour` | `Runes/RuneParkour.h:7-42` | Owns parkour actions; `GrappleStandoff=100`, `GrapplePullSpeed=1200`, `TeleportDistance=800`, `TeleportCost=30`, `TeleportCooldown=1.0`; tick starts disabled and only enabled for grapple. |
| `RunePhysicsTuning::FixedStepSeconds` | `Runes/RunePhysicsTypes.h` (project search; value `1/60`) | Existing fixed logic step for rune physics; candidate anchor for deterministic character physics step. |
| `PhysicalUnits.h` | `Physics/PhysicalUnits.h` | Single SI↔UE boundary: `CmPerM=100`, `StandardGravity=9.81 m/s²`, force/energy/impulse/torque conversions. New character math should use SI internally and convert at component boundary. |

### Combat / physics / AI

| Existing symbol | Location | Observed behavior / implication |
|---|---|---|
| `USwordComponent` | `Combat/SwordComponent.h:8-25`; `Combat/SwordComponent.cpp:7-25` | `StartAttack` does `SweepMultiByChannel` box (55,55,70) along forward 150 cm and applies `Health->ApplyDamage(Damage)` once per actor; **no impulse, contact point, velocity, or energy ledger**. `StartParry` sets 0.5 s window; `HandleParrySuccess` staggers attacker and broadcasts `OnParrySuccess`. This is the natural place for a proposed contact-event adapter (weapon/limb → physical impulse/ledger). |
| `URunePhysicsComponent` | `Runes/RunePhysicsComponent.h:52-...`, `RunePhysicsComponent.cpp` | Existing opt-in rune physics component: `ApplyCast`, `ApplyCastBool`, `TickFixedStep`, `ApplyLorentzForce`, `AccumulateMaterialImpulse`, `ApplyMaterialImpulse`, `NotifyGeboCast`, `ComputeImpactLoad(MassKg, ClosingSpeedMs)`, `ImpactMinClosingSpeedMs=0.75`, `ImpactCooldownSeconds=0.1`, `HandleImpactHit` bound to root `OnComponentHit`; `ApplyKinetics` oriented velocity delta; `ApplyGravityStatus` (comment line 299: returns false when unsupported for character; status force applied only by Chaos field controller owned here; no game-thread `AddImpulse/AddForce` path for it). Impact stress gate compares `0.5*m*v²/100` shock units vs material threshold. |
| `RuneFieldChaos::FController` | `Runes/RunePhysicsComponent.h` forward decl; `RunePhysicsComponent.cpp` gravity controller comments | Existing Chaos field controller path for gravity status; character gravity status currently unsupported by design. Local gravity for characters needs an explicit adapter decision, not an implicit field controller reuse. |
| `RuneRoomContact` namespace | `Runes/RuneRoomContact.h:5-94` | Pure SI double rigid-body contact reference in project: `FSettings{Dt=1/120, Gravity, CorrectPositions}`, `FConstraint` normal/tangent impulses, `FWork` tracks `ImpulseEnergyDeltaJ`, `DissipationJ`, `CorrectionWorkJ`, `MomentumResidual`, `AngularResidual`, `EnergyResidualJ`; `Stage` explicitly "supplied-pose solve, not a time integrator or CCD"; travel gate `<=0.25*cell side per Dt`; failure codes include `NonFinite`, `Conservation`, `PassiveEnergyCreation`, `UnframedCorrection`, `Accuracy`. Not a character API, but its SI ledger/feedback vocabulary is reusable for proposed contact adapters. |
| `RuneRoomPairImpact::Solve` | `Runes/RuneRoomPairImpact.h:5-37` | Pure SI instantaneous 2-body impact: `NormalImpulseNs`, `TangentImpulseNs`, `DissipationJ`, restitution/friction, momentum/energy noncreation audits with `AuditTolerance=1e-10`; no geometry/CCD/penetration/pose integration/actors/production integration. Mirrors the offline S4/S7 ledger semantics. |
| `USimLoadGovernorSubsystem` | `World/SimLoadGovernor.h:37-147` | Existing world budget governor: `FeedFrameMs`, `FrameBudgetMs=33.3`, `CalmP95Ms=28`, `MaxLevel=3`, body census over `IsSimulatingPhysics()` primitives (`MaxCensusComponentsPerCall=2000`), cap scaling levels. Character rigid-body cost should be observable through existing census/frame telemetry, not a new global scheduler. |
| `WorldRules::ActiveBodyBudget` | `World/WorldRulesData.h` | `ActiveBodyBudget=350`, `FragmentCap=32`, `SimLodFluidParticleBudget=3000`, sim-LOD distances. 50 characters × 8 bodies = 400 > 350, so a production hybrid cannot use 8 simulating bodies per character at full LOD; reduced body count/LOD is mandatory (HYPOTHESIS for production budget, not measured). |
| `UCreatureBehaviorComponent : UActorComponent` | `Creature/CreatureBehaviorComponent.h:19-49` | Abstract behavior base; Tick off by default unless `bAutoStart`; `UpdateBehavior(DeltaSeconds)` deterministic step; `Target`, `Definition`, `GetOwnerHealth`, `IsOwnerDead`. Natural consumer for proposed physics features (support/contact/impulse/balance) via read-only accessor, no global system. |
| `UCreatureCombatLibrary` | `Creature/CreatureBehaviorComponent.h:57-72` | Existing elemental damage/living helpers; not a physics feature API. |
| `UResonanceComponent` via `URuneParkour::Spend` | `RuneParkour.cpp:11-16` | Parkour spends resonance by constructing a temporary chain and `TrySpend`; prompt says do not design stamina/parry as mandatory limits; offline S7 therefore models dash/double-jump as count-limited explicit impulses with **no stamina resource**. |

### SMS / SPF / WMS / ARS / SAR boundary (existing contracts, read-only)

Baseline `AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json` records authority:
AM = water physical state/solver (Game), SPF = physical laws/reference/contracts (read-only),
WMS = durable envelope/revisions/identity/tombstones, ARS = render-only visual lifecycle,
SAR = budget/priority proposals only (no actuator), Chaos = rigid contacts/collision lifecycle.

- **SMS (Structural Matter System)** — candidate contract `sms.structural.v1` in separate branch
  worktree `Game-SMS-RD1-RD2-REMEDIATION-1` / `STRUCTURAL-MATTER-RD-1` (read-only reference, not
  in baseline production source). It proposes material regions/rest geometry/failure envelopes and
  an impact energy ledger, with a WMS persistence provider link. Baseline has no production SMS
  runtime. Character contact can only be a **PROPOSED** event boundary producing SI impulse/work/
  energy at a contact point; no SMS C++ API is assumed.
- **SPF (SangiusPhysicsFramework)** — external read-only repository; physical laws/reference.
  Game does not link SPF (preflight dependency map). Character contact events can be exported as
  SI ledgers for SPF-style audit later; no runtime call exists today.
- **WMS (durable World/World-state persistence)** — candidate worktrees `Game-WMS-01A..01C-R2`,
  accepted core R2 copper-only scope; no character provider in the pinned candidate. Transient
  ragdoll/contact state must remain session-only; durable character identity/health (if ever
  persisted) requires an owner-approved WMS provider schema. **OPEN_BLOCKER**: no character
  WMS provider / quiescence schema.
- **ARS** — render-only visual lifecycle, default OFF, NoCollision; not linked in baseline
  source; visual pose adapter would be render-only. **SAR** — budget/priority proposals only,
  no actuator; character physics cost should feed read-only telemetry/governor, not actuators.

## D.2 Candidate comparison (offline evidence → architecture)

| Criterion | K kinematic | P PD/impedance active ragdoll | H hybrid (recommended) |
|---|---|---|---|
| Analytic tracking / IK | exact pose (visual) | PD tracking; gravity torque/IK verified (S2, S5) | clip/IK targets + PD/impedance actuators |
| External push | ignores impulse → momentum ledger error `20 N*s` (S5) | recovers; passive falls (S5); stable with impedance-scaled gains (S3) | authoritative rigid state absorbs impulse; controller recovers |
| Impact | no physical impulse | explicit momentum/energy ledger verified (S4) | explicit impulse event from weapon/limb → ledger |
| Animation↔physics | no physics state | needs velocity copy | pose + velocity handoff zero jump (S6) |
| Dash/double jump/local gravity | displacement only | momentum/energy conserved with explicit impulses (S7) | explicit source events; 2 dashes + double jump preserved, no stamina |
| Tunneling/joint limits | visual only | swept/limits required (S8) | Chaos contacts + swept probes + limits |
| Wall/fall recovery | can fake path but zero reaction fails ledger (S10) | wall/fall proof-of-concept (S10) | contact mode + reduced-body recovery, visual pose separate |
| Cost | cheapest | must stay within body/frame budget | LOD/reduced body count; telemetry via SimLoadGovernor |

**Recommendation (HYPOTHESIS for production, supported by offline model):** adopt hybrid `H`:
authoritative gameplay physics state on the character (capsule/root + small number of rigid
contacts/probes, SI internally, fixed step `RunePhysicsTuning::FixedStepSeconds`), PD/impedance
joint actuators as the transition/fall/weapon-coupled layer, and Control Rig/IK Rig/Animation
Blueprint as **visual pose only** (physics blend weight; no authority to change gameplay state).
Explicit impulses for dash/double-jump/magic effects with a source ledger; preserve two dashes
and double jump as count/action rules independent of stamina; no stamina/parry gating designed
here.

## D.3 Proposed minimal adapters (PROPOSED; no production code)

Names are proposals, not existing APIs. All default-OFF; deleting them restores baseline.

1. **Contact/impulse adapter** (character ↔ weapon/world/SMS/SPF-style ledger):
   - Input: character transform/velocity, weapon/limb contact point/normal, pre-impact relative
     velocity, masses/inertias, material surface identifiers (existing `EMaterialType`).
   - Output: SI impulse `J` (N*s) split normal/tangent, contact point, work/dissipation energy
     (J), linear/angular momentum deltas; rejected/ignored if non-finite or unsupported.
   - Reuse semantics from `RuneRoomPairImpact::FResult` / `RuneRoomContact::FWork`; do not call
     them as character API without owner extension. Integrate at `USwordComponent::StartAttack`
     (replace/extend the pure sweep route behind a flag; keep existing damage path as fallback).
2. **Action-impulse adapter** (dash/double-jump/grapple):
   - Existing calls (`URuneParkour::Dash/ExplosionJump/GrapplePull`) continue to use
     `LaunchCharacter`; adapter records explicit `{source_id, J, Δv, ΔK, allowed_count_remaining}`
     events. Two dashes and two air jumps per airborne episode; third refused by count, not
     stamina; local gravity enters as a field event with its own momentum ledger. No magic
     impulse without record.
3. **Visual-pose adapter** (authoritative physics → Control Rig/IK Rig/AnimBP):
   - One-way read-only snapshot `{bone/pose targets, physics blend weight, source generation}`;
     Control Rig/IK Rig/PhysicsControl/Animation Blueprint consumes it; no gameplay state written
     back. Physics→animation transition blends from captured physics pose; animation→physics copies
     pose + linear/angular velocity before enabling simulation (prevents S6-style velocity jump).
4. **AI feature adapter** (read-only features for `UCreatureBehaviorComponent`):
   - `grounded`, `wall_contact_normal`, `support_margin` (COM/support polygon), `balance_angle`,
     `impact_impulse_recent` + direction/point, `energy_source_recent`, `joint_limit_saturated`,
     `recovery_state`, `speed_momentum`. These are physically meaningful, deterministic and
     bounded; no direct access to solver internals; consumed in `UpdateBehavior`.
5. **Budget/telemetry adapter**:
   - Emit per-character body count/solver ms/contact count and physics state generation to existing
     `USimLoadGovernorSubsystem` frame samples/census semantics; no new global scheduler; respect
     `WorldRules::ActiveBodyBudget=350` and `SimLoadGovernor` frame budget. 50 characters at full
     8-body LOD is over the 350 body budget → production must define LOD/reduced bodies (owner).

## D.4 State ownership, lifecycle, order, determinism, failure, rollback

| Concern | Proposed ownership (H) |
|---|---|
| Authoritative character physics state | Character/pawn owner (existing `APlayerCharacter`/creature owner); transient, session-only; no global new subsystem. |
| Visual pose/rig | Anim instance/Control Rig/IK Rig; read-only from authoritative snapshot; never writes gameplay velocity/impulse. |
| Contacts/collision lifecycle | UE Chaos in production (project authority summary); offline model uses own sequential impulse solver only for R&D. |
| Physics law/reference | SPF read-only; Game does not link SPF in baseline. |
| Structural material/failure | SMS candidate (future); contact event is external input, no SMS runtime assumed. |
| Persistence | WMS only for durable owner-approved schemas; no character provider in baseline; transient ragdoll not persisted. |
| Event order per fixed step | input actions (dash/jump/cast) → explicit source impulse ledger → contact detection/solve → joint PD/impedance torques → integrate → transition/pose snapshot → AI features. Deterministic order; fixed step `1/60` existing tune; no wall-clock in model state. |
| Failure policy | fail-closed on non-finite/overflow/unsupported; do not create energy/momentum; reject and log; existing `RuneRoomContact::EFailure` pattern (`NonFinite`, `Conservation`, `PassiveEnergyCreation`) as vocabulary reference. |
| Determinism | fixed seed/fixed order; no order-dependent map iteration in new code; offline model verified state hash equality (S9). |
| Migration / rollback | flag-off default; adapter component removable; no save/schema migration in v1; no WMS/tombstone changes; rollback = disable adapter and restore baseline character movement/parkour/sword path; production `Source` untouched by this R&D. |
| Known limitations | UE/Chaos/ControlRig/PhysicsControl runtime NOT_RUN; reduced-order model not full humanoid; contact/penetration and recovery projection caveats as Gate C; no net/replication design; no production body-count LOD chosen. |

## D.5 Interface with SMS/SPF/WMS (summary)

- **SMS contact**: proposed SI contact event `{character_id, point, normal, impulse_Ns, work_J,
  dissipation_J, material_tokens, frame, generation}`; SMS/material layer owns failure/heat
  response; character never mutates material profile directly. No existing character API.
- **SPF**: proposed read-only export of the same events for law/conservation audits; no runtime link.
- **WMS**: no transient physics state; only durable character identity/health/status would use a
  future provider (not in scope, OPEN_BLOCKER). Tombstone/revision semantics not bypassed.

## D.6 Gate D verdict

Gate D: **PASS (read-only analysis and proposal complete)**. No production files modified;
existing symbols verified; missing runtime contracts recorded as OPEN_BLOCKERS; integration
path requires owner decision + UE slot validation before any production change.
