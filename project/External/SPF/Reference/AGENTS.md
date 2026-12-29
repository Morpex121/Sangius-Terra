# AGENTS.md — Sangius Terra, правила для агентов

Проект: Unreal Engine 5.8, C++, винда. Корень git-репозитория: `C:\Users\Hasee\Desktop\projekt\Game`.
UE-проект: `C:\Users\Hasee\Desktop\projekt\Game\Game`. Модуль кода: `Game\Source\Game`.

Этот файл читается первым в каждой сессии. Он короткий намеренно: всё остальное — в
`HANDOFF-KIMI.md` (текущее состояние) и `Game\docs\CANON.md` (игровой канон, единственный
авторитет по геймплею; раздел 15 — дисциплина сборки).

---

## 1. Железные правила

1. **Не писать файл целиком, если он больше 10 КБ.** Только якорная замена:
   `powershell -File tools\ue\safe_replace.ps1 -Path <файл> -Anchor "<старое>" -Replacement "<новое>"`
2. **Перед каждой сборкой и после каждой правки** — `powershell -File tools\ue\snapshot.ps1`.
   Он коммитит рабочее дерево с меткой времени.
3. **Никаких массовых regex-замен по файлу.** Именно слепая замена `EFailure::` на
   `RuneRoomSparseVoxel::EFailure::` сломала 14 мест и стоила суток.
4. **Не ослаблять assert, чтобы тест позеленел.** Тест, который проходит потому, что
   проверяет меньше, — это ложь про гейт.
5. **Одна сессия — один гейт.** Прошёл: записал evidence, коммит, стоп.

## 2. Сборка

```
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Точное.Имя+Второе.Имя"
```

Коды возврата (последняя строка вывода всегда `RESULT=<код>`):

| Код | Значение | Что делать |
|---|---|---|
| 0 | OK | всё хорошо |
| 1 | BUILD_FAILED | смотреть последний лог в `C:\Temp\ue-runs` |
| 10 | BUSY | кто-то держит мьютекс сборки — закончить сессию, не ретраить |
| 11 | EDITOR_RUNNING | закрыть `UnrealEditor.exe` и `LiveCodingConsole.exe` |
| 12 | TEST_FAILED | читать ошибки теста |
| 13 | NO_TESTS | имена не совпали: wildcard запрещён, только точные имена через `+` |
| 14 | CRASH | critical error в логе теста |
| 15 | TEST_TIMEOUT | процесс остался жив, разобраться вручную |

Собирается `GameEditor`, а не `Game`: тесты грузят `UnrealEditor-Game.dll`.

Логи: `C:\Temp\ue-runs\build-<дата-время>.log`. Смотреть **последний**: UBT
останавливается партиями, старый лог покажет больше ошибок, чем есть. Считать ошибки
по файлам, а не по строкам — одна неверная причина даёт десятки строк.

## 3. Unity-сборка — главная ловушка

`Game\Saved\UnrealBuildTool\BuildConfiguration.xml` жёстко задаёт
`bUseAdaptiveUnityBuild=false`. **Не менять.** Следствия:

- `.cpp` компилируется внутри блоба вместе с чужими файлами;
- анонимный namespace **не** изолирует имена между файлами блоба: два `FindPrimitive()`
  в разных файлах дают `C2084`/`C2374`;
- `using namespace X;` на уровне файла или заголовка протекает в соседние файлы и даёт
  `C2872: неоднозначный символ` в коде, который вы не трогали;
- помощник, который может существовать где-то ещё, получает префикс файла:
  `ThermalFindPrimitive`, `LocomotionGetEim`, `DiskSlotKeys`;
- имена вроде `EResult`, `EFailure`, `FResult` существуют в нескольких namespace —
  квалифицировать при использовании, а не открывать namespace;
- `C2872` в чужом файле — **не ваша ошибка**. Записать и остановиться, а не
  переименовывать чужие символы.

## 4. Владение файлами

Один писатель на файл. Если задача выходит за вашу папку — это `foreign_compile_error`
в evidence, а не разрешение править чужое.

