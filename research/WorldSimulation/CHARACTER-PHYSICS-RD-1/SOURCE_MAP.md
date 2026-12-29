# SOURCE_MAP — CHARACTER-PHYSICS-RD-1

Access date for external sources: 2026-12-24. Classes: `SOURCE_VERIFIED`, `DOCUMENTED`,
`OBSERVED`, `HYPOTHESIS`, `UNKNOWN`. External content was read as data only; no external code
or assets copied. License details in `LICENSE_MATRIX.md`.

## 1. External primary sources

| ID | Source | Pin / URL | What is verified | Class |
|---|---|---|---|---|
| OG | Overgrowth official repo | `https://github.com/WolfireGames/overgrowth` @ `245fe4828631c84c0023d29d1525f5716ccb6106` | Apache-2.0 code; rigged-object active ragdoll (`riggedobject.cpp:1239-1310`, `SetGFStrength`), ragdoll on/off (`:2516,2561`), ragdoll strength (`:3022`), IK bones (`ikbone.h:29`, `animation.h:121/154/223`), foot/balance IK (`movementobject.cpp:2543-2685`), script state `on_ground`/`ledge` (`:1953-1975`), `WasHit` (`:1377`), attack data (`attacks.h:44-77`, `attacks.cpp:155-192`), cut/stab (`riggedobject.cpp:3189,3348,3486`), Bullet 2.89 bundled (`Projects/bullet3-2.89`, zlib) | SOURCE_VERIFIED |
| LU | Lugaru official repo | `https://github.com/WolfireGames/lugaru` @ `6a58b62858d9c3c3630abf00bf43075f65a09d38` | GPL-2.0-or-later code (`COPYING.txt`, headers); assets CC-BY-SA (`CONTENT-LICENSE.txt`); 50-joint skeleton (`Skeleton.hpp:39-55`), joint/muscle fields (`Joint.hpp`, `Muscle.hpp:40-66`), `Muscle::DoConstraint` (`Muscle.cpp:110-160`), `Skeleton::DoConstraints` (`Skeleton.cpp:108-155,244-270,443-468`), weapon physics/collisions (`Weapons.hpp`, `Weapons.cpp:192-285,425-447,469-548`) | SOURCE_VERIFIED |
| EX | Exanima official public pages | `https://store.steampowered.com/app/362490/Exanima/`, `https://baremettle.com/games/` | Physics-based combat, largely procedural animations, accurate collisions, force/impact determines damage, part-based armor, own engine; closed source, no solver internals | DOCUMENTED / internals UNKNOWN |
| TB | Toribash official public pages | `https://www.toribash.com/`, `https://store.steampowered.com/app/248570/Toribash/` | Turn-based physics sandbox; control character by controlling joints on body; 4 states per joint; 2006 release, Nabi Studios; closed source | DOCUMENTED / internals UNKNOWN |
| RW | Rain World official site | `https://rainworldgame.com/` (devlog link `https://forums.tigsource.com/index.php?topic=25183.0`) | Hybrid code+traditional animation for soft/bendable environment-responsive creatures; procedural animation; closed source | DOCUMENTED / internals UNKNOWN |
| UE | Epic Developer Community docs | `https://dev.epicgames.com/documentation/en-us/unreal-engine/control-rig-in-unreal-engine`, `.../ik-rig-in-unreal-engine`, `.../physics-driven-animation-in-unreal-engine` | Control Rig/Full-Body IK/Control Rig in AnimBP; IK Rig goals/solvers; Physics-Based Animation blend nodes `Set All Bodies Below Simulate Physics`, `Set All Bodies Below Physics Blend Weight`; pages rendered 5.9 on access date (project 5.8) | DOCUMENTED |
| UE58 | Local UE 5.8 install | `C:/Program Files/Epic Games/UE_5.8/Engine/Plugins/Animation/{PhysicsControl,ControlRig,IKRig}` | Directories exist read-only; runtime not executed | OBSERVED (existence) / runtime UNKNOWN |
| PJ | Project baseline | `Game` @ `edf378e7...` | See Gate D table: PlayerCharacter, RuneParkour, RunePhysicsTypes, PhysicalUnits, SwordComponent, RunePhysicsComponent, RuneRoomContact, RuneRoomPairImpact, SimLoadGovernor, WorldRulesData, CreatureBehaviorComponent, WaterSphCore etc. | OBSERVED |
| SMS | Structural Matter contract candidate | separate worktree `Game-SMS-RD1-RD2-REMEDIATION-1`, `Game/docs/STRUCTURAL-MATTER-RD-1/STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md` | Proposed `sms.structural.v1` candidate; not production baseline source | DOCUMENTED (read-only candidate) |
| SPF | SangiusPhysicsFramework | `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` (pins in `AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json`) | Read-only physical laws/reference; Game does not link SPF | DOCUMENTED (read-only dependency map) |
| WMS | WMS candidate worktrees | `Game-WMS-01A..01C-R2`; accepted core R2 copper-only | Durable envelope/revisions/identity/tombstones; no character provider; candidate not ratified | DOCUMENTED (read-only dependency map) |

