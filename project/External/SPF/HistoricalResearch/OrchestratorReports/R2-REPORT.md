# ЗАДАЧА #003 — отчёт R2: остаток регрессии Levels (п.2 списка R0(г), запуск cf806d0f8078)

Дата: 2026-12-06, 14:27–14:41 локально. Исполнитель: Qwen Coder (task 003, step R2).
Взят ОДИН пункт — п.2 «Догнать остаток регрессии Levels (~38 notRun + семья MaterialLabRebuild*)»,
первый незакрытый в (г): п.1 к моменту старта уже имел evidence S4 (изолированный molten = Success,
краш только в батче, стек UnrealEditor-Water.dll). П.1 дополнительно закрыт каноническим харнессом
(run-20261206-143157, RESULT=0). Правок кода исполнитель НЕ делал (единственная попытка edit — no-op,
файл уже исправлен внешним писателем, см. инцидент ниже).

## Инцидент: параллельный писатель и красная сборка (раскрытие)

- 14:16–14:30 в дереве появились ВНЕШНИЕ правки тестов (не этого исполнителя):
  PropMaterialAuditTests.cpp (+Soil, коммит 6af051fe 14:17:50), PlayRoomTests.cpp (бюджет 200→350
  LOG-47) и PolygonZoneTests.cpp (+POLYGON-FLOOR-DIAG) — коммит fd02f2f7 14:27:51 (snapshot R2).
- Первая сборка R2 (build-20261206-142751.log) RESULT=1 BUILD_FAILED: C2248
  PlayRoomTests.cpp(375,381) — обращение к protected URuneActiveBodyBudget::MaxActiveBodies
  во внешней правке. Это foreign_compile_error, НЕ дефект кода проекта.
- 14:30:10 внешний писатель сам исправил C2248 (WorldRules::ActiveBodyBudget, публичная константа
  350, та же семантика), коммит f4419dcb 14:30:19, сборка build-20261206-143019.log Succeeded.
  Попытка edit этого исполнителя (14:29) не применилась — файл уже содержал исправление; правка
  не делалась. Исполнитель дождался чужой сборки (dotnet 17432) и чужого тест-прогона
  (UnrealEditor-Cmd 18724, старт 14:31:04) перед своими запусками — мьютекс/файлы не конфликтовали.
- Вывод для оркестратора: между шагами R1b→R2 кто-то (оркестр/параллельный воркер) правит
  Levels-тесты. Координация писателей обязательна; snapshot коммитит чужие незавершённые правки.

## Прогоны (все через tools/ue/build_ue.ps1, сборка перед каждым — зелёная)

| # | run-id | Состав | Итог | RESULT |
|---|---|---|---|---|
| 1 | run-20261206-143157 | MoltenPresentation (изолированно) | 1/1 Success | 0 |
| 2 | run-20261206-143247 | RebuildMetalMeltsNotShatter | 1/1 Success | 0 |
| 3 | run-20261206-143337 | RebuildMetalRestsOnPodium | 1/1 Success | 0 |
| 4 | run-20261206-143454 | RebuildTreeCutVisibleDebris | 1/1 Success | 0 |
| 5 | run-20261206-143540 | RebuildWaterFreezes | 1/1 Success | 0 |
| 6 | run-20261206-143626 | RebuildWoodFloatsStoneSinks | 1/1 Fail (known) | 12 |
| 7 | run-20261206-143723 | батч B: 13 имён (Tree/Water/NoBigMountains/NPCStub/PlayRoom×6) | 12/13, Fail TreeCutRealChunks (known) | 12 |
| 8 | run-20261206-143820 | батч C: 12 имён (PlayRoom×2/Polygon/Production×3/Rework×6) | 11/12, Fail Polygon2kmZones (НОВЫЙ кандидат) | 12 |
| 9 | run-20261206-143928 | батч D: 12 имён (ReworkProductionFire/RuneInput/School×7/TestRoom/Water×2) | 11/12, Fail WaterFreezeTextureSwap (НОВЫЙ кандидат) | 12 |

Логи: Game/Saved/Logs/Tests-<run-id>.log; отчёты: Game/Saved/Automation/<run-id>/index.json;
сборки: C:/Temp/ue-runs/build-<_stamp>.log (143157/143247/143337/143454/143540/143626/143723/143820/143928 — все Result: Succeeded).
ANTI-LOOP: каждый тест — одна попытка, повторов не было. Крашей НОЛЬ (ни RESULT=14, ни RESULT=15).

## Покрытие

Все 43 имени из .qwen/tmp/s5_notrun.txt прогнаны (1 molten + 5 Rebuild* по одному + 37 в трёх батчах).
Семья Levels закрыта полностью: 88 завершённых из run-20261206-133305 + 43 = 131 имя
(исходный батч run-20261206-130618). «~38 notRun» больше нет.

Семья Rebuild* («общий краш-путь RuneFieldChaos» по метке C5): в изолированных прогонах НЕ крашится —
4/5 green, 1 известный red. Батч-краш (S4: стек UnrealEditor-Water.dll после ~148 PIE-тестов;
133305: после 88) — эффект накопленного состояния сессии, не отдельных тестов. Чужое не правилось.

