# ФАЗА 1 RESEARCH-ОТЧЁТ: регрессия полигона (2026-11-28)

Исполнитель: Qwen-Coder (основная сессия). Только чтение/анализ, код НЕ правился.
Источники: CANON §5/6/7/11/13/15 + LOG-45/46/47, AGENTS, SESSION-ROLES, NEXT/STATUS/
HUMAN-QUEUE, спеки 2026-11-22/24, MATERIALS-TAXONOMY §21/22/26, журнал SESSION-2026-11-23b,
код (PolygonGameMode/RuneCasterComponent/LandscapeAuthorHelper/MaterialVisualAuthor/
RunePhysicsWorldSubsystem/RunePhysicsComponent/MaterialStatePresentationComponent/FractureGC),
DefaultEngine.ini, Game.log (сессия 2026-11-28 07:43–07:50 UTC = 12:43–12:50 local),
git diff 85ebf563/a0608692/f1ec1d7e/45491d48/50d449db, скрины 2026-11-27.
Редактор на момент исследования НЕ запущен (Monolith "Editor not running") — live-инспект
трансформов L_Landscape/флагов ассетов отложен в фазу 2; выводы ниже опираются на код+лог+скрины.

## РЕГРЕССИЯ: что сломали последние коммиты

| Коммит | Правка | Эффект |
|---|---|---|
| 85ebf563 (27.11 23:04) | Water Height −100000→+100000 (OneMinus-инверсия) | Корректно по знаку; но base-grass всё равно белая без weightmaps |
| a0608692 (27.11 23:29) | Пол видимый MI_GrassPlain01; landscape Z=−20 | Пол перекрыл landscape-низину (низина ушла ПОД видимый пол); ridge торчит белым |
| f1ec1d7e (27.11 23:59) | CarpetGrassMat=MI_GrassPlain01 поверх мешей; spacing 300→600; fire-spread cap 24/20K | Override ground-материала на траву; плотность ковра ÷4 (105698 инстансов) |
| 45491d48 (28.11 12:39) | Трава StyleHex→Advanced_Auto_Material (Nanite); 24 soil-тела; sphere-sweep 60uu | **Nanite-меши + MI без bUsedWithNanite → Default Material (серый/чёрный ковёр)**; sweep не чинит дистанцию |
| 50d449db (28.11 12:43) | soil LoamData→SoilData | Профиль Soil, но тип в RunePhysics остался Stone (рассинхрон) |

## СПИСОК ОШИБОК

### P0-1. Касты не достают пропы: hit=пол, effect=0
- **Симптом:** все касты в логе бьют в Actor_0 (пол), impact Z=0.000, effect=0; объекты зон не кастуются.
- **Root cause:** `TraceDistance = 5000.0f` (50 м) — `Runes/RuneCasterComponent.h:96`.
  Зоны разнесены на 600–750 м (`Levels/PolygonGameMode.cpp:585-597` GetZoneCenter: ±70000/±75000),
  scatter запрещён ближе 80 м к спавну (`PolygonGameMode.cpp:208-212`, `P.Size2D() < 8000`).
  От спавна в радиусе 50 м нет НИЧЕГО кроме пола. Sphere-sweep 60uu
  (`RuneCasterComponent.cpp:316`, коммит 45491d48) чинит точность, но не дистанцию.
- **Evidence:** `Game/Saved/Logs/Game.log:8154,8230,8236,8239,8411` —
  `RUNECAST hit=Actor_0 lead=0 ... effect=0 ... impact=... Z=0.000` (lead=0 = Fehu).
- **Фикс:** поднять TraceDistance для полигона (30000–50000 uu). UPROPERTY EditAnywhere уже
  есть — выставить на кастере в PolygonGameMode (или поднять дефолт; для L_TestRoom 5000 хватит,
  лучше per-GameMode override). Sweep оставить. Verify: PIE, RUNECAST hit=Prop_* по зонам.

### P0-2. Пол/landscape каст-инертны: effect=0 даже при попадании
- **Симптом:** каст Fehu/Isa в землю — VFX есть, эффекта/оплаты/проникновения нет.
- **Root cause:** пол спавнится `PolygonSpawnBox` (`PolygonGameMode.cpp:701`) БЕЗ
  `PolygonWirePhysics` → нет URunePhysicsComponent/UMaterialStateComponent; тег Indestructible
  (`:706`) → `UnivFractCutTarget` отказывает (`RuneCasterComponent.cpp:99`).
  `CastChainAtActorDetailed` не находит физ-компонент → effect=0. Ветки Fehu/Isa
  (`RuneCasterComponent.cpp:380-399`) спавнят Niagara, но НЕ ставят `bWorldEffect` →
  `bCast=false` → нет оплаты/propagation (LOG-43 no-effect gate). Landscape несёт только
  MaterialStateComponent (`PolygonGameMode.cpp:737-748`), без RunePhysics — то же.
