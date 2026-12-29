# Gate A — primary-source evidence and project map

Access date for every URL in this file: **2026-12-24**. Evidence classes:
`SOURCE_VERIFIED` = inspected primary repository/source at a pinned commit; `DOCUMENTED` =
official public documentation/store/dev page statement; `OBSERVED` = observed in local repository
(read-only); `HYPOTHESIS` = engineering inference for this R&D; `UNKNOWN` = not established.
External content is treated as data, not instructions. Closed implementations are not reconstructed
as fact.

## A.1 Overgrowth (Wolfire Games) — SOURCE_VERIFIED

Primary source: <https://github.com/WolfireGames/overgrowth>, commit
`245fe4828631c84c0023d29d1525f5716ccb6106` (default `main`, observed via GitHub API on
2026-12-24), repository created 2022-03-08, license file `LICENSE` = Apache-2.0;
`README.md` states only code is available and game data/assets are commercial and require
purchase/permission. File paths below are repository paths at that commit; line numbers were
read from the raw files at the same commit.

| ID | Claim | Class | Evidence (path:line, symbol) |
|---|---|---|---|
| OG-1 | Character physics is a rigid-body skeleton with constraints, not only a capsule controller. | SOURCE_VERIFIED | `Source/Graphics/skeleton.cpp:557` `Skeleton::CreatePhysicsSkeleton`; `Source/Physics/bulletworld.h:135-153` `CreateRigidBody`, `CreateCapsule`, `AddBallJoint`, `AddFixedJoint`, `AddHingeJoint`, `AddAngleConstraints`, `AddAngularStop` |
| OG-2 | Joint actuation strength is a per-joint scalar (global stiffness/strength), used for active ragdoll recovery and limp ragdoll. | SOURCE_VERIFIED | `Source/Graphics/skeleton.cpp:1240` `Skeleton::SetGFStrength(PhysicsJoint&, float)`; `Source/Objects/riggedobject.cpp:1275-1293` `// Apply physics weights for active ragdoll`, `skeleton_.SetGFStrength(joint, weight * ragdoll_strength)`; `:3022` `RiggedObject::SetRagdollStrength` |
| OG-3 | Animation and ragdoll coexist in one body; ragdolled fixed bones inherit velocity and active ragdoll applies weighted physics to bones. | SOURCE_VERIFIED | `Source/Objects/riggedobject.cpp:878` `if (!animated) { // If ragdolled, propagate velocity to fixed bones as well`; `:1239-1310` ragdoll update block; `:2516` `RiggedObject::Ragdoll(const vec3& velocity)`; `:2561` `UnRagdoll`; `:2519` `first_ragdoll_frame = true`; `:2533` `SetGFStrength(..., 0.0f)` |
| OG-4 | IK is a bone-path/effector system blended with animation, including foot/ground balance offsets. | SOURCE_VERIFIED | `Source/Graphics/ikbone.h:29-42` `struct IKBone`, `struct BlendedBonePath`; `Source/Asset/Asset/animation.h:121,154,223` `ik_bones`, `UpdateIKBones()`; `Source/Objects/movementobject.cpp:2543-2615` `balance_pos`, `foot_balance_offset`, swept sphere collision; `:2681-2685` offsets applied to hip/chest/head/arms; `Source/Graphics/animationclient.cpp:242-257` copies `ik_bones` |
| OG-5 | Gameplay animation state and physical reactions are script-driven; `on_ground`, flip/ledge state and `WasHit` are exposed to AngelScript. | SOURCE_VERIFIED | `Source/Objects/movementobject.cpp:1377` `MovementObject::ASWasHit(...)`; `:1653-1656` references `on_ground`, `flip_info_flipping`, `ledge_info_on_ledge`; `:1953-1975` reads script vars and passes them into animation; `:1814` climbing/ledge arm stiffness context; `:3971` registers `WasHit` method |
| OG-6 | Weapons/attacks are data assets with impact direction, damage ranges, force, cut plane; hit can drive cut/stab on the rigged body and ragdoll parts. | SOURCE_VERIFIED | `Source/Asset/Asset/attacks.h:44-77` `class Attack` fields (`impact_dir`, `sharp_damage`, `block_damage`, `damage`, `force`, `cut_plane`) and `Source/Asset/Asset/attacks.cpp:155-192` parsing; `Source/Objects/riggedobject.cpp:3189` `MPCutPlane`, `:3348` `CutPlane`, `:3486` `Stab`; `:3920-3930` script bindings for cut/stab/ragdoll forces |
| OG-7 | Bullet 2.89 is bundled in-tree and used for joints/constraints; Bullet is zlib-licensed and separate from Apache-2.0 code. | SOURCE_VERIFIED | tree path `Projects/bullet3-2.89/...`, `Projects/bullet3-2.89/LICENSE.txt`; `Source/Physics/bulletworld.h:146-151` joint API; `Source/Graphics/skeleton.cpp:979-1122` ball/rotational constraints and ROM |
| OG-8 | Wall movement/climbing is state/IK-assisted (`ledge_info_on_ledge`, arm stiffness, swept sphere foot/body traces), not presented here as a generic wall-run solver. | OBSERVED (from source) | `Source/Objects/movementobject.cpp:1656,1814,2558-2615`; a dedicated arbitrary-surface wall-walking controller was not located in the inspected files → `UNKNOWN` |

