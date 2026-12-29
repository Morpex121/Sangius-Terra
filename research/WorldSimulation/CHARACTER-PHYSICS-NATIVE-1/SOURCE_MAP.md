# SOURCE_MAP — CHARACTER-PHYSICS-NATIVE-1

Access date: 2026-12-24. Baseline (`7abb51be6d543091abc9835c6a63f0f2b225ccae`,
`codex/central-integration-1`) inspected read-only. RD source package read via `git show/ls-tree`
at `03fc96a02edade606e3ccca1b7a0670df1194962` (`terralab/character-physics-rd-1`).

## 1. RD source package (provenance, no cherry-pick)

| RD artifact | Git blob (03fc96a0) | Role in native port |
|---|---|---|
| `Game/docs/CHARACTER-PHYSICS-RD-1/tools/cp_model.py` | `12eb5dc95f88ccd72a342af17623d7eca897fcf1` | Original SI reduced-order reference models; source of S1–S10 algorithms. Original project-internal Python; no external code. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/tools/run_experiments.py` | `f54ca025aa3a5c14c82befbbf7686432b692770f` | Scenario fixtures, thresholds, criteria, negative controls. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/tests/test_invariants.py` | `989f7200ab258a20ff5bdccac0e9dad405ccc522` | 17 unit/invariant tests ported to C++ automation tests. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/SPEC.json` | `cf9f27bc8116e015a62f25ad49879297e4630869` | Frozen 11 scenarios / 77 criteria. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/raw/results.json` | `1dbee07a62fc5f9616d26f273a5425db87925704` | RD reference actuals; frozen 40 tunneling speeds and recovery omega seeds copied. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/GATE-D.md`, `INTEGRATION_HANDOFF.md` | `6c7acc386df5dd50f10c4bd5f1d3d39749e3c386`, `5c2d91fff302f9e2a17ac2305222ddfe93e586c5` | Architecture map, proposed adapters, units/ownership. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/evidence/independent-review.md` | `30118543a2c869d0e3cc3eff410f54df7f210bb0` | Review #1 REJECT → fixes `78d1fc31` → review #2 ACCEPT_WITH_NOTES. |
| `Game/docs/CHARACTER-PHYSICS-RD-1/LICENSE_MATRIX.md` | `3620b144d143fb78683ed8fe6c7299b94f568d10` | License dispositions (no external code/assets copied). |

## 2. Baseline symbols verified read-only (SHA `7abb51be`)