| Зона | Фаза плана |
|---|---|
| `Creature/*` | CR1–CR4 |
| `Runes/RuneCasterComponent.*`, `Magic/CastPresentation*`, `Magic/CastSpeedTests.cpp` | CS2–CS3 |
| `UI/ChainBuilder*` | CS4 |
| `Materials/Thermal*`, `Materials/Reaction*` | FI1–FI3 |
| `Levels/*` | PA1–PA2 |

Примечание: Runes открыт условно (решение владельца 2026-11-21, LOG-40): правки если
логичнее и дешевле для будущего; RuneMatrix.cpp пары/тройки и RuneFieldChaos не трогать;
массовый рефактор запрещён.

## 5. Гейты и evidence

Состояние лежит рядом с кодом: `creature-gates.json`, `cast-speed-gates.json`,
`field-gates.json`, `level-gates.json` и т.д. Поля: `status`, `gates`, `evidence`, `reason`.

Evidence — факт, а не надежда: точное имя теста, путь к логу, путь к отчёту, строка,
которая доказала причину. Пути через прямые слэши. Путь, которого не существует, хуже
пустого поля.

## 6. ANTI-LOOP

Две неудачные попытки одной проверки — стоп. Записать обе попытки в evidence и
закончить сессию. Не пробовать третью вариацию той же идеи.

## 7. Прочее про окружение

- Шелл — `cmd.exe`, команды в одну строку, склейка через `&`. Многострочный PowerShell
  запускать файлом, а не строкой: cmd обрезает на переводе строки.
- Кириллица в выводе ломается кодировкой консоли. Если текст выглядит как `???`, это
  отображение, а не порча файла: проверять `[IO.File]::ReadAllText(path, [Text.Encoding]::UTF8)`.
- `findstr` трактует пробел в шаблоне как ИЛИ. Для точной фразы — `findstr /c:"..."`.
- На этом репозитории git пишет в stderr «LF will be replaced by CRLF». Скрипты это
  учитывают перенаправлением stderr и проверкой `$LASTEXITCODE`.
- `unreal-mcp` — сабмодуль; его изменения в `git status` нормальны и в коммит не идут.
- Test-world: ++GFrameCounter перед World->Tick, иначе FTimerManager не тикает.
- Pawn продакшена: ATestRoomPlayerCharacter (APlayerCharacter — Abstract).
- SpawnActor: transform только к native root; root после спавна → SetActorLocation явно.
- Tests: LoadObject, not FObjectFinder (constructor-only).
- Lab pads run production 1e8+clamp; thermal fracture power-independent; visual asserted on fragment.
- Runtime GC carrier must be low-poly; high-poly Nanite = visual-only; authored low-poly fracture mesh = baked-GC gate (deferred).
- Lab bodies force-active at spawn (PIE==fixture): MarkInteracted is the only unconditional wake (SetSimLodTier(Near) early-returns on default-Near); GameMode Tick sweep covers GC shards; AGameModeBase ships bCanEverTick=false - enable in ctor.
- LAB-STABLE: visual NoCollision fully; carrier collision after Movable; water=MaterialState body (freezable); SPH deferred.
- PIE must respawn fresh bodies (same path as tests); placed editor actors baked-setup not overridable; frozen water=BlockAll.
- LAB-VISIBLE: collision before simulate; fragment fixup; water mass override for freeze.
- PIE-CLAW-DIAG (docs/PIE-CLAW-DIAG-20261130.md): runtime GC-фрагменты проходят все
  флаг-проверки, но в RHI-PIE не рендерятся и не смещаются (loc/extent те же за минуты
  при sim=True, col=QUERY_AND_PHYSICS). Кандидаты: render data не доходит до scene proxy;
  cluster union ClusterGroupIndex (FractureGC.cpp:650-651) держит листья кинематикой;
  crumble rootBroken=1 не освобождает динамические частицы.
- "Invalid Simulate Options" в момент cut — КОСМЕТИКА: retirement снимает коллизию
  с ещё симулирующего тела (FractureGC.cpp:1089). НЕ корень невидимости, не чинить как баг.