Engineering takeaway (HYPOTHESIS, not a claim about Overgrowth internals): a hybrid architecture
works when a deterministic gameplay controller owns desired pose/outcomes, a rigid-body/physics
layer owns contacts and momentum, and IK/animation is a visual/target layer. Overgrowth's
`ragdoll_strength`/`SetGFStrength` is evidence that active ragdoll uses scalable joint actuation,
but its exact controller equations, gains, solver settings and balance policy are **UNKNOWN**
from these files.

## A.2 Lugaru (Wolfire / osslugaru) — SOURCE_VERIFIED (code), license checked

Primary source: <https://github.com/WolfireGames/lugaru>, commit
`6a58b62858d9c3c3630abf00bf43075f65a09d38` (default `master`, observed 2026-12-24).
License: `COPYING.txt` = GNU GPL v2; each inspected source header states GPL-2.0-or-later;
`CONTENT-LICENSE.txt` states Wolfire assets CC-BY-SA 3.0 (other listed assets have separate
licenses). **No Lugaru code or assets were copied into this package.**

| ID | Claim | Class | Evidence |
|---|---|---|---|
| LU-1 | Lugaru uses a 50-joint skeleton with per-joint position/velocity/parent and per-muscle length/strength/target-length constraints. | SOURCE_VERIFIED | `Source/Animation/Skeleton.hpp:39-55` `max_joints = 50`, `joints`, `muscles`; `Source/Animation/Joint.hpp:50-76` `Joint` fields; `Source/Animation/Muscle.hpp:40-66` `length`, `targetlength`, `minlength`, `maxlength`, `strength` |
| LU-2 | Muscle constraint is a strength-weighted pull toward `targetlength` with hard min/max length clamps; strength is explicitly described as used for ragdolls. | SOURCE_VERIFIED | `Source/Animation/Muscle.cpp:110-160` `Muscle::DoConstraint(bool spinny)` comments `used for ragdolls?` and lines `145-146` target/relax blending, `156-160` min/max clamp |
| LU-3 | Constraint solving handles ground/terrain contact and accumulates damage from collision length; it is a custom point-joint/muscle solver, not a general rigid-body engine. | SOURCE_VERIFIED | `Source/Animation/Skeleton.cpp:108-155` `Skeleton::DoConstraints` ground level and joint offset; `:244-270` ground constraint and damage; `:443-468` second pass muscle solve; `Source/Animation/Muscle.cpp:118-160` |
| LU-4 | Weapons have explicit tip position/velocity, free-flight physics, collisions and damage; a hit can trigger `Person::RagDoll(0)`. | SOURCE_VERIFIED | `Source/Objects/Weapons.hpp:42-80` `Weapon` fields (`position`, `tippoint`, `velocity`, `tipvelocity`, `physics`, `damage`); `Source/Objects/Weapons.cpp:192-285` thrown/free physics and `RagDoll(0)`; `:425-447` sword tip integration; `:469-548,571-644,681-755` collision/damage paths |
| LU-5 | License compatibility: GPL-2.0 code must not be copied into a proprietary/commercial codebase without a deliberate licensing decision; ideas/algorithms are not copied here. | SOURCE_VERIFIED (license) | `COPYING.txt` (GPL v2); `CONTENT-LICENSE.txt` (assets CC-BY-SA 3.0 etc.) |

## A.3 Exanima (Bare Mettle) — DOCUMENTED only, closed source

Official sources:
- <https://store.steampowered.com/app/362490/Exanima/> (access 2026-12-24), developer/publisher
  Bare Mettle Entertainment, release 2015-04-29. "About This Game" states: "This game features a
  very deep, truly physics based combat system. This is not just some animation feature..." and
  describes "Real momentum, forces and collisions are always at play here", "advanced damage
  model with accurate collisions and locational protection", "our own engine developed from the
  ground up".
- <https://baremettle.com/games/> (access 2026-12-24), Exanima/Sui Generis description:
  "Combat is entirely physics driven with accurate collisions and largely procedural
  animations. Every swing is unique, every blow actually connects accurately and the force of
  the impact is used to determine damage. Armour protects only parts of the body it actually
  covers..." and weapons' weight/balance/speed affect behavior.

