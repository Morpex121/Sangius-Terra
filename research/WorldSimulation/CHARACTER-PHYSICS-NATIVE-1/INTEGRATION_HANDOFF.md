# CHARACTER-PHYSICS-NATIVE-1 — INTEGRATION_HANDOFF

Status: **PROPOSED / NOT INTEGRATED**. Baseline `7abb51be` (`codex/central-integration-1`);
worktree `C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysicsNative-1`; branch
`terralab/character-physics-native-1`. Sixth integrator (Codex) owns any production wiring;
this task changes **only** new files under `Game/Source/Game/CharacterPhysics/` and
`Game/docs/CHARACTER-PHYSICS-NATIVE-1/`.

## 1. API (all in `namespace CharacterPhysicsNative`, SI internally)

- **Types** (`CharacterPhysicsTypes.h`): `G0=PhysicalUnits::StandardGravity`, `Seed=20261224`,
  `EFailure{None,NonFinite,InvalidInput,OutOfRange,Conditioning,Conservation,Unfunded,Capacity,Unsupported,Diverged}`,
  `FAuthoritativeBodyPose{COMWorldM,VelocityMs,Orientation,AngularMomentumWorld,Generation,bValid}`,
  `FSphereBodyInertia`, `PointImpulseEnergyDeltaJ`.
- **Pendulum/link** (`CharacterPhysicsPendulum.h`): `RK4StepPendulum`, `PendulumEnergyJ`,
  `RunPendulumScenario`; `DoublePendulumRhsClosed/Lagrangian`, `DoublePendulumRK4Step`,
  `DoublePendulumEnergyJ`, `RunDoublePendulumScenario`; `StaticLimbTorquesNm`,
  `SimulateStaticLimb`; `AnalyticIK2Link`, `RunTwoLinkScenario`.
- **Joints/chain** (`CharacterPhysicsJoints.h`): `ComputeImpedanceGains(Inertia,OmegaN,Zeta)`;
  `SimulatePDJoint(..., bTorqueLimited, TorqueMaxNm, bClampLimit, ClampLimitRad)`;
  `RunPDStabilityScenario`; `FReducedLink/FReducedJoint/FReducedChainSpec/FSubstepPolicy/
  FActuatorLedger/FReducedChainState`; `ComputeSubstepCount`; `StepReducedChain`.
- **Contact** (`CharacterPhysicsContact.h`): `SolveCollision1D`, `OffcenterImpulseLedger`,
  `SimulateContact1D`, `TunnelingRun`, `GetTunnelingSpeedFixture40`;
  `FContactBodyState/FPointContactInput/FPointContactResult`, `EffectiveMassAtPoint`,
  `SolvePointContact`; `ECcdFallback`, `FSweptSlabResult`, `SweepSphereThroughThinSlab`.
- **Balance/gravity** (`CharacterPhysicsBalance.h`): `SimulateBalance`, `SimulateKinematicPush`,
  `WallRun`, `WallKinematicLedgerCheck`, `RecoveryRun`, `ResolveUpDirection`,
  `ProjectGroundContact`.
- **Transition/ledger** (`CharacterPhysicsTransition.h`): `ClipPositionM/VelocityMs`,
  `TransitionHandoff`, `ReverseTransitionHandoff`; `FImpulseLedger::Record`,
  `DashDoubleJumpLedger`, `DashWithoutSourceLedger`; `VerletUniformGravity`,
  `VerletTwoBodyGravity`, `LocalFieldLedger`; `HandoffAnimationToPhysics`,
  `BlendPhysicsToVisual`, `ApplyMagicFieldImpulse`.
- **AI** (`CharacterPhysicsAI.h`): `RequiredAbilityBit`, `FObservablePhysicsFeatures`,
  `EvaluateAction`, `ForecastShortTrajectory`, `SelectActionLimitedHorizon` (test-only,
  deterministic bounded selection; never called in production).
- **Adapters** (`CharacterPhysicsAdapters.h`): `FCharacterPhysicsIdentity`, `FEventStream`,
  `FBodyLifetime`, `FVisualPoseSnapshot` + `BuildVisualPoseSnapshot/ConsumeVisualPose`;
  `FStructuralContactRequest` + `Validate/Build/PublishStructuralContact`; `FSPFPhysicsAudit`
  + `ExportSPFAudit`; `FWMSCharacterDurableRequest` + `BuildWMSCharacterDurableRequest`;
  `ProposeCharacterLod`, `TransferImpulseLossless`; `FSwordContactConfig/FSwordGeometry/
  FSwordSwingState`, `ExtractSwordGeometry`, `BuildSwordContactRequest`.