- Retirement прячет ВЕСЬ actor источника (RunePhysicsComponent.cpp:1164), включая
  authored-визуал кроны → дерево исчезает мгновенно по дизайну.
- Aim: крона NoCollision, трассу держит только ствол-цилиндр D=0.1H; прицел в листву
  проходит насквозь → пол/небо (RUNECAST-ABORT nohit). Каст по не-телу → effect=0.
- pieces=4 всегда: носитель дерева = engine Cylinder (анти-hang мера против 27445 осколков).
- Огонь и Isa в PIE работают: FIRE-SPREAD доходит до осколков и сжигает (burnout скрывает);
  Isa на воду 434988 J, state=1. Проблема не в полях, а в геометрии/рендере осколков.
- Гейты LAB-* принимали визуал ФЛАГАМИ под -nullrhi (visible=1 = !bHidden) — отсюда green
  при пустом PIE. Визуальный гейт = скриншот с объектом в кадре + transform-delta под RHI.
- Отчёт §2.1 «Runtime GC реализовано» читать как «подтверждено на уровне флагов;
  render/sim в PIE НЕ подтверждены». Сам отчёт не править.
- Решение владельца: cut-путь = SLICE (планарное деление + воксельная крышка + composition
  + kerf-чипы). Runtime GC из cut-пути исключён; GC остаётся для shatter, authored/baked —
  отдельный отложенный гейт.
- Kerf canon: R↑ → s↓ → меньше потеря массы, чипов БОЛЬШЕ и МЕЛЬЧЕ (count растёт,
  масса падает). Формулу k=clamp(round(L/2s),1,8) НЕ «исправлять».
- Симулируемый меш: ComplexAsSimple = статика, Chaos отказывает. Simple convex:
  BodySetup->AggGeom.ConvexElems (VertexData + UpdateElemBox), CTF_UseDefault,
  bUseComplexAsSimpleCollision=false, CreatePhysicsMeshes. Порядок: mesh → convex →
  collision → SimulatePhysics. PMC: публичный AddCollisionConvexMesh = тот же путь
  (UpdateCollision приватный).
- SLICE-кусок выпуклый по построению → hull из Poly.V точно равен геометрии; cap ≤64 вершин.
- RHI-скриншот: CameraActor как view target в game-world + наведение на якорь + HighResShot;
  pawn-камера pitch глючит. Рабочий рецепт визуальной приёмки. В PIE Python-спавна актора
  нет (GameplayStatics 5.8) — консоль `summon CameraActor` + set_view_target_with_blend.
- cp_eff/L_eff массово-взвешенные (w_j=f_jρ_j/ρ_eff); объёмное усреднение неверно.
- kerf κ(R) независим от размера вокселя s; чипы стороны s + пыль в леджер.
- Поле ρ(x)/cp(x) кормит и интегратор массы, и растер крышки — один sampler;
  UE: SetMassOverrideInKg + CenterOfMassOffset + диагональный InertiaTensorScale.
- ЗАКОН ВЫСОТЫ ИЗМЕРЕН: k_imp=0.005000, thr=30, load=k·m·v²=2k·m·g·Δh,
  h_crit=thr/(2k·m·g): 12.2см@2500кг, 93.1см@328кг, 363м@0.842кг (чип не дробится).
- LastRenderTime — evidence рендера; !bHidden — флаг. Локальные bounds рендера и hull
  обязаны совпадать (проверять после любых origin/rebase-фиксов).
- Визуальный гейт ОБЯЗАН сначала доказать наведение камеры (look-at из живой позиции цели).
  Отсутствие в кадре при непроверенной позе — НЕ evidence невидимости. Позу не переиспользовать.
- Интроспекция рендера в PIE: was_recently_rendered(tol) (найден через dir());
  GetLastRenderTime/GetLocalBounds не reflected, время через GameplayStatics не работает.
- Cut-триггер идёт через SliceRouter (опт-ин реестр); GC остаётся для shatter.
- Норма реза N=AimDir (поперёк луча); ориентация клинка — отложенная полировка.
- Структурированное поле интегрируется ТОЧНО вложенными выпуклыми областями (V(u)-разности),
  не квадратурой; Найквист s_int ≤ ScaleCm/2 обязателен для проверочной квадратуры.
