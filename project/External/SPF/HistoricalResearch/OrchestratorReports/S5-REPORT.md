# ЗАДАЧА #005 — отчёт S5: доделка остатка исходной цели (запуск da71f70ad759, шаг S5)

Дата: 2026-12-06. Остаток взят из `.orch/R0-REPORT.md` §(г) (пункты 1–5), НЕ из брифа UE-5.8
(пункты брифа V7/FSharedString/порты/navmesh подтверждены задачей #003 как не-дефекты, не исполнялись).
Исходное поручение владельца: «продолжи с того места где остановился» → незавершённая полная регрессия C5.
Сборка GameEditor зелёная во всех прогонах (последний build-20261206-144409.log Result: Succeeded).

## 1. Правки (2, обе verified точным именем)

1. `Game.Levels.InteractPropsHaveMaterials` — PropMaterialAuditTests.cpp: whitelist PropAuditIsRealClass
   дополнен Soil. Причина: LabReactiveTile_Soil (профиль Loam, PlayRoomGameMode.cpp:317/936) добавлен
   после последнего green 11-24 (run-20261124-152043); Soil — реальный asset-backed каталожный профиль,
   intent ассерта сохранён (None/blank/Flesh по-прежнему отвергаются). Verify: run-20261206-142051 Success RESULT=0.
2. `Game.Levels.PlayRoomBodyBudgetCap` — PlayRoomTests.cpp: пин 200 заменён на канон
   WorldRules::ActiveBodyBudget=350 (WorldRulesData.h:43, LOG-47 BudgetRaised 350, 11-27); активаций
   400 (>350), чтобы кап реально упражнялся (не ослабление). Причина: тест E/D3 писался до LOG-47,
   последний green 11-23 (run-20261123-173308). Verify: run-20261206-143304 Success RESULT=0.
   Компиляционная правка доступа: MaxActiveBodies protected (C2248, build-20261206-142936) → публичная
   константа WorldRules.

Раскрытие harness-правок (лимит 3/3): (1) Soil whitelist, (2) BudgetCap канон-константа,
(3) POLYGON-FLOOR-DIAG лог в PolygonZoneTests.cpp (диагностика, контракт не меняет).
Коммиты: 6af051fe (Soil), fd02f2f7 (BudgetCap+diag, захвачен snapshot параллельного воркера), далее snapshot S5.

## 2. Пункты остатка R0 — статусы

- п.1 ИЗОЛИРОВАТЬ КРАШЕР: DONE. MaterialLabMoltenPresentation одиночно Success RESULT=0
  (run-20261206-141947, build-20261206-141947.log). Краш только в полном прогоне (Water.dll,
  накопленное состояние ~140 PIE-тестов; S4 molten.log тоже Success; NEXT.md «Full-suite Water.dll crash»
  — известный средовой). Код не правился (запретные зоны).
- п.2 ДОГНАТЬ LEVELS: DONE. Все 131 имя Levels упражнены: 88 (run-20261206-133305, C5) + 43 S5:
  Molten (141947), Rebuild* 5 (143019: 4 green + 1 red, КРАША НЕТ — гипотеза C5 «общий краш-путь»
  не подтверждена), хвост C1 16 (142322: 13 green), C2 21 (142501: 20 green).
  Итог Levels: 120 green / 11 red = 7 известных древесных known-red (сообщения совпали с baseline
  TREE-REBUILD-FINISH) + 4 новых blocked (ниже).
- п.3 ТРИАЖ НОВЫХ LEVELS: DONE (классификация, правки только в своей зоне — см. §1 и §4).
- п.4 ROOM / TIMESTOP: DONE (классификация blocked, правки канона/порогов не делались).
- п.5 СВОДКА + HANDOFF: этот отчёт + STATUS.md/HUMAN-QUEUE.md (anchor-based), snapshot.

## 3. Покрытие полной регрессии (инвентарь c5_test_names.txt = 583 имени)

537 завершены (492 green / 45 red), 3 крашера, 43 notRun (все FullRoom). Семейства (run-id 12-06):

| Семейство | Green/Total | Run | Красные |
|---|---|---|---|
| Casting/Characters/Creature/Magic/Materials/Physics/UI/World | 116/118 | 125105 (C5) | CanonicalSpells (new), ImmediateReserveRelease (known D6) |
| Data | 16/16 | 124928+124141 | — |
| Water | 23/23 (+4 stepping 123928) | 124141 | — |
| Runes EditorContext | 26/26 + 105/110 | 125850/125955 (C5) | OwnerRetirement/ProductionDoor (known), RuntimeCategories (среда NullRHI), Room/TimeStop (new) |
| FullRoom+Hybrid | 49/63 заверш., затем краш | 125334 (C5) | 14 FullRoom red (new/never-green) |
| FullRoom остаток | 3 green + 2 крашера | 144053/144253 (S5, ANTI-LOOP стоп) | 43 notRun |
| RenderAdapter / RuneRoom.F2a | 1/1 green; F2a 0/1 | 144053 / 144409 | F2a 15 err (never-green) |
| Levels | 120/131 | 133305+141947+142322+142501+143019+142051+143304 | 7 known wood + 4 new blocked |
| ClientContext (-game) | 27/39 | run-game-20261206-144536 (S5) | 12 (см. §4) |

## 4. Классификация красных (45)

KNOWN/PRE-EXISTING (12): 7 древесных (CentroidExact DIAG-D 0.0106>0.01; BirthVelocity sqrt(2gh);
ChipClearOfPieces 12; ClawCutsTree stump speed; ClosingSpeedAtRest; HeightLaw h=100; TreeCutRealChunks
voxel-fallback=1/sides=0 — все сообщения совпали с baseline level-gates.json:182);
OwnerRetirementScene/ProductionDoorScene (HUMAN-QUEUE Capture); RuntimeCategories (NullRHI, NEXT.md);
ImmediateReserveRelease (HUMAN-QUEUE D6); E7_DeathCleanup_Finite (red с 11-28, run-game-20261128-154935, 4 err → 6).

СРЕДОВЫЕ (1 в составе 45): FieldChaos.RenderedMatrix «Rendered fixture refuses NullRHI» (нужен RHI PIE).
Отдельно: LaboratoryReactiveTiles — red в полном прогоне S4, green в батче 133305 (порядок/накопленное
состояние; в итоговые 45 не входит, финальный статус green).

NEW BLOCKED — Numbers (32), правки НЕ делались (чужие зоны/канон/контракт):

Levels (4):
- MaterialLabFragmentsSimulateAndVisible + MaterialLabRebuildTreeCutVisibleDebris (семья): рез map-дерева
  (Actor_6, компаунд зарегистрирован SLICECOMPOUND) НЕ доходит до SliceRouter → legacy P5b voxel scatter
  (27 cells, sourceMesh=NULL). LABVISIBLE fragments=0 simulating=0 visible=0; UNIVFRACT-CUT gc=0;
  у Fragments точка реза Z=600 = макушка (тангенс). Fixture-путь режет через SLICE4 (compound=1 pieces=2
  chips=11 gc=0, лог 133305). Контракт тестов ожидает GC-фрагменты/видимый дебрис — противоречит канону
  cut=SLICE (AGENTS) + canon impact-hide приземлившихся половин. Last green: 11-30 (183914 LAB-VISIBLE).
  Решение владельца: чинить map-path регистрацию/lookup роутера ИЛИ переписать контракт на SLICE-кусочки.
- Polygon2kmZones: 8 нарушителей пола — ВСЕ Showcase-пропы X=244000..254000 (POLYGON-FLOOR-DIAG,
  run-143304), намеренный adjacent-showcase 11-27 (NEXT.md «showcase spawned adjacent (+250000)»)
  против feature-21 «все пропы на полу ±100000». Last green 11-26 (100829). Коллизия двух решений
  владельца → exempt Showcase ИЛИ убрать из GetProps/перенести. Плюс flaky «mountain simulating
  stones»: 0 в холодном одиночном (143304), ≥1 в тёплом батче (142322) — тайминг sim-acceptance.
- WaterFreezeTextureSwap: 12 Isa-кастов ПОПАЛИ (hit=Actor_114 effect=1 state=1, cost=358511 J каждый,
  ≈4.3 MJ холода потрачено, resonance 51→62), но T=293.0 НЕ изменилась, Phase=Liquid,
  SolidFraction=1.000 (несогласованное начальное состояние — ассерт «water froze» проходит вакуумно),
  mat=M_Lake. M_Snow-гейт Presentation (T<=273.16, MaterialStatePresentationComponent.cpp:176-182)
  корректно не свапает. Холод не доходит до энтальпии crate. Last green 11-24 (145141).
  Кросс-зона: cast-energy путь / water-coupling (фаза воды закрыта dd417278 — не переоткрывать без владельца).

Runes/Magic (3):
- ConvexFracture.Room: Fracture(2000) no-op — FractureJ=0 (ожид. 1400), детей 1/3, cost 2000 (ожид. 600),
  MagicJ=0. Green-истории на диске НЕТ. Похоже на certified-queue semantics из открытого D6
  ImmediateReserveRelease (прямой вызов без cast context refuse). Zona physics-modernization.
- TimeStopAtHorizon: TimeRate=0.985 = 1−0.9/60 → drain применился РОВНО 1 раз из 120 тиков.
  Last green 11-24 (125146). Гипотеза: sim-LOD сон/тир (LOG-47, 11-27) или демоция фазы EvaluateStellar;
  sleep-гейт RunePhysicsComponent.cpp:822-827. Канон-смежное (правила сна AGENTS §7) — не править.
- CanonicalSpells: «Dash called resonance spend (channel decreased)» false (CanonicalSpells.cpp:120),
  red батч+одиночно (125105/125229). Last green 11-23 (015557). Zona Magic.

FullRoom (14, run-125334): NotificationReplayReentry (регрессия, green 11-22 run-172846..190153);
AescMembershipB2, AescPreparationMomentsB2, DescendantIssuerF2c1B, DiagnosticProductionAdmissionCutsG1,
DiagnosticProductionAdmissionPump1G1, DiagnosticProductionWrapperAllowanceG1, DiagnosticVmReleaseDeathG1,
DiagnosticWrongThreadDeathG1, ExtendedBoundaryAuthoritySlice, FrozenStoneDiagnosticI08,
GeneratedNonidentityFrameF2b4R, GeneratedOriginalF2b4, LiveAdmissionR2D — green-истории на диске НЕТ.
Zona physics-modernization (RuneRoomVoxelSource/TestRoom) — отдельная сессия.

RuneRoom.F2a.SparseFracture (1, run-144409): 15 err («atomic ready», «missing output», budget rollback
11392 vs 14629). Истории нет. Zona SparseVoxel — отдельная сессия.

ClientContext cast-семья (6, run-game-144536): P1_Cast_At_Cursor, P1b_Cast_Miss_No_Spend,
P1d_Cast_No_Effect, P1f_Cast_Invalid_Magnitude_Preflight, VoidPrice.Caster_Integration,
P5b_VoxelPrototype.FractureScatter. Общий корень: probe-трасса попадает в ЧУЖОЙ Actor_2 в позиции
дамми (15000,500,300) → CastAtCursor не срабатывает (channel 30→30, chain не очищен, dummy HP 100).
Baseline: NEXT.md 11-24 ClientContext резонанс/void 18/18 green. Регрессия окна 11-24→12-06
(SLICE-router early-out / penetrating energy / P2-8 broadphase — кандидаты). Zona CS2–CS3.
C2_NegativeSource_UnequalK (10 err: Q_neg −25 не snapped, sign symmetry) и D4_TwoSimultaneousWorlds
(pair count 275 vs 1 — изоляция миров) — green-baseline на диске нет, Runes core.
P5a_InputBindings/P6_LocomotionBindings «Input lifecycle timeout phase=restore/yield within 10s» —
кандидаты средовые (unattended -game), нужен RHI-прогон для вердикта.

## 5. Реестр крашеров (не чинить в этой сессии, зоны чужие)

1. MaterialLabMoltenPresentation — только полный прогон (Water.dll, накопленное состояние);
   одиночно green (141947 + S4 molten.log). Средовой, известный (NEXT.md).
2. FullRoom.MeshPublishRollback — краш и в батче (125334) и одиночно (125757, 0 завершено).
3. FullRoom.RenderTransformMaterials — assert `!Pending && !Committed && !Old && !LifecycleRetired`
   RuneRoomRenderAdapter.cpp:21 (run-144053).
4. FullRoom.ResidentIntegrityR2 — ENGINE assert MeshElementIndexer.cpp:109
   `PerChannelIndices[...].StaleKeyIndices.Contains(KeyIndex)` (run-144253).
ANTI-LOOP: 2 краша батчей G/G2 → стоп, третий батч не запускался. 43 FullRoom notRun — отдельная сессия
physics-modernization (по одному, с изоляцией крашеров).

## 6. Параллельный воркер

Запуск cf806d0f8078 активен параллельно: R1b-прогон Game.Casting завис (0 тестов за 10 мин),
убит собственным враппером по таймауту в 14:18:45 (не нами); его snapshot fd02f2f7 захватил наши
test-правки; его одиночные Levels-прогоны 143157/143247/143337/143454/143540 (все 1/1 green).
Мьютекс build_ue.ps1 соблюдался; чужие процессы не убивались.

## HANDOFF

СОСТОЯНИЕ: сборка GameEditor зелёная (build-20261206-144409.log). ФАЗА 1 воды закрыта dd417278
(приёмка владельца отдельно). Полная регрессия 12-06: 537/583 завершено, 492 green / 45 red
(12 known/pre-existing + 1 средовой FieldChaos.NullRHI + 32 new blocked, разбивка §4),
3 крашера, 43 FullRoom notRun.
2 новых красных починены и verified (InteractProps Soil, BudgetCap 350). Levels 120/131.
ДОЛГ ВОРКЕРА НЕТ по пунктам R0 1–5: все закрыты (правки/классификации/evidence).
РЕШЕНИЯ ВЛАДЕЛЬЦА (вынесены в HUMAN-QUEUE «S5-регрессия»): cut-контракт GC vs SLICE (2 теста),
Showcase vs пол (Polygon), холод Isa не доходит до воды (WaterFreeze), TimeStop drain/sim-LOD,
Room/F2a certified-queue (связано с D6), cast-семья -game (6), FullRoom 14 red + 43 notRun + 3 крашера
(отдельная сессия), CanonicalSpells dash, приёмка WATER-2-HARDCODE/GEN-1..3 (прежнее).
СЛЕДУЮЩАЯ СЕССИЯ: physics-modernization FullRoom (крашеры по одному) ИЛИ cast-семья CS2–CS3 —
по решению владельца; GEN-1..3 только после приёмки фазы 1.
EVIDENCE: все run-id в §3–4; логи Game/Saved/Logs/Tests-20261206-*.log и Tests-game-20261206-144536.log;
отчёты Game/Saved/Automation/run-20261206-*/index.json; скрипты .qwen/tmp/s5_*.ps1; списки
.qwen/tmp/s5_notrun.txt, s5_gap.txt, s5_batchG_names.txt, s5_batchF_names.txt.