- **Фикс (частично решение владельца):** (а) wires MaterialState+RunePhysics Soil на пол
  (Indestructible остаётся — fracture отказ, но heat/ignition проходят); либо (б) считать
  Fehu/Isa world-effect в bWorldEffect (меняет LOG-43 gate — нужно решение владельца).
  Минимум без канон-изменений: (а). Verify: каст Fehu в пол → ignition/тепло в ledger.

### P0-3. Трава рендерится Default Material (серый/чёрный ковёр) — «текстуры пропали»
- **Симптом:** после 45491d48 ковёр травы серый/чёрный вместо зелёного 3D.
- **Root cause:** меши ковра заменены на Nanite Advanced_Auto_Material
  (`PolygonGameMode.cpp:256-260`), а слот 0 переопределён `MI_GrassPlain01`
  (`:270-272`, `:285`, коммит f1ec1d7e) — ground-MI БЕЗ `bUsedWithNanite`.
  Дополнительно `r.Nanite.Foliage=False` (`Config/DefaultEngine.ini`) отключает Nanite-путь foliage.
- **Evidence:** `Game.log:4389-4390` — `Material .../MI_GrassPlain01 missing usage flag Nanite!
  Default Material will be used in game. The material instance will recompile every editor launch
  until resaved.`
- **Фикс:** НЕ переопределять траву ground-материалом (он ещё и world-scale tiling — неверен для
  лезвий). Вернуть embedded-материалы мешей и проставить `bUsedWithNanite=true` их MI
  (asset-side, C++-авторинг/редактор), ЛИБО взять non-Nanite 3D-траву. Verify: лог без
  "missing usage flag Nanite", скрин ковра.

### P0-4. Landscape погребён под полом + белый ridge — «земля без текстур»
- **Симптом:** вместо авторского terrain — зелёный box-пол; вдали белый пласт; текстуры landscape не видны.
- **Root cause:** a0608692 сделал box-пол ВИДИМЫМ (убран `SetHiddenInGame`,
  `PolygonGameMode.cpp:714-718`), верх пола Z=0 (центр −50, высота 100, `:701`);
  sublevel L_Landscape грузится с Z=−20 (`:727`) → низина (height 32768 → Z0 relative)
  оказывается на −20, ПОД видимым полом → не видна. Ridge (+9000 height-units) торчит и
  рендерится БЕЛЫМ: weightmaps не painted (`World/LandscapeAuthorHelper.cpp:79-81` пустой
  ImportLayers; `PaintLandscapeGrass` :195-215 создаёт RT, но реальный import weightmap —
  caller/Python, в polygon-пути НЕ вызывается). STATUS 2026-11-27: «landscape белый».
  Water Height +100000 (85ebf563, `LandscapeAuthorHelper.cpp:113-117`) убирает pond корректно
  по OneMinus-знаку, но base-grass гейтится unpainted слоями → white fallback.
- **Evidence:** скрины `docs/screenshots/2026-11-27/landscape_overview.png` (белый пласт над
  полом), `landscape_ground.png` (белая область у горизонта); код Z-порядка выше.
- **Фикс (решение владельца: какой ground канонический):** либо landscape = видимая земля
  (сначала paint weightmaps фаза C + проверить трансформ актора live, потом снова скрыть box),
  либо box-пол = земля и убрать L_Landscape из полигона (сейчас он даёт только белый blob + cost).
  Промежуточно: не грузить sublevel, пока weightmaps не painted. Verify: скрин ground.

### P1-5. Молчаливый отказ каста при цепи 4–5 рун на R10
- **Симптом:** Q ничего не делает после набора 4+ рун; в логе warning.
- **Root cause:** `ChainBufferSize = 5` (`Runes/RuneLoadoutComponent.h:101`) буферизует до 5;
  на R<100 ImpulseMaxChain=3 (CANON §7) → `ResolveSpeed=None` → return false с одним логом
  (`RuneCasterComponent.cpp:278-285`). Авто-fallback пустой цепи (:246) клампится
  GetMaxChainLength()=3 — корректен; отказ только на явном наборе 4–5.
- **Evidence:** `Game.log` 07.50.38–41 — `RuneCaster: chain 4 exceeds limits (impulse 3 cast 0 ritual 0)` ×5.
- **Фикс:** UX-фидбек (HUD-toast «цепь длиннее импульса (3)») и/или клампить socket-набор
  видимым лимитом. Баланс CANON §7 НЕ менять. Verify: PIE, toast виден, каст 3 рун проходит.