- h_crit ∝ 1/m: 60т → 0.5см. Половины стоящего дерева ВСЕГДА дробятся (канон);
  визуальная приёмка реза — лежащее бревно, не стоящий ствол.
- Clip: подмножество НИКОГДА не больше целого (V_A<=V_src, V_B<=V_src, rel 1e-6); нулевая
  сторона — без крышки. Нарушение — Error-лог, не мусор.
- Крышка клипа сортируется вокруг центроида СЕЧЕНИЯ, не вокруг точки реза P: P может лежать
  вне сечения тонкой части → fan самопересекается → крышка инвертирована (ветвь0: V_A<0).
- Grazing (min-сторона <0.1% объёма): часть НЕ режется, уходит целиком доминирующей стороне,
  керф 0. Точка отказа была в вырожденном касании, не в наклонных нормалях вообще.
- Правка своего тест-харнесса не считается неудачей проверки (раскрывать в отчёте, лимит 3).
- Anchors: при Tm/Tb==0 плато ОТСУТСТВУЕТ, не обнуляется; вырожденный сегмент не строить.
- EnthalpyJPerKgAtTemperature инициализируется по CpSolid, не CpLiquid.
- GetStateFromEnthalpy не проваливается в else-Gas; фаза определяется явными сегментами.
- ToProfile: BoilingPoint_K==0 НЕ означает Phase=Gas.
- bNoLiquid → CpSolid во всех путях; cp на фазу — один аксессор.
- Матрица полей: представитель обязан упражнять поле (EM — проводник) + computed-zero.
- Полный охват поля ⇒ объёмный равномерный депозит (ΔT_s=ΔT_c), σ=0, фрактур не возникает;
  поверхностный депозит при полном охвате — дефект.
- Частичный охват ⇒ деление по границе: k=clamp(ceil(r_b²/(2R_f·δ)),1,4), δ=1см, керф=0,
  регионов 2; обязательно при пересечении фазы, иначе при Δq/q>5%.
- Неподелённое тело показывает эффект маской поля (VIS-MASK-1), а не геометрией.
- Крона — разреженная среда FillFraction≈0.03, не сплошной эллипсоид: сплошная завышает
  массу дерева ~5.8× (8178.6→1420.0 кг) и ломает баланс сторон/ветер/h_crit.
- IsWatertight (неориентированные рёбра) НЕ ловит несогласованную намотку; для генерируемых
  частей нужна ориентированная проверка (прямое и обратное ребро ровно по разу) + выпуклость.
- Крышка: угловая сортировка вокруг ЦЕНТРОИДА СЕЧЕНИЯ, не вокруг точки реза P;
  P вне сечения → самопересечение веера → отрицательный объём стороны.
- V_kerf = точный остаток V_src−V_A−V_B; призма A·κ даёт ошибку O(κ²)
  (куб 100/κ=2: 200 см³ = 0.02%). Ударное дробление после приземления — канон,
  ассерты реза мерить при рождении.
- Transform/rescale goes BEFORE AttachBody/SetSimulatePhysics: Chaos discards a post-sim transform.
  Height from bounds (placed scale=1), mesh pivot at the bottom.
- Tree 2794->600 after sim = fall 5.03 m, v=9.94=sqrt(2g*5.03) -> IMPACTFRACTURE hides the actor
  (RunePhysicsComponent:1038). 'Trees invisible' = they fell, not hidden.
- Impact uses contact closing speed, NOT body speed: a body at rest can report 35 m/s.
  Measure both numbers, never confuse them.
- Kerf chips: s >> kerf -> chips are born embedded in the pieces; they must be ejected
  OUTSIDE the cut contour, never left in the kerf.
- Дерево процедурное, модель-агностичное: полу-аниме = параметры генера + материал,
  авторский меш не нужен (иначе система обслужит одну модельку).
- Бюджет вершин 400–900, КАЖДАЯ выпуклая часть ≤64 — иначе AddCollisionConvexMesh
  децимирует в bounds-box и коллизия становится коробкой (проверять по частям).