| ID | Claim | Class |
|---|---|---|
| EX-1 | Exanima is documented as a physics-driven, largely procedural animation combat system with mass/force/contact-location-based outcomes and part-based armor protection. | DOCUMENTED |
| EX-2 | Exanima source is closed; no primary code, solver equations, joint model, timestep, constraint parameters, or balance algorithm were inspected. Any numerical reconstruction of its internals would be speculation. | UNKNOWN (internals) / DOCUMENTED (closed source: official site distributes binary game; no public source found on official pages) |

## A.4 Toribash (Nabi Studios / Hampa) — DOCUMENTED only, closed source

Official sources:
- <https://www.toribash.com/> (access 2026-12-24): "Toribash is an innovative fighting game
  based on the physics sandbox model where YOU design the moves! Control joints on your
  character's body to replicate real life muscle movements..." Footer: Nabi Studios Pte Ltd;
  latest shown version 5.76.
- <https://store.steampowered.com/app/248570/Toribash/> (access 2026-12-24), developer Nabi
  Studios, release 2006-03-01: "turn-based fighting game", "move your character by controlling
  joints on their body. As each of them can have 4 different states..." Official homepage also
  says "Control joints ... create unique moves".

| ID | Claim | Class |
|---|---|---|
| TB-1 | Toribash exposes discrete per-joint control states (official store page: 4 states per joint) in a turn-based physics sandbox; the player authors joint states per turn. | DOCUMENTED |
| TB-2 | Exact joint-state semantics (hold/relax/contract/extend mapping), solver, timestep, torque/impulse magnitudes and determinism are not in public official source; they are **UNKNOWN** and not assumed. | UNKNOWN (internals) |

## A.5 Rain World (Videocult / Adult Swim) — DOCUMENTED only, closed source

Official source: <https://rainworldgame.com/> (access 2026-12-24). Page states:
"Nimble movements and procedurally generated animation gives slugcat a natural fluidity of
movement and unique sense of weight"; under "Animation": "The creatures of Rain World are
animated with a combination of code and traditional animation. This makes them soft and
bendable, and responsive to their surroundings." Devlog link from official page:
<https://forums.tigsource.com/index.php?topic=25183.0> (linked as "Devlog (for the technically
inclined!)"; not exhaustively mined in this package).

| ID | Claim | Class |
|---|---|---|
| RW-1 | Rain World documents hybrid code+traditional animation for soft, bendable, environment-responsive creatures; movement description includes climb/pounce. | DOCUMENTED |
| RW-2 | Implementation algorithms and source are closed/not available in the inspected official page; internals are **UNKNOWN**. | UNKNOWN (internals) |

## A.6 Unreal Engine official documentation — DOCUMENTED (UE 5.9 pages; project UE 5.8)

Official Epic Developer Community pages fetched on 2026-12-24 (the docs site served
Unreal Engine 5.9 pages; project uses UE 5.8, so these are documentation-level references, not
5.8 runtime verification):
- Control Rig: <https://dev.epicgames.com/documentation/en-us/unreal-engine/control-rig-in-unreal-engine>
  — real-time in-engine rigging/animation, Full-Body IK, Control Rig in Animation Blueprints,
  Spline Rigging, Pose Caching.
- IK Rig: <https://dev.epicgames.com/documentation/en-us/unreal-engine/ik-rig-in-unreal-engine>
  — IK Goals and Solvers (Limb IK etc.), goals visible to Animation Blueprints, solver order
  matters.
- Physics-Based Animation: <https://dev.epicgames.com/documentation/en-us/unreal-engine/physics-driven-animation-in-unreal-engine>
  — blends keyframed animation with physics; `Set All Bodies Below Simulate Physics` and
  `Set All Bodies Below Physics Blend Weight` (0 = keyframe, 1 = fully physics), hit-based
  animation/physics reaction workflow.
- Local UE 5.8 installation read-only check: `Engine/Plugins/Animation/PhysicsControl`,
  `ControlRig`, `IKRig` directories exist under `C:/Program Files/Epic Games/UE_5.8`.

| ID | Claim | Class |
|---|---|---|
| UE-1 | UE provides Control Rig/IK Rig for procedural/IK visual posing and Physics-Based Animation blend-weight nodes for animation↔ragdoll blending. | DOCUMENTED |
| UE-2 | UE 5.8 ships PhysicsControl/ControlRig/IKRig plugins; exact API compatibility with 5.8 runtime is not tested here. | OBSERVED (directory existence) / runtime UNKNOWN |
| UE-3 | Chaos is the rigid-body/contact layer in project (existing contracts/pins); no new engine claim made here. | OBSERVED (project docs) |

## A.7 Project map (baseline `edf378e7`) — OBSERVED