- **Benchmark** (`CharacterPhysicsBenchmark.h`): `CostInit/CostStep/CostSimulate/CostStateHash`,
  `MeasureCost`, `ComputeScalingExponent` (S9 benchmark source only).

All output-only parameters publish only on success except documented failure enum; validation
rejects non-finite/out-of-range before mutation. No global singleton, no new subsystem, no
allocations in hot kernels except the test/benchmark arrays where declared.

## 2. Ownership / units / lifecycle

- **Authoritative state owner (future):** character/pawn (`APlayerCharacter` or creature owner);
  transient, session-only, no new global system. Physical kernel keeps `q/omega` or pose in SI;
  visual pose is one-way snapshot (`FAuthoritativeBodyPose` → `FVisualPoseSnapshot` → Control
  Rig/IK/AnimBP consumer). Visual blend never writes authority (`bAuthorityMutated=false`).
- **Units:** m, kg, s, rad, N, N·s, J, kg·m²; cm conversion only at UE boundary via
  `PhysicalUnits.h` (`CmToM`, `ImpulseToSI`, etc.). `G0=PhysicalUnits::StandardGravity=9.81`;
  legacy UE `-980 cm/s²`/`GravityScale=1.6`/`LaunchCharacter` velocity semantics are NOT
  reinterpreted silently — see `Extended.Units.SIBoundaryAndParkourTuning` and blocker
  `UNIFORM_GRAVITY_CONSTANTS_SPLIT`.
- **Order per fixed step (proposed H):** input/actions → explicit source impulse ledger →
  contact detection/effective-mass solve → PD/impedance torques + joint limits → bounded integrate
  → snapshot/pose handoff → AI observable features; deterministic index order.
- **Failure policy:** fail-closed `EFailure`; reject without partial state/ledger write; no
  clamps pretending conservation; correction work must be funded (`CorrectionReservationJ`).
- **CCD:** `SweepSphereThroughThinSlab` explicit `ECcdFallback`; `bTunnelingGuaranteed` is
  always false; over-capacity returns `Capacity` with `Rejected`, never silent pass.
- **Events/lifetime:** `FBodyLifetime` increments generation on respawn; `FEventStream` rejects
  stale generation, duplicate/older sequence and foreign body; transient ragdoll never enters
  WMS request.
- **Dependencies:** only Core/CoreUObject/Engine headers already in Game module
  (`CoreMinimal.h`, `Physics/PhysicalUnits.h`, `Combat/SwordComponent.h`,
  `Engine/StaticMesh.h`, `Runes/RunePhysicsTypes.h`, `World/WorldRulesData.h`). No new module,
  no Build.cs change, no SPF/SMS/WMS/ARS/SAR link.

## 3. Proposed contracts (providers absent, NOT existing APIs)

- **SMS candidate `sms.structural.v1.proposed`:** `FStructuralContactRequest{character_id,
  body_id, generation, event_sequence, material_token, frame, point, normal, impulse_Ns,
  tangent_impulse_Ns, work_J, dissipation_J, source_mass_kg, bRequestOnly=true,
  bCharacterDamageComputed=false}`. SMS/material layer owns failure/heat/damage; character never
  calls `ApplyDamage`/SMS internals and does not double-compute damage (`bCharacterDamageComputed`
  must be false). `PublishStructuralContact` only appends to local adapter stream; no transport.
- **SPF candidate `spf.character-audit.v1.proposed`:** read-only SI audit export; Game does not
  link SPF (`bGameLinksSPF=false`); spin energy marked unknown until inertia/omega supplied.
- **WMS candidate `wms.character.v1.proposed`:** durable identity/health/alive only;
  `bProviderPresent=false`, `bTransientRagdollPersisted=false`; no provider in baseline, no
  schema migration.