- Крона = 6 выпуклых кластеров, не один эллипсоид; объём/масса меньше (~100→82 кг),
  A_surf меняется → h_crit и тайминги горения пересчитать, леджер само-согласован.
- Дерево = один процедурный компаунд, PMC root, 13 частей / 484 вершины / max 50,
  hulls == sections == 13; авторского меша нет → T2 закрыт по построению.
- SliceRouter::TrySlice обязан принимать PMC-корень, не только UStaticMeshComponent:
  иначе slice отклоняется, каст падает в GC и крэшится.
- Компаунд регистрируется В FRAME КОРНЯ (world minus root location). Иначе роутер
  прибавляет центроид дважды и рез проходит мимо тела (TREEBUILT bottom=Z0 при origin Z≠0).
- Масса дерева = каталожная ρ (FirstWoodId=Acacia ρ=850) → 1882.965 кг;
  калибровка перекрытий: множитель = (V_target/V_actual)^(1/3), не константа.
- 400–900 — ВЕРШИНЫ модели, НЕ осколки. Осколки зональные, мелочь в VFX.
- Known-red baseline: гейт объявляет ожидаемый набор красных; pass = ноль НОВЫХ.
  Статус pass ставит исполнитель по evidence, приёмка владельца — отдельный акт.
- WATER-2-FIX sleep: в полном пути (гравитация + basin boundary) зерна НЕ доходят до
  REST — измерено max 4303.8 см/с за 120 шагов против MicroSpeedCmS=1 (фикс-точка
  отражения у дна e*g*dt/(1+e)=2.72 см/с, g*dt=16.33). Критерий НЕ менять — дефект
  ядра/фасада, решение владельца (WATER-2-FIX blocked, run-20261204-065430).
- Стык зёрен: Tait gamma=7, B=2000 Pa, P=B*((rho/rho0)^7-1); на краю допуска ±25%
  P скачет до +7537 Pa, реальное отклонение near/far +0.37/+0.33% -> P ~52 Pa,
  непрерывность держится, 25% — только граница ассерта.
- Freeze/thaw ledger: DrainSphOnFreeze (SleepToVolume на зерно) + UndrainSphOnThaw
  (WakeFromVolume из REST volume) — глобальная масса сохранена, T=293.15 K в обоих
  событиях леджера, цикл freeze->thaw ассертит mass/T/phase/buoyancy.

- SPH lattice convention: m = rho0*dx^3, h = 2*dx (dx = r = 2 cm -> m = 0.008 kg, self-rho 0.196*rho0,
  neighbours complete it to ~rho0). Sphere 4/3*pi*r^3 on a lattice = 4.19*rho0 -> Tait P explodes.
  Inconsistent m/r (0.5 kg at r=2 = 12.2*rho0) is flagged by GuardMassRadius (counter + Warning;
  LogTemp Error FAILS an automation test here) - never clamped.
- SPH step is split into CFL substeps N = ceil(dt / min(0.4*h/c(rho), 0.4*h/vmax, 0.125*h^2/nu)),
  coefficient 0.4, c(rho) = c0*(rho/rho0)^3, c0 = sqrt(B*gamma/rho0) = 374 cm/s; dt_sub < 0.4*h/c.
- Basin contact: closing speed < WakeImpactSpeedCmS -> e = 0 (supported grain rests and can sleep);
  real impact keeps e = 0.2. Sleep metrics are read after the boundary resolve.