| Symbol | Path:line | Observed | Native use |
|---|---|---|---|
| `APlayerCharacter : ACharacter` | `Game/Source/Game/Characters/PlayerCharacter.h:24` | legacy movement/input authority; Abstract | future adapter owner only (no edit) |
| `GravityScale` / `JumpZVelocity` | `Game/Source/Game/Characters/PlayerCharacter.cpp:93-94` | `1.6`, `620 cm/s`; world gravity `-980 cm/s²` not derived from `StandardGravity` | do not conflate; units boundary test |
| `HandleDashInput` | `Game/Source/Game/Characters/PlayerCharacter.cpp:406` | V dash / double-Shift path | future action-impulse adapter point |
| `URuneParkour::Dash/ExplosionJump` | `Game/Source/Game/Runes/RuneParkour.cpp:33,38`; `RuneParkour.h:7,11` | `LaunchCharacter` velocity semantics; resonance cost, no stamina | S7 uses `ShiftDashUU=1200 cm/s=12 m/s`, jump `620 cm/s=6.2 m/s` |
| `RunePhysicsTuning::FixedStepSeconds` | `Game/Source/Game/Runes/RunePhysicsTypes.h:49` | `1/60` | S9 step; chain policy default candidate |
| `RunePhysicsTuning::ShiftDashUU` | `Game/Source/Game/Runes/RunePhysicsTypes.h:103` | `1200.0f` | boundary consistency test |
| `PhysicalUnits::StandardGravity` | `Game/Source/Game/Physics/PhysicalUnits.h:31` | `9.81 m/s²`; `CmPerM=100` | `G0`; all conversions at UE boundary |
| `USwordComponent` | `Game/Source/Game/Combat/SwordComponent.h:8,13,17-19`; `.cpp:7` | `SwordMesh`, `Damage`, sweep damage only; no mass/COM/material/impulse ledger | `ExtractSwordGeometry` reads real `SwordMesh` bounds; `BuildSwordContactRequest` outputs DTO; no damage recompute |
| `URunePhysicsComponent` | `Game/Source/Game/Runes/RunePhysicsComponent.h:303`; `.cpp:119,445,977,1123` | `ApplyCast/ApplyKinetics/ComputeImpactLoad`; character gravity unsupported | read-only vocabulary; no production edit |
| `RuneRoomContact` / `FWork` | `Game/Source/Game/Runes/RuneRoomContact.h:5,50` | SI ledger vocabulary (`UnframedCorrection`, energy residual) | mirrored in 3D contact solve semantics; not called as character API |
| `RuneRoomPairImpact::FResult/Solve` | `Game/Source/Game/Runes/RuneRoomPairImpact.h:10,36` | pure SI two-body impulse audit | vocabulary/proposed contract alignment |
| `RuneRoomRigidBody` | `Game/Source/Game/Runes/RuneRoomRigidBody.h` | SI rigid kernel, tensor, failure enum | observed only; new kernels kept separate |
| `UCreatureBehaviorComponent::UpdateBehavior` | `Game/Source/Game/Creature/CreatureBehaviorComponent.h:20,41` | abstract deterministic behavior; tick off by default | future read-only AI feature consumer |
| `USimLoadGovernorSubsystem::FrameBudgetMs/GetActiveBodyCount` | `Game/Source/Game/World/SimLoadGovernor.h:44,104` | 33.3 ms frame budget, body census | telemetry proposal only; no scheduler |
| `WorldRules::ActiveBodyBudget` | `Game/Source/Game/World/WorldRulesData.h:43,149` | `350` | `ProposeCharacterLod(50, 350)` verifies 400 > 350, near-3 total 150 |

## 3. Native files authored in this task (new, original)

All files under `Game/Source/Game/CharacterPhysics/` and `Game/docs/CHARACTER-PHYSICS-NATIVE-1/`
are original C++/Markdown/JSON authored for this task. Algorithmic provenance: RD original
Python model (`cp_model.py`, `run_experiments.py`, `test_invariants.py`, project-internal) with
review #1/#2 corrections; no external source code, assets, or binaries copied. No new `.uasset`,
AnimBP, Config, Build.cs, or `.uproject` changes.

## 4. External evidence / licenses (summary from RD LICENSE_MATRIX)

- Overgrowth (`WolfireGames/overgrowth` @ `245fe482…`) Apache-2.0 code; read-only concept evidence
  in RD; **nothing copied**; bundled Bullet zlib concept only.
- Lugaru (`WolfireGames/lugaru` @ `6a58b628…`) GPL-2.0-or-later code / CC-BY-SA assets;
  **no GPL code copied**; excluded from proprietary path.
- Exanima, Toribash, Rain World — closed source; documentation-level statements only; internals
  UNKNOWN.
- UE 5.8 docs/installation — documentation/read-only existence; no engine code copied.
- Project baseline — project-internal; read-only references and small identifiers only.

## 5. Provenance of test fixtures

- S2 IK targets, static limb offset `(0.15,-0.10)`, S5/S10 parameters, S3 mass/dt grid: RD
  `SPEC.json` / `run_experiments.py`.
- S8 40 tunneling speeds: frozen RD `raw/results.json` (`GetTunnelingSpeedFixture40`); unit test
  additionally uses RD `test_invariants.py` linear list `1+2.5*i`.
- S10 recovery omega seeds: frozen RD `raw/results.json` values
  `{-0.07709821319547108, -0.02146404704990637, 0.0970364477611588}` (RNG seed `20261224`).
- S9 cost model seed `20261224`; deterministic LCG in C++ (`CHANGED_MODEL` documented; state-hash
  equality is self-consistency criterion).