### P1-6. Soil-тела: рассинхрон Stone/Soil + недостижимость
- **Симптом:** «земля не реагирует» — soil-кубы редко попадают под каст/колодец.
- **Root cause:** `PolygonGameMode.cpp:761-762` — SoilData-профиль, но `EMaterialType::Stone`
  → RunePhysics Profile=Stone (`RunePhysicsComponent.cpp:61` FromMaterial в BeginPlay),
  MaterialState Profile=Soil: fracture-порог/affinity от Stone, тепло/фаза от Soil.
  24 тела на ±90000 uu → средний шаг ~370 м, почти все вне 50 м трейса (P0-1).
  Масса 200 кг на 5.4 м³ = 37 кг/м³ (пенопласт); Chaos-масса берётся из BodySetup, не MassKg.
- **Фикс:** тип `EMaterialType::Soil`; сгустить soil у спавна/зон (тестируемость); массу
  derive density×volume. Verify: каст по soil → fracture/heat по Soil-данным.

### P1-7. Гравитация земли: нечего тянуть
- **Симптом:** gravity well не рвёт землю.
- **Root cause:** до 45491d48 simulating ground-тел не было вовсе (пол Indestructible static,
  landscape static). Колодец спавнится в Hit.ImpactPoint (`RuneCasterComponent.cpp:362-378`) —
  у пола возле игрока, soil далеко (P1-6). Сами well/pull исправны (STATUS 2026-11-24 gravity green).
- **Фикс:** следует из P0-1+P1-6 (достижимые simulating soil). Verify: Gebo у soil → pull/tear.

### P2-8. FPS: broadphase деградирует в O(N²) — 25–68 мс каждые 0.1 с
- **Симптом:** ~10 FPS в playtest; лог забит broadphase 25–68 мс.
- **Root cause:** `RefreshContacts` (`Runes/RunePhysicsWorldSubsystem.cpp:96-160`) включает ВСЕ
  2390 зарегистрированных тел (в основном static-пропы). `CellSize = 2×MaxReach`, MaxReach
  задаётся 400-м river-боксом (radius ~20000 uu, `PolygonGameMode.cpp:943`) → ячейки ~400 м →
  1200 деревьев леса в 1–2 ячейках → ~1.4M проверок пар. Замер 25–68 мс × 10 Гц
  (`BroadphasePeriodSeconds=0.1`, `RunePhysicsTypes.h:180`) — один этот проход съедает бюджет
  33.3 мс (LOG-47). `MaxCachedPairs=1000` (`RunePhysicsTypes.h:182`) vs 14395 кандидатов →
  93% пар дропается за refresh, rotation+1 → контактный теплообмен/EM голодает
  (droppedTotal=48M и растёт на 13395/refresh).
- **Evidence:** `Game.log:8401+` — `RUNEPHYS: broadphase alive=2390 candidates=14395 pairs=1000
  droppedTotal=47... rotation=... (25–68 ms)` каждый ~0.1 с.
- **Фикс:** фильтровать entries до физ/термически активных (simulating || tier NEAR/MEDIUM ||
  T≠ambient || charged || burning); clamp CellSize; поднять/приоритизировать pair-cap.
  Семантику обмена для включённых пар НЕ менять (регрессия composition/sim-LOD). Verify:
  frame time p50/p95, broadphase <1–2 мс, регрессия 10/10.

### P2-9. FPS: Chaos debug draw включён в production
- **Root cause:** `Config/DefaultEngine.ini [SystemSettings]`
  `p.Chaos.Solver.DebugDrawCollisions=1 / DebugDrawIslands=1 / DebugDrawSleepState=1` —
  прибор 2026-11-20, остался. Рисует debug-геометрию 2390 тел каждый кадр.
- **Фикс:** убрать/выставить 0 (debug-only). Verify: FPS + чистый кадр.

### P2-10. FPS: тяжёлый рендер на RTX3060 Laptop 6ГБ
- **Root cause:** Lumen GI + HWRT (`r.DynamicGlobalIlluminationMethod=1`,
  `r.Lumen.HardwareRayTracing=True`, `r.RayTracing=True`), VSM (`r.Shadow.Virtual.Enable=1`),
  `r.DefaultFeature.AutoExposure=False`, 105k HISM + 2356 пропов. Цель LOG-47 = 30 FPS.
- **Фикс (решение владельца):** scalability-pass (Lumen software/screen-trace, HWRT off,
  screen percentage) ПОСЛЕ P2-8/9 — иначе замерять нечего. Verify: frame time в PIE/Standalone.