- FVolume.MassKg is a DOUBLE accumulator since WATER-2-LEDGER (was float, N*ulp/2 bound); assert exact mass on the ledger, volume to the 1e-6 double bound.
- Sleep drains grains into the REST volume (supported contact e->0): particle-only mass/count asserts go stale. Assert global conservation Sum(particles)+(Vol1-Vol0)==Mass0 (double bound 1e-6) and Num()+SleepEntries==N. Proven WATER-2-STAB run-20261204-142934.
- WATER-2-LEDGER ledger: FVolume.MassKg is a DOUBLE accumulator (800000 kg + 512*0.008 kg = +4.096 kg exact, not float-gulped); FLedgerEntry MassKg/VolumeCm3/EnthalpyJ double. No rho/v clamps, guards stay counter+Warning.
- WakeFromVolume spawns LATTICE grains: m = rho0*dx^3, r = dx (spawn-dx = GrainRadiusNearCm); the sphere 4/3*pi*r^3 mass is the Tait landmine (4.19*rho0). Remainder grain shrinks its cell r=cbrt(V). WakeFromVolume calls EnforceCaps; overflow coarsens, mass never lost. Merge/Split radius = cbrt(V_cell), Density = m/V_cell.
- Thaw locality: UndrainSphOnThaw returns the DRAINED patch mass (LastDrainedMassKg), grains = ceil(m_drained/m_cell) capped by ActiveCapGlobal - 3.0 kg at dx=2 cm -> 375 grains, NOT a fixed 256 quota; remainder stays in the volume.
- Latent cycle: freeze (SleepToVolume while Volume.bFrozen) ledger carries +m*LatentFusionJPerKg, thaw (WakeFromVolume) carries -m*, cycle sums to 0 (3.0 kg -> +/-1050048 J). LatentFusionJPerKg=350016 pinned to materials.csv:3031 via the ImportFromRow resolver, asserted by Game.Data.EnvironmentParity. T is carried from the volume/water body through sleep/wake/merge - no hardcoded 293.15.
- Monolith MCP (порт в Game.log; редактор ДОЛЖЕН быть запущен, иначе "Unreal Editor not running"):
  вызов `mcp__monolith__editor_query` с `action` = run_python / run_console_command / start_pie /
  stop_pie / load_level. run_python: mode=execute_file, command=путь к .py-файлу (не инлайн —
  многострочный инлайн режется). Карта: load_level(path="/Game/SangiusTerra/L_MaterialLab",
  dirty_policy="discard") — start_pie берёт ТЕКУЩИЙ уровень редактора, поэтому load_level обязателен
  до start_pie. open <map> через run_console_command НЕ меняет current level (PIE останется на старой).
- PIE-мир в Python: `unreal.EditorLevelLibrary.get_pie_worlds(False)[0]`; мир редактора —
  `get_editor_world()`. Акторы: `list(unreal.ActorIterator(w))`; теги — `a.tags`; компоненты —
  `a.get_components_by_class(unreal.PrimitiveComponent)`; корень — `a.root_component`.
- Трейсы: `unreal.SystemLibrary.sphere_trace_multi(w, start, end, radius,
  unreal.TraceTypeQuery.ECC_VISIBILITY, False, [], unreal.DrawDebugTrace.NONE, False)`;
  результат: `h.to_dict()` со СТРОЧНЫМИ ключами `hit_actor` / `hit_component` / `impact_point`
  (заглавные ключи Actor/ImpactPoint НЕ работают). Enum: в `CollisionChannel` только ECC_*;
  в `TraceTypeQuery` только ECC_VISIBILITY/ECC_CAMERA/TRACE_TYPE_QUERY1-2.
- Pawn: `gs.get_player_controller(w, 0).get_controlled_pawn()`; `pawn.caster`, `pawn.loadout`;
  `loadout.add_slot_to_chain(3)` (Claw=42 в слоте 3); `caster.cast_at_cursor()`.
  `pawn.set_actor_location(loc, False, None)` — ровно 3 аргумента.
- Правило экономии: ОДИН batched .py в `tools/ue/tmp_*.py` за заход, сначала `dir(obj)` одной
  командой — НЕ спамить probe-вызовами по одному атрибуту. tmp_*.py удалять в конце сессии.
- PIE-редактор крашится на `AssetEditorSubsystem.open_editor_for_assets` с "World Memory Leaks"
  если PIE мир ещё жив — сначала stop_pie, потом смена карты. load_level während PIE тоже падает —
  stop_pie → load_level → start_pie.


