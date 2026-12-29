# INTEGRATION_HANDOFF — WORLD-SIMULATION-NATIVE-1

**Статус:** `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`, `PARTIAL` (source-only), `INDEPENDENT_REVIEW_PENDING`.
`BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`, `PRODUCTION_ACCEPTANCE=false`.
База: `7abb51be6d543091abc9835c6a63f0f2b225ccae`; ветка `terralab/world-simulation-native-1`;
worktree `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-Native1`.

## 1. Что нужно шестому агенту (Codex / центральная интеграция)

1. Выдать отдельный разрешённый UE slot: GameEditor build + точные automation имена ниже;
   сначала проверить компиляцию новых `.cpp` (UE модуль `Game` подхватывает их существующим glob,
   Build.cs менять не требуется). Если появятся предупреждения unity-сборки — не переименовывать
   чужие символы; новые helper-имена уже префиксованы `Ws*` / `FWs*`.
2. Запустить `Game.WorldSim.*` тесты в `-game`/Editor layer, где доступен `FPaths::ProjectDir()`
   (fixtures лежат в `docs/WORLD-SIMULATION-NATIVE-1/fixtures`).
3. При успешной сборке/прогоне обновить `PORT_MATRIX.json` статусы `NOT_RUN`→фактические,
   `manifest.json`, `REPORT.md` (без self-acceptance).
4. Только после owner approval: подключить PROPOSED адаптеры (ниже). Никаких автоматических
   изменений `Build.cs`, `Config`, `Content`, production call sites в этой задаче нет.

## 2. Точные automation test names

Unit (32): `Game.WorldSim.Worldgen.{DeterminismAndSeedSensitivity,OrderIndependence,ResolutionIndependence,NegativeOrderRejected}`;
`Game.WorldSim.Events.{SnapshotTailReplay,DuplicateIdempotent,ConflictKeyRejected,OutOfOrderRejected,TamperDetected,SchemaMigrationPreservesIds,LoadOrderIndependentStateHash}`;
`Game.WorldSim.Store.{CommitAndRecover,CrashPointsRecoverLastCommitted,CorruptLatestFallsBackOrFailsClosed}`;
`Game.WorldSim.Region.{MovingObjectExactlyOnceAndConserved,SaveLoadAllSplitTimes,BoundaryOwnershipAndUnloadReload,BackwardsTimeRejected}`;
`Game.WorldSim.Economy.{SingleTankEventVsAnalytic,MassConservationEventDriven,FullTickConvergenceAndThresholds,CausalDeficitTrace,TransitionNoDoubleCount}`;
`Game.WorldSim.Agents.{DeterministicEventDriven,BudgetAndFrameCap,FullTickConvergenceAndThresholds,ScalingAndEventBudgetRatio}`;
`Game.WorldSim.Society.{Deterministic,LedgerClosureAndTransferCap,PhysicalTruthSeparateFromSocialEstimates,EnsembleNoHardcodedWinner32x3650,CostIndependentOfPopulation}`.
Доп.: `Game.WorldSim.Canonical.GoldenVectorsAndHashes`, `Game.WorldSim.Adapters.{DomainSeedClockAndMaterialization,ZoneDeltaFailClosedAndHandoffRollback}`,
`Game.WorldSim.Mutations.AllElevenMutantsBreakTargetedInvariants` (11 mutant controls).

## 3. API, единицы, lifecycle, зависимости

- Namespace `WorldSimNative`; единицы SI: s, m, kg, J, persons, AP. Конверсия в UE cm/cm-s —
  только на будущей границе адаптера (не подключена).
- `WsWorldgenGenerate(seed, optional order)` → `FWsWorldgenResult {State, StateHash, stats}`;
  конфиг seed=1337, diameter 1024 m, chunk 32 m, radius 512 m — совпадает с `docs/data/world/world.csv`.
- `FWsEventLog::Append/Verify/TailAfter`; `WsReplayFromGenesis`, `WsMakeSnapshot`,
  `WsReplayFromSnapshot`, `WsMigrateSnapshot`; ошибки — `EWsEventError` (без C++ exceptions).
- `FWsTestStore::Commit/Recover/Cleanup`; путь только `WsStoreMakeTestRoot()` (OS temp prefix
  `worldsim-rd-store-`). `FWsTestStoreJournal` реализует `IWsJournalDurableStore`.