## Классификация 4 красных

1. **MaterialLabTreeCutRealChunks** — ИЗВЕСТНЫЙ known-red древесного baseline (7-й из списка
   level-gates.json TREE-REBUILD-FINISH). Errors: voxel-cube fallback=1, compound sides=0, ledger=false.
   run-20261206-143723. Не новый.
2. **MaterialLabRebuildWoodFloatsStoneSinks** — ИЗВЕСТНЫЙ red LAB-REBUILD 2026-11-30
   (level-gates.json: RED 3/8 run-20261130-153525; root cause задокументирован: CopyRoom
   DOUBLE-APPLIES transform → stone спавнится вне бассейна). Errors: stone simulates / wood floats /
   stone sunk. run-20261206-143626. Два металлических теста той эпохи теперь green (пп.2–3 таблицы).
3. **Polygon2kmZones** — НОВЫЙ кандидат (вне древесного baseline). 8 errors «prop stays on the 2 km
   floor». POLYGON-FLOOR-DIAG (Tests-20261206-143820.log, 09.38.59): 8 Showcase-пропов Zone_Props
   (Actor_2386–2393: Prop_WoodCrate×3, Prop_Stone×3, Prop_Bar, Prop_IceTile) стоят
   X=244000–254000 см (2.44–2.54 км) при полу ±100000 см. Это витрина за пределами 2 км —
   дефект размещения (PolygonGameMode showcase row) либо устаревший ассерт теста. Параллельный
   писатель уже добавил диагностику в PolygonZoneTests.cpp (fd02f2f7) — триаж за ним/п.3.
4. **WaterFreezeTextureSwap** — НОВЫЙ кандидат, РЕГРЕССИЯ относительно green 2026-11-24
   (PLAYTEST-ФИКСЫ 18/18 run-20261124-215027, спека R-rune-school-effects.md:485).
   WATERICE-DIAG (Tests-20261206-143928.log, 09.40.07): **T=293.0 Phase=1(Liquid) SolidFraction=1.000
   mat=M_Lake**. 12 Isa-кастов попадают в Actor_114 (RUNECAST effect=1 state=1, cost=358511 J каждый,
   resonance 51→62), но температура WaterCrate НЕ изменилась. Ассерт «water froze (solid fraction
   high)» проходит ВАКУУМНО: каталожный Water ships SolidFraction=1 при Phase=Liquid (зафиксировано
   LAB-STABLE, level-gates.json:152). Презентация не свапает M_Lake→M_Snow, т.к. Phase=Liquid —
   свап-логика ведёт себя корректно; дефект выше: холод не доходит до профиля цели (либо Actor_114 —
   не WaterCrate, либо депозит Isa не применяется к воде в продакшен-пути PlayRoom). Числа для
   триажа п.3; исполнитель не правил (зона PlaytestFixTests/каст-пайплайн).

## Прочие наблюдения (для п.3–5, не правки)

- PlayRoomBodyBudgetCap GREEN с новым каноном 350 (внешняя правка LOG-47 проверена прогоном #7).
- InteractPropsHaveMaterials (внешний +Soil фикс 6af051fe) в notRun не входил и здесь НЕ
  перепроверялся — verify тем же точным именем остаётся за п.3/параллельным воркером.
- LaboratoryReactiveTiles: Fail в полном S4-прогоне (порядок ~149), но Success в 133305 —
  порядок-зависимый кандидат, учесть в триаже п.3/4.
- Known-red baseline древесных подтверждён полностью: 6 из 133305 + TreeCutRealChunks здесь = 7/7.
- Итог по Levels относительно baseline: НОВЫХ стабильных красных 2 (Polygon2kmZones,
  WaterFreezeTextureSwap) + 2 кандидата R0 (InteractProps — фикс ожидает verify,
  FragmentsSimulateAndVisible — триаж п.3 не выполнен).

## Остаток (г) после R2

- п.1 ЗАКРЫТ (S4 molten.log:2865 Success + канонический run-20261206-143157 RESULT=0;
  батч-краш = накопленное состояние, стек Water.dll, isolated not reproducible).
- п.2 ЗАКРЫТ (этот отчёт, 9 прогонов, 43/43 notRun, 0 крашей).
- п.3 ОТКРЫТ: триаж InteractPropsHaveMaterials (verify +Soil), FragmentsSimulateAndVisible,
  + новые Polygon2kmZones / WaterFreezeTextureSwap (числа выше), + порядок-зависимый
  LaboratoryReactiveTiles.
- п.4 ОТКРЫТ: Room / TimeStopAtHorizon vs baseline.
- п.5 ОТКРЫТ: финальная сводка S5/C5 + HANDOFF, anchor-правки evidence в доках.
- п.6–7 — решения владельца (приёмка WATER-2-*, гигиена дерева). п.8 — НЕ исполнять (брифовые).