- WATER-3a pass: VFX counters are presentation-only, zero mass in the ledger; splash pool cap = WorldRules::SimLodFluidParticleBudget (3000), INDEPENDENT of SPH ActiveCapLocal 512 / ActiveCapGlobal 4096.
- Splash request in WakeOnBody = clamp(round(SpeedCmS/WakeBodySpeedCmS),1,32); granted+dropped==request; a shortfall is one LogTemp Warning, never Error.
- CoarsenFines = EnforceCaps merges per coarsen call chain (100->32 grains = 68; particle mass 0.8 kg conserved 1e-5); FreezeEvents/ThawEvents are one per call, not per grain.
- GetVfxStats (cumulative) + ConsumeVfxEvents (delta, resets) is the future Niagara feed; Niagara itself untouched.
- TERRAIN: StTerrain::HeightCm is a pure 3-octave value-noise on an integer hash, sampled in WORLD coords -> seamless across chunk borders; no FMath::Rand, no global state.
- TERRAIN: mesh Z = HeightCm * AmplitudeCm; verts stored local XY with world-sampled Z; vert order iy-outer/ix-inner, 2 tris per cell.
- TERRAIN: HashChunk = FNV-1a over counts + verts + tris + normals bytes in fixed order; baseline Seed=1337 Coord=(0,0) = 14728171355113804687.
- TERRAIN: water contract = descriptors only (FBox2D world bounds + SurfaceZ=SeaLevel); never bake a static water proxy or particle soup into the chunk.
- TERRAIN: ApplyToProcMesh sets bUseComplexAsSimpleCollision=true BEFORE CreateMeshSection(..., bCreateCollision=true); mesh first, then collision.

- CATALOG EXPANDABLE (DATA-COUNT-FREE, 2026-12-07): tests and scripts take catalog size and category set from materials.csv; never pin row count or category count in code. This is law for new tests.
- CAST TESTS via -game only: P1/P1b/P1d/P1f, VoidPrice.Caster_Integration, P5b.FractureScatter run ONLY through tools/ue/_run_tests_game.ps1 (in build_ue.ps1 -Tests they yield NO_REPORT); test zone is x>=22000 (RoomScale 15 wall ends at x=15000).
- GEN-2 world: 1 km - disk R=512 m, chunk 32 m, rings Near<96 / Mid<256 / Far<512, collision on Near only; spec docs/data/world/*.csv + check_world.py; 2 km PolygonGameMode untouched.
- RENDER: GI/Reflection none (cel-стек), HWRT/VSM/Nanite НЕ выключать - CSM-запасной путь вдвое дороже; кадр мерить реальными часами, FApp::GetDeltaTime клампится 125 мс; окна без фокуса троттлятся до 333 мс.

## 8. Что читать дальше (lean-модель)

Операционный слой — маленькие файлы; CANON только для планирования/исследований, не каждый ход.
Подсессии-исполнители читают ТОЛЬКО свою самодостаточную спеку (см. SESSION-ROLES.md).

1. `Game\docs\NEXT.md` — что делать сейчас (<=40 строк, текущий гейт/зона/лимит/предрешено).
   `Game\docs\STATUS.md` — что закрыто (<=40 строк). `Game\docs\HUMAN-QUEUE.md` — решения владельца.
2. `Game\docs\SESSION-ROLES.md` — роли и бюджет контекста (оркестр / исполнитель / исследователь).
3. `Game\docs\CANON.md` — авторитет по дизайну; при планировании/исследовании. §15 обязателен перед правками.
4. `Game\docs\MASTER-PLAN.md` — план + реестр отложенного (§11); при планировании.
   `Game\docs\SIM-LOAD.md` — канон дешёвой симуляции (SIM-LOAD, целевое железо RTX 3060 Laptop).
   `Game\docs\SIM-LOAD-ADDENDUM.md` — статус на диске (разделы A–I); гейт по ОДНОМУ разделу.
5. `Game\docs\archive\` — устаревшее (HANDOFF-KIMI, IMPLEMENTATION-PLAN-CPP, ROADMAP, PROJECT-TRACKER).
   НЕ авторитет, не читать без нужды. Журнал текущей сессии — `SESSION-2026-11-23b.md`.