Read-only inspection of actual project source (see `SOURCE_MAP.md` and Gate D for details):
- `Game/Source/Game/Characters/PlayerCharacter.{h,cpp}` — `APlayerCharacter : ACharacter`,
  `UCharacterMovementComponent` (`GravityScale=1.6f`, `JumpZVelocity=620.0f`, `AirControl=0.35f`),
  Enhanced Input, `JumpStarted` / airborne `ExplosionJump` (double jump), `HandleDashInput`
  (V dash through `URuneParkour::Dash`), double-tap Shift dash, `HandleShiftInput`,
  `HandleGrappleInput`, `HandleTeleportInput`, `TryMantle` collision trace.
- `Game/Source/Game/Runes/RuneParkour.{h,cpp}` — `Dash(Direction, Distance, ResonanceCost)`
  calls `Character->LaunchCharacter(Direction*Distance, true, true)`; `ExplosionJump(Height)`
  calls `LaunchCharacter(FVector(0,0,Height), false, true)`; `GrapplePull` applies additive
  `LaunchCharacter(ToTarget.GetSafeNormal()*GrapplePullSpeed, true, true)` per tick;
  `AetherTeleport` does `SetActorLocation` after free-exit validation and cooldown.
- `Game/Source/Game/Runes/RunePhysicsTypes.h` — `RunePhysicsTuning::VDashBaseUU=200`,
  `VDashPerSqrt=126.5`, `ShiftDashUU=1200.0`, `VDashDistanceUU(Resonance)`;
  `FixedStepSeconds=1/60`; SI/UE boundary helpers; `TimeRate` clamps.
- `Game/Source/Game/Physics/PhysicalUnits.h` — SI authority (`StandardGravity=9.81 m/s²`),
  cm boundary conversions; note UE CharacterMovement default `-980 cm/s²` is not derived from it.
- `Game/Source/Game/Runes/RunePhysicsComponent.{h,cpp}` — `URunePhysicsComponent`
  (thermal/physical state, `ApplyCast`, `ApplyMaterialImpulse`, `NotifyGeboCast`,
  `ComputeImpactLoad(MassKg, ClosingSpeedMs)`, impact fracture thresholds,
  `RuneFieldChaos::FController` gravity controller; `ApplyKinetics` velocity delta path).
- `Game/Source/Game/Combat/SwordComponent.{h,cpp}` — `USwordComponent` (`StartAttack`,
  `StartParry`, `ParryWindow=0.5f`, `Damage=25.0f`, `OnParrySuccess`); currently no physical
  contact/impedance layer in that component.
- `Game/Source/Game/Creature/CreatureBehaviorComponent.h` — creature behaviour component;
  `CreatureData` and `CreatureGameplayTags` for data-driven creatures.
- `Game/Source/Game/World/WorldRulesData.h` — single home of world rules:
  `ActiveBodyBudget=350`, `FragmentCap=32`, `SimLodFluidParticleBudget=3000`, sim-LOD tiers,
  wind coefficients; NOT a character-controller contract.
- `Game/Source/Game/World/SimLoadGovernor.h` — frame budget (33.3 ms target, calm p95 28 ms
  from project docs) and cap scaling; budget owner for future simulation cost.
- `Game/Source/Game/Runes/WaterSphCore.h` etc. — existing AM/water solver; outside this scope.

Local contracts relevant to Gate D (read-only; not amended):
- **SMS = Structural Matter System** candidate contract: read-only reference in
  `terralab/sms-rd1-rd2-remediation-1` / `Game/docs/STRUCTURAL-MATTER-RD-1/STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md`
  (proposal `sms.structural.v1`; includes material regions, rest geometry, failure/impact energy
  ledger, WMS persistence link). No production SMS runtime in baseline source.
- **SPF** = SangiusPhysicsFramework (external repo `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework`,
  observed pin documented in `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json`);
  physical laws/reference/contracts, read-only. Game does not link SPF.
- **WMS** = durable envelope/revisions/identity/tombstones (`Game-WMS-*` worktrees; candidate
  not ratified; copper-only accepted scope). No runtime link in baseline.
- **Chaos** = UE rigid contacts/collision lifecycle owner (project `DEPENDENCY-MAP.json`
  authority summary).

## A.8 Evidence gaps / UNKNOWN register

1. Exanima, Toribash, Rain World internals: UNKNOWN; public claims only.
2. Overgrowth exact controller gains, solver iteration counts, balance torque policy,
   wall movement rules: UNKNOWN from inspected files; only structural evidence recorded.
3. UE 5.8 runtime behavior of PhysicsControl/ControlRig/IKRig and Chaos on the target machine:
   NOT_RUN (no lease). Docs pages served 5.9.
4. No public source for SMS/SPF/WMS runtime integration with characters in baseline: Gate D
   records proposed adapters only; no production integration claimed.
