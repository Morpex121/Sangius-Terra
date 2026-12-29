# CHARACTER-PHYSICS-NATIVE-1 — FILE_OWNERSHIP

Baseline: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(also `terralab/am-numerical-core-native-1`), agreed for parallel native tasks.
Source package: `terralab/character-physics-rd-1` @ `03fc96a0` (reviewed final).

## Existing components inspected read-only (no edits)

- `Game/Source/Game/Characters/PlayerCharacter.{h,cpp}` — legacy character/movement authority.
- `Game/Source/Game/Runes/RuneParkour.{h,cpp}`, `RunePhysicsTypes.h` — dash/double jump tuning.
- `Game/Source/Game/Physics/PhysicalUnits.h` — SI<->UE boundary and StandardGravity.
- `Game/Source/Game/Combat/SwordComponent.{h,cpp}` — sweep damage component; adapter reads public
  `SwordMesh`/`Damage` only.
- `Game/Source/Game/Runes/RunePhysicsComponent.h`, `RuneRoomContact.h`,
  `RuneRoomPairImpact.h`, `RuneRoomRigidBody.h` — existing SI ledger vocabulary.
- `Game/Source/Game/Creature/CreatureBehaviorComponent.h` — future AI feature consumer.
- `Game/Source/Game/World/SimLoadGovernor.h`, `WorldRulesData.h` — budget `ActiveBodyBudget=350`.
- `Game/Source/Game/Game.Build.cs` — unchanged; new pure headers/cpps are auto-collected by UBT.

## New files owned by this task

Under `Game/Source/Game/CharacterPhysics/` (new directory, no existing owner):

- `CharacterPhysicsTypes.h` — constants, failure enum, finite checks, shared pose DTO.
- `CharacterPhysicsPendulum.{h,cpp}` — S1 pendulum, S2 two-link/IK/static limb.
- `CharacterPhysicsJoints.{h,cpp}` — S3/S8 PD joint, impedance gains, bounded chain/substeps,
  actuator work ledger.
- `CharacterPhysicsContact.{h,cpp}` — S4 impact, S8 contact/tunneling, 3D effective-mass
  impulse solve, bounded correction, swept CCD interface/fallback.
- `CharacterPhysicsBalance.{h,cpp}` — S5 balance, S10 wall/recovery, arbitrary local gravity/up.
- `CharacterPhysicsTransition.{h,cpp}` — S6 handoff, S7 gravity/dash/jump ledgers.
- `CharacterPhysicsAI.{h,cpp}` — pure observable action admissibility/utility, trajectory
  forecast, deterministic limited-horizon test-only selector.
- `CharacterPhysicsAdapters.{h,cpp}` — proposed SMS/SPF/WMS DTOs, generation/dedup, visual pose
  snapshot, budget/LOD proposal, sword contact request adapter.
- `CharacterPhysics*Tests.cpp` — automation tests (`WITH_DEV_AUTOMATION_TESTS` only).

Under `Game/docs/CHARACTER-PHYSICS-NATIVE-1/`: all handoff/report/manifest files listed in the
task contract.

## Forbidden edits (owned by other zones / sixth integrator)

- Any existing file listed above, `Game.Build.cs`, `.uproject`, `Config/`, `Content/`, `Defaults`.
- `Runes/RuneMatrix.cpp`, `RuneFieldChaos*`, SMS/SPF/WMS/ARS/SAR/SPH sources.
- No production call sites are added: new code is test-only and adapters are PROPOSED/default-OFF.