- **Sword adapter:** baseline `USwordComponent` has `SwordMesh`/`Damage` only; mass/COM/material
  are explicit `FSwordContactConfig` (proposed, not claimed existing). `ExtractSwordGeometry`
  reads `SwordMesh->GetBounds()` (cm→m), `Damage` untouched. `BuildSwordContactRequest` yields a
  structural DTO from weapon mass/closing speed (`(1+e)*m*v` impulse, `0.5*m*v²` work) and never
  computes SMS damage. When `SwordMesh` is null it fails `Unsupported` rather than inventing
  geometry.

## 4. Exact proposed patch points for sixth integrator (NOT applied)

1. **`Game/Source/Game/Characters/PlayerCharacter.cpp`** (`HandleDashInput` ~line 406,
   `HandleShiftInput` ~441, `JumpStarted` ~379/499) and **`Runes/RuneParkour.cpp`**
   (`Dash` ~33, `ExplosionJump` ~38): behind a default-OFF feature flag, record existing launch
   as explicit `FImpulseLedger` source events (dash dv 12 m/s from `ShiftDashUU=1200 cm/s`;
   double jump 6.2 m/s from 620 cm/s), preserve two dashes/two air jumps by count, no stamina,
   no cooldown added; do not call the ledger for existing path when flag OFF.
2. **`Combat/SwordComponent.cpp:StartAttack`** (~line 7): behind default-OFF flag, after/alongside
   existing sweep damage, build `FSwordGeometry` via `ExtractSwordGeometry` and
   `BuildSwordContactRequest`/`PublishStructuralContact`; never replace damage with SMS until
   owner approves; keep existing sweep fallback intact.
3. **`Creature/CreatureBehaviorComponent.h/.cpp`** (`UpdateBehavior` ~line 41): feed
   `FObservablePhysicsFeatures` read-only; do not call `SelectActionLimitedHorizon` in production
   until owner approves AI activation; no role/Reaper special-case fields exist.
4. **`World/SimLoadGovernor.h`** telemetry: optional read-only counters for body count/LOD from
   `ProposeCharacterLod` (`Near=3/Mid=2/Far=1` proposal; 50×3=150 <= 350, 200 reserve);
   no scheduler/actuator, do not touch SAR/ARS.
5. **`Runes/RunePhysicsComponent.*`**: leave unchanged; gravity status for characters remains
   unsupported by baseline design. Local gravity/up handled by `ResolveUpDirection` only inside
   future character adapter under owner decision.
6. **`Game.Build.cs`**: no change required (UBT collects new `.cpp` under `Source/Game`). If a
   module boundary is later desired, move the folder as a unit rather than editing shared files
   in parallel.

## 5. Verification commands (future, explicitly NOT run here)

```powershell
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Game.CharacterPhysics.Native.S1.PendulumAnalytic+Game.CharacterPhysics.Native.S2.TwoLink+Game.CharacterPhysics.Native.S3.PDStability+Game.CharacterPhysics.Native.S4.Impact+Game.CharacterPhysics.Native.S5.Balance+Game.CharacterPhysics.Native.S6.Transition+Game.CharacterPhysics.Native.S7.LocalGravityDash+Game.CharacterPhysics.Native.S8.ContactTunnelLimits+Game.CharacterPhysics.Native.S9.CostBenchmarkSource+Game.CharacterPhysics.Native.S10.WallRecovery+Game.CharacterPhysics.Native.S11.Mutations"
```

Exact test names: scenario tests above; 17 unit tests `Game.CharacterPhysics.Native.Unit.*`
enumerated in `PORT_MATRIX.json`; extended tests `Game.CharacterPhysics.Native.Extended.*`
(10 names in `CharacterPhysicsNativeExtendedTests.cpp`). `S9.CostBenchmarkSource` is a host-CPU
benchmark source, not UE/GPU performance acceptance; `TestResults`/logs are future evidence.

## 6. Rollback / migration

- Rollback: delete `Game/Source/Game/CharacterPhysics/` and this docs folder (or disable future
  adapter flag); baseline files untouched, so revert is exact. No save/schema migration, no
  WMS/ARS/SAR/SPH/Chaos changes.
- No production behavior changed now: adapters not called, tests compile under
  `WITH_DEV_AUTOMATION_TESTS`, no runtime activation.
- Open questions for Codex/owner: fixed UE gravity vs `PhysicalUnits`; character body-count LOD;
  SMS/SPF/WMS providers; sword mass/COM/material authoring source; UE/Chaos/ControlRig runtime
  validation. See `OPEN_BLOCKERS.json`.
