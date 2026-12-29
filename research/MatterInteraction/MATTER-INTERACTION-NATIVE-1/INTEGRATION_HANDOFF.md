# MATTER-INTERACTION-NATIVE-1 — INTEGRATION_HANDOFF (RU / code EN)

Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`; branch
`terralab/matter-interaction-native-1`. Production не активирован; `BUILD=NOT_RUN`,
`TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`, `PRODUCTION_ACCEPTANCE=false`.
Вердикт: `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`; независимый аудит Qwen — PENDING.

## 1. API / units / lifecycle (owner = эта задача, caller = будущая интеграция)

Все типы в `namespace MatterNative` (`Game/Source/Game/Materials/Matter/`), единицы SI:
m, m^3, kg, s, K, J, W, W/K, W/(m K), J/(kg K), mol, Pa, mol/(Pa s), J/(mol K).
Конверсия cm↔m только на границе (`PhysicalUnits`), в ядро cm не входят.

| API | Units / semantics | Lifecycle / ownership |
|---|---|---|
| `FMatterPhaseCV::AddHeat(double DqJ, FMatterPhaseState&)` | J; transactional; reject `NegativeEnthalpy`/`NonFiniteInput` | caller owns; no UObject; single-thread/game-thread |
| `MatterNativeConduction1DCN(...)` | m, m^2, kg/m^3, J/(kg K), W/(m K), K, s | pure function; returns `FMatterResult` |
| `FMatterThermalGraph::Step(dt, bound, outSubsteps)` | W/K, J/K, K, s | caller owns graph; edge order canonicalized by StableId; ledger committed only on success |
| `FMatterThermalGraph::AddFieldSource(node, QJ, eventId, generation)` | J; generation/idempotent | reject leaves state+ledger hash unchanged; not a global event bus |
| `FMatterGasChain::Configure/StepChain/StepEdges/Inject/ZoneAverageEqualize` | m^3, K, mol, Pa, mol/(Pa s), s; `R=8.314462618` | caller owns; `Generation`/`AppliedEvents` local; no cross-system coordinator |
| `FMatterReactionReactor::Init/ApplyMethane/AddHeatDirect` | mol, J, J/mol; `FMatterChemistryData` local DTO | caller owns local fixture; chemistry tables not central; `GAMEPLAY_ABSTRACT` for cascade |
| `FMatterFireCascade::Init/Step/Run` | J, K, W/K, s | caller owns; explicit `GAMEPLAY_ABSTRACT`; `Mutant` default None |
| `FMatterDiffusionGrid::Init/StepFull/StepActive/RunFull/RunActive/StepActiveBudgeted` | K dimensionless coefficient; `BacklogChunks/continuation` | caller owns; bounded work; symmetric fluxes conserved |
| `MatterNativeCoarsen/Refine/ClosureRel/RefinedGradientLoss` | m^3, kg, J, K | pure functions; factor>=2; no remainder drop unless explicit bool |
| `FMatterArchivedChain/FMatterNaiveInplaceChain` | K dimensionless fraction | pure fixture kernels; order validated before mutation |
| `MatterNativeCaptureFieldSource` / `ResolveFieldDeposit` | K, J, J/K, kg/m^3, J/(kg K), W/(m K) | read-only snapshot from `FFieldState`/`FEnvironmentState`; one generic path; no per-rune branch |
| `MatterNativeBuildEnthalpyMaterial` / `ResolveWaterEnthalpyMaterial` | profile → `FMatterEnthalpyMaterial` | water refused unless `bAllowUnratifiedWater`/ratified explicit authority; no production activation |
| `MatterNativeCommitHeatToState(UMaterialStateComponent*, double J, bool volumetric)` | J (converted to float at existing UFUNCTION boundary) | dormant adapter; caller must be explicit single writer; never call alongside existing thermal path on same edges without owner decision |
| `MatterNativeBuildSmsPropertyProposal` | proposal only | does not touch SMS/structural solver |
| `MatterNativeBuildWmsGasSnapshot/PhaseSnapshot` | DTO; `bPersistable=false` | no WMS write, legacy save preserved |
| `MatterNativeBuildArsVisualSnapshot` | DTO; `bReadOnly=true`, `bMutatesPhysics=false` | no ARS call |
| `MatterNativeBuildSarBudgetProposal` / `MapWorkToSarProposal` | ms/edges/chunks advisory | `bActuatorGranted=false`, `bSchemaMatchClaimed=false` |
| `FMatterLocalCouplingMailbox` | local bounded queue cap 4096, drain 512 default | local only (sixth task owns global queue); `SeenRequestIds` bounded by caller's mailbox lifetime, no durable exactly-once claim |

Порядок событий/детерминизм: `AppliedEvents` — membership only; species/element order —
explicit `TArray` order in DTO; edge order — sort by `(StableId, NodeA, NodeB)`; active chunks —
ascending chunk key; mailbox — `(TickId, StableNodeId, RequestId)`. Hash — deterministic
FNV-1a over normalized IEEE-754 double bits/ints (not cryptographic; tests compare equality).
No `std::`, no exceptions, no global singleton; all state owned by caller instances.

## 2. Зависимости и точки входа

- Файлы лежат в существующем дереве модуля `Game/Source/Game/Materials/Matter/`.
  Новые `.cpp` должны подхватываться существующим правилом сборки модуля (UBT
  обходит дерево модуля; `Game.Build.cs` не изменялся). **Проверить это в будущем
  build-гейте**; если конкретная UBT-конфигурация потребует явный путь — это
  единственная возможная точечная правка, оставленная шестой задаче.
- Заголовки include-ятся как `"Materials/Matter/Matter*.h"`.
- Адаптеры включают существующие `Materials/MaterialProfile.h`,
  `Materials/MaterialStateComponent.h`, `Materials/TerraWaterCatalog.h`,
  `Runes/FieldState.h`; никаких новых зависимостей в `Game.Build.cs` нет.
- Тесты `Game.Materials.Matter.*` используют существующий `WITH_DEV_AUTOMATION_TESTS`
  и не требуют мира/UObject, кроме dormant commit-теста с `NewObject<UMaterialStateComponent>()`.

## 3. Что должен сделать шестой агент / Codex (точечные правки вне этой ветки)

1. Собрать `GameEditor` и запустить **точные** имена (wildcard запрещён):
   ```
   powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Game.Materials.Matter.ThermalConductionCosine+Game.Materials.Matter.ThermalGraphConservation+Game.Materials.Matter.GasExchangeConservation+Game.Materials.Matter.PhaseCycleLatentHeat+Game.Materials.Matter.ReactionElementConservation+Game.Materials.Matter.FireCascadeAbstract+Game.Materials.Matter.UpdateOrderPermutation+Game.Materials.Matter.ActiveChunksExact+Game.Materials.Matter.CoarseTransferClosure+Game.Materials.Matter.GuardsRejectUnchanged+Game.Materials.Matter.MutantControls+Game.Materials.Matter.AdapterContracts+Game.Materials.Matter.CouplingMailbox+Game.Materials.Matter.FrozenSpecFixture"
   ```
   Это команда будущего разрешённого гейта; сейчас НЕ запускалась. При расхождении
   компиляции C++ (нет такого прогона) править только `Materials/Matter/*`.
2. Water authority: получить решение владельца (`OPEN_BLOCKERS.json N02`); до него
   не включать `FMatterWaterProfileDecision` и не подменять RD fixture на catalog
   без явного акта. Зафиксировать, какие t_melt/t_boil авторитетны (сейчас catalog
   273.0/373.0 vs RD fixture 273.15/373.15).
3. Event queue/generation: передать в шестую задачу `FMatterLocalCouplingMailbox`
   как локальный образец; глобальный coordinator/очередь эта ветка не создаёт.
4. Integration opt-in (только после build/test/owner): не вызывать
   `MatterNativeCommitHeatToState` из существующих `PropagateHeat/ApplyPair`, пока
   не решён вопрос одного владельца на ребро (сейчас `ThermalPropagationSubsystem`
   уже применяет `ApplyPair` с calibration 20000). До этого — shadow-сравнение
   `FMatterThermalGraph` с существующим графом на fixtures, без записи.
5. Не менять `ThermalConductionScale`, SPH stepping, `MaterialReactions`,
   `MaterialContactReactions`, WMS/ARS runtime, SAR/SPF контракты.
6. Если нужен runtime-порт, добавить отдельный default-OFF флаг/адаптер с
   revalidate generation/fence и shadow-first (owner decision), не в этой сессии.

## 4. Rollback / migration

- **Rollback:** удалить `Game/Source/Game/Materials/Matter/` и
  `Game/docs/MATTER-INTERACTION-NATIVE-1/`; ни один production путь, заголовок,
  Build.cs, реестр или сохранение не изменён; отдельных миграций нет.
- **Migration:** (0) эта ветка — source candidate; (1) build + automation tests;
  (2) shadow C++ vs existing contact graph on RD fixtures; (3) owner decisions по
  воде/gas schema/event queue/SI vs calibration; (4) opt-in adapter default OFF;
  (5) WMS persistence только через WMS gate, legacy save сохраняется.

## 5. Вопросы, оставленные Codex/владельцу

- Нужен ли дополнительный путь в `Game.Build.cs` для вложенной папки (статически
  ожидается рекурсивный glob модуля; проверяется первым build-гейтом)?
- Какая авторитетная вода: catalog (`273.0/373.0`), RD fixture (`273.15/373.15`)
  или SPF? Нужен один ratified profile до активации E3 в runtime.
- Кто владеет межсистемной очередью событий и generation fencing (шестая задача)?
- Разрешить ли в будущем shadow-вызов `FMatterThermalGraph` рядом с
  `UThermalPropagationSubsystem`? Сейчас нет production activation.
- SAR/SPF schema mismatch и actuator — не предлагать; mapping остаётся advisory.