## 2. Package artifacts and origin (all original, authored for this R&D)

| Artifact | Origin / purpose |
|---|---|
| `00-PREFLIGHT.md` | Baseline SHA, worktree, environment, rights/permissions |
| `GATE-A.md` | Evidence claims with URL/pin/path/line, classes, UNKNOWN register |
| `GATE-B.md`, `SPEC.json`, `SPEC_CHANGELOG.md` | Frozen model/units/criteria before implementation; one pre-implementation arithmetic correction |
| `GATE-C.md`, `raw/results.json`, `raw/unittest.log`, `raw/environment.json` | Offline CPU experiment evidence and reproduction |
| `GATE-D.md`, `INTEGRATION_HANDOFF.md` | Read-only architecture map and proposed adapters |
| `SOURCE_MAP.md`, `LICENSE_MATRIX.md` | Provenance and license checks |
| `REPORT.md` | Russian owner-facing summary and gate verdicts |
| `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `manifest.json` | Machine-readable verdicts/blockers/hashes |
| `tools/cp_model.py` | Original SI reduced-order models (no external imports beyond stdlib) |
| `tools/run_experiments.py` | Runs S1–S11, evaluates frozen criteria, writes raw JSON |
| `tools/gen_manifest.py`, `tools/verify_manifest.py` | Manifest generation and independent hash verification |
| `tests/test_invariants.py` | 17 unit/invariant/negative tests (unittest) |
| `scripts/run_all.py` | Reproduces experiments/tests, verifies manifest, logs exit codes |
| `raw/run_all.log` | Ephemeral command/exit log (excluded from manifest) |

## 3. Baseline files read (read-only; no edits)

`Game/docs/CANON.md` (§1, §2, §8, §11, §15 headings; design authority),
`Game/docs/NEXT.md`, `Game/docs/STATUS.md`, `Game/docs/SESSION-ROLES.md`,
`Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/REPORT.md`, `INTEGRATION_HANDOFF.md`,
`DEPENDENCY-MAP.json`;
`Game/Source/Game/Characters/PlayerCharacter.{h,cpp}`, `Characters/DashScalingTests.cpp`,
`Runes/RuneParkour.{h,cpp}`, `Runes/RuneLocomotionBindings.h`, `Runes/RunePhysicsTypes.h`,
`Runes/RunePhysicsComponent.h`, `Runes/RuneTypes.h`, `Runes/RuneRoomContact.h`,
`Runes/RuneRoomPairImpact.h`, `Runes/RuneAnimDemoActor.h` (names only),
`Combat/SwordComponent.{h,cpp}`, `Creature/CreatureBehaviorComponent.h`,
`World/WorldRulesData.h`, `World/SimLoadGovernor.h`, `Physics/PhysicalUnits.h`.
Older R&D evidence structure mirrored from `AM-SPH-INTEGRATION-PREFLIGHT-1`.

## 4. Not used / not trusted as primary

- User-provided prompt file is task instructions, not evidence; no claim relies on it.
- LLM/wiki/community reconstructions of Exanima/Toribash/Rain World internals: not used.
- No external code copied; no game assets downloaded/stored; local temp raw fetch cache outside repo
  is not part of package.