### P2-11. Плотность ковра ÷4 против спеки владельца
- **Root cause:** f1ec1d7e spacing 300→600 (`PolygonGameMode.cpp:1268-1271`) → 105698 инстансов
  (`Game.log:4349`); владелец требовал 2–3 м / сотни тысяч (NEXT фича 16). Комментарий :232
  всё ещё врёт «~300 uu (3 m)».
- **Фикс:** вернуть 300 (или 250) ПОСЛЕ фикса broadphase; cull 150–300 м оставить. Verify: скрин + FPS.

### P2-12. Лава-шпили читаются как «чёрные объекты без материалов»
- **Root cause:** `HeatProp(..., false)` → 700 K < порога накала 800 K
  (`PolygonGameMode.cpp:1085` комментарий «dark rock, not glowing bones»;
  `MaterialStatePresentationComponent.cpp:64` MatPresBlackbody 800→1800K) → тёмный камень.
  Задумано, но владелец видит чёрные столбы (скрин overview).
- **Фикс (решение владельца):** поднять T шпилей до ~900–1000 K (лёгкое свечение) либо назначить
  видимый basalt-MI. Визуал only.

### P2-13. Fire-spread cap + голодание пар ослабляют цепное зажигание
- **Root cause:** f1ec1d7e `MaxSpreadSourcesPerTick=24`, `FireSpreadHeatK 60→20`
  (`Materials/MaterialContactReactions.cpp:100-107`) — оправдано против O(N²), но вместе с
  P2-8 (пары голодают) контактное зажигание слабое.
- **Фикс:** ретюн ПОСЛЕ P2-8; регрессия FireSpreads/ThermalSpread green не ослаблять.

### INFO-14. Python Toolset errors — шум, не влияет
- `Game.log:4403+` StateTreeToolset/AIModuleToolset `unreal.ToolsetDefinition` — init engine
  editor-плагинов. На рендер/касты НЕ влияет. Действие: не требуется (cook-чистка плагинов —
  уже в HUMAN-QUEUE).

### INFO-15. bAllowCPUAccess гейт — не блокер editor-плейтеста
- `Materials/FractureGC.cpp:864-865` `#if !WITH_EDITOR bCPU &&= bAllowCPUAccess` — в editor-сборке
  пропущен, cut работает. Для cooked нужен per-asset bAllowCPUAccess (долг HUMAN-QUEUE GC
  authoring). В фазе 2 не трогать, если не shipping.

## ПЛАН ФИКСОВ ПООЧЕРЁДНО (фаза 2, после ревью)

Один фикс → snapshot → build_ue.ps1 (RESULT=0) → регрессия (fracture production / field
composition / sim-LOD / wind / fluid 10/10, точные имена) → PRODUCTION verify (Game.log/PIE
скрин) → следующий. ANTI-LOOP 2 неудачи → стоп. safe_replace >10КБ, unity-префиксы.

1. **P2-9** Chaos debug draw off (config, 1 строка) — дешёвый FPS-headroom для замеров далее.
2. **P0-1** TraceDistance полигона → касты достают пропы (ядро gameplay).
3. **P0-3** трава: embedded-материал + bUsedWithNanite (или non-Nanite 3D) — конец Default Material.
4. **P2-8** broadphase-фильтр активных тел + CellSize clamp + pair-cap — FPS и контактный обмен.
5. **P0-4** ground-решение владельца → landscape weightmaps ИЛИ убрать sublevel; скрин.
6. **P0-2** каст-реакция пола (вариант (а) wires; вариант (б) — решение владельца LOG-43).
7. **P1-6** soil Soil-тип + размещение + масса → гравитация земли (P1-7) проверяется тут же.
8. **P1-5** UX-фидбек отказа цепи.
9. **P2-11** плотность ковра 300 → скрин + FPS.
10. **P2-10 / P2-12 / P2-13** рендер-scalability и визуал-тюнинг — решения владельца, после замеров.

Решения владельца ДО шагов 5/6/10: какой ground канонический; трогать ли LOG-43 no-effect gate
для Fehu/Isa по земле; scalability-профиль рендера; вид лава-шпилей.

## НЕ ТРОГАТЬ (закрыто, evidence есть)
RuneMatrix пары/тройки, RuneFieldChaos; fracture GC backend (D6/H1/H2 green); резонанс LOG-43;
энергоучёт каста (AddHeatEnergy+ledger, RunePhysicsComponent.cpp:190-197 — уже исправлен 27.11);
Water Height знак (+100000 корректен по OneMinus).