- `WsRegionNewWorld/AdvanceTo/SerializeState/DeserializeState/WorldHash`.
- `FWsEconNetwork`, `WsEconMakeDefaultNetwork`, `FWsEconSim::AdvanceEvent/AdvanceActive`,
  `WsEconCausalTrace`; ledger per material double.
- `WsAgentsRunEventDriven`, `WsAgentsRunFullTick`; `WsAgentDayS=86400`,
  `WsAgentBudgetApPerDay=24`, `WsAgentMaxDecisionsPerFrame=32`.
- `WsSocietyRunEmpire/RunEnsemble/CostProbe`; social fields `ESTIMATE` в [0,1], физика только
  через явные ledger-потоки.
- Адаптеры (PROPOSED, локально, не вызываются production):
  - `WsAdapterDomainSeedU64/32` — domain separation для WGS;
  - `WsAdapterBuildMaterializationRequest` — только approved request; для biome=="water" при
    `bWaterShapeResolved=false` возвращает `water_shape_unresolved` (water shape не выдумывается);
  - `FWsClockCursor` + `IWsAbsoluteClockSource` + `WsAdapterAdvanceClock` — абсолютный курсор
    `GameTimeSeconds`, contiguous интервалы [last, now], active/remote без двойного времени;
  - `FWsZoneStateDelta` + `WsAdapterValidateZoneDelta` + `WsAdapterCommitZoneDelta` — валидация
    snapshot hash и tail chain ДО применения, unknown schema fail-closed, commit в инъецированный
    store, затем контроль recover hash;
  - `WsAdapterPrepareHandoff/CommitHandoff/RollbackHandoff` — generation guard, exactly-once
    по event_id, cargo conservation, snapshot in-flight, rollback.

## 4. Предлагаемые точечные patch points (НЕ применены в этой ветке)

1. **GameTime/clock persistence (PROPOSED):** владелец `World/GameTimeSubsystem.*` + WMS/WD3
   persistence: хранить `LastIntegratedGameTimeSeconds`, `RegionId`, `EWsSimMode`, `IntervalCount`
   в zone snapshot (SchemaVersion+1, migration fail-closed). До контракта cursor живёт только
   в памяти/инъецированном store.
2. **WMS durable seam (PROPOSED):** `FWsZoneStateDelta` envelope (`kind=worldsim.zone-delta/v1`,
   `zone_id`, `revision`, `state_hash`, `snapshot`) — кандидат payload для WMS/ZoneDisk,
   но WMS остаётся единственным durable authority; scoped copper provider не расширять.
   При интеграции заменить `FWsTestStoreJournal` на WMS-адаптер, сохранив fail-closed проверки.
3. **WGS (PROPOSED):** передавать `FWsMaterializationRequest` в WGS receipt pipeline;
   generation pipeline не дублировать. Water shape unresolved остаётся блокером до контракта WGS.
4. **ARS/SAR (PROPOSED):** только чтение snapshot/ESTIMATE метрик; SAR actuator = NONE;
   schema match NOT_VERIFIED. Никакие визуальные/physics-механизмы R3 не меняются.
5. **Save schema migration:** v1→v2 (`stock`→`stocks`, `units=SI`) уже реализована и
   идемпотентна; production schema `UZoneSaveGame::SchemaVersion` не менялся.

## 5. Rollback / migration

- Rollback = revert/add-only удаление папок `Game/Source/Game/WorldSimNative/` и
  `Game/docs/WORLD-SIMULATION-NATIVE-1/`; production-файлы не затронуты.
- Feature flags/активации нет; default OFF по построению (нет call sites).
- Store: при крахе/повреждении текущей generation восстанавливается previous manifest;
  при отсутствии валидной — явный `StoreCorrupt`, без silent reset.
- Миграция snapshot v1→v2 сохраняет ID и числовые величины; unknown version → fail-closed.

## 6. Вопросы Codex / владельцу (open)

- Персистентность `GameTimeSeconds` и per-region cursor (нет контракта).
- Границы WMS provider (общий vs scoped copper) и durable envelope ratification.
- Cross-language floating parity C++/UE vs Python golden (WS-B3) — проверить после сборки.
- WGS materialization contract и water shape; ARS/SAR schema match NOT_VERIFIED.
- Калибровка society/economy параметров (не из `materials.csv`, калибровочные гипотезы).
- Real crash/NTFS cache loss harness и атомарность диска на целевом железе.
