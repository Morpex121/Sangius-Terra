SIM-LOAD ADDENDUM — сон всей материи, бюджетный губернатор, VFX-оффлоад, оптимизаторы.
Дополнение к SIM-LOAD канону. Читать AGENTS.md (§1 правила, §2 сборка, §3 unity,
§4 владение, §7 идомы) + SIM-LOAD канон, если есть, + свою узкую спеку.
Источник истины — ДИСК. Чатовые копии STATUS/отчётов отстают; не доверять им без сверки.
Код-фаза: только nullrhi, редактор ЗАКРЫТ, БЕЗ PIE/MCP/скринов. Проект не исследовать.
Этот документ — канон, не мега-карточка. Исполнителю выдавать ОДИН раздел как гейт.
Если поручили весь документ сразу — ошибка скоупа, СТОП и запросить узкий блок.

## A. ЕДИНАЯ ЛЕСТНИЦА СНА — ВСЯ МАТЕРИЯ, НЕ ТОЛЬКО ВОДА
Принцип: потенциал физики есть всегда, дорогая симуляция только по событию.
Покой почти бесплатен; взаимодействие будит ЛОКАЛЬНО; после — сливается обратно.
Отказ от физики запрещён: меняется представление/зерно/область, не законы.

| Сущность | REST (покой, дёшево) | Чем будится | ACTIVE | Засыпание |
|---|---|---|---|---|
| Озеро/толща | аналитическая гидростатика + surface mesh, НОЛЬ частиц | тело/поле/каст/фазовый переход | локальный SPH-патч, cap | E<порога N кадров -> merge в объём |
| Река | кинематический поток (аналитика), не SPH | возмущение телом/полем | SPH-патч в возмущении | то же |
| Лава | полустатичный вязкий лист + emissive + heat-поле | контакт/каст | только контактный фронт | остывание -> Basalt Solid |
| Дерево | компаунд-тело ASLEEP, коллизия ЕСТЬ, термика idle | каст/удар/огонь/ветер>порога | sim + slice/burn | покой N кадров -> sleep, НЕ destroy |
| Трава | ISM/HISM visual-only, ветер = WPO В МАТЕРИАЛЕ | огонь/каст/шаг рядом | ближний патч: bend/trample/burn | обратно в материал/VFX, тел нет |
| Камень/валун | asleep тело; далеко — ISM | удар/каст/поле/ушла опора | sim + fracture | покой -> sleep; мелочь -> merge/cull |
| Terrain-чанк | mesh+collision, MaterialState idle | лава/каст/разрушение рядом | thermal/fracture активны | градиент исчез -> idle |
| Пропы/ящики | asleep | удар/каст | sim | sleep |
| Осколки/debris | рождаются активными | — | sim, TTL, cap | покой -> merge в статику / cull в VFX |
| Существа | Mass LOD (PH6, отложено владельцем) | — | — | — |

Трава на километр: НИКОГДА не тела на стебель. Миллионы инстансов — ISM/HISM,
ветер шейдером, вытаптывание/огонь — локальный патч + VFX. Срезать траву = VFX, не sim-осколки.
Дальний лес: ISM visual-only; физические компаунд-тела только в near-кольце через importance.
Reuse существующего FluidTier / SimLodImportanceWake / URuneActiveBodyBudget / RuneWindSubsystem.
API grep-ом, не выдумывать. MarkInteracted — единственный безусловный wake.

## B. ИНВАРИАНТЫ СНА (нарушение = LOD меняет физику)
1. SLEEP ≠ NoCollision. Спящее тело ОБЯЗАНО держать коллизию для трасс/прицела.
   Сон снимает симуляцию и тики, не запросы. Иначе каст проходит насквозь.
2. WAKE ДО разрешения взаимодействия. MarkInteracted ПЕРЕД полем/кастом/ударом.
   Иначе pre-solve closing speed=0 и impact-gate не считает удар. Порядок: wake -> поле/каст -> солвер.
3. ISLAND WAKE. Будить контактный остров ЦЕЛИКОМ, не одно тело. Иначе проснувшийся сосед
   провалится сквозь спящую опору или получит неверный опорный контакт.
4. WAKE-EQUIVALENCE. Результат после пробуждения == эталон «всегда бодрствовал»:
   та же масса, импульс, рез, burn. Детерминизм-тест при фиксированном LOD-расписании.
   Если LOD меняет исход — дефект, не оптимизация.
5. THERMAL SLEEP. Нет градиента — нет тика термики. PropagateHeat только по активным
   контактным рёбрам и ДО тиков физики. Покой при ambient не жжёт CPU на 4402 материала.
6. FIRE SLEEP. Горит — тикает. Не горит и вне фронта — не тикает. Spread только в активном кольце.
7. WIND. Дальняя трава/кроны — WPO в материале, не sim. Sim-ветер только в активном кольце.
   Ветер ниже порога НЕ будит тело.
8. DEBRIS LIFECYCLE. Cap активных осколков + TTL + покой -> merge/cull.
   Carrier low-poly (27445 осколков -> PIE hang, уже оплачено). Осколок не живёт вечно.
9. СТОИМОСТЬ ПОКОЯ. Спящее тело стоит памяти/коллизии. Убрать и это — только ISM/объём.
   Сон экономит CPU, ISM экономит память/сцену. Считать оба бюджета.
10. НИКАКОГО WAKE-POP. Пробуждение не телепортирует, не меняет массу/объём/фазу,
    не подменяет коллизию. Transform/rescale ДО AttachBody/SetSimulatePhysics.
    Bounds render == collision после wake.

## C. БЮДЖЕТНЫЙ ГУБЕРНАТОР — ПЕРЕГРУЗ УПРОЩАЕТ ОБРАТНО
Третий рычаг: событие будит -> видимость задаёт зерно -> БЮДЖЕТ имеет право снова упростить
некритичное. Не удалить, не выключить физику, а понизить представление.

ТРИГГЕРЫ (любой):
- активных тел > канон 350 (тестовый пин, не произвольный);
- активных SPH-зёрен > local/global cap (гипотезы 512/4096 до замера на 3060);
- frame p95 > 33.3 мс на целевой ноутбучной RTX 3060 6GB;
- job units > cap (урок FullRoom: 35 061 873 membership = спин 3.4 ч);
- VRAM > 6 ГБ / scene-proxy budget.

ПРИОРИТЕТ (что НЕ упрощать первым):
цель каста / удар / опорный остров игрока / фронт фазового перехода / активный депозит поля
> недавно взаимодействовавшее > видимое ближнее > дальнее/низкая importance.

ЛЕСТНИЦА ОБРАТНОГО УПРОЩЕНИЯ:
1. Дальние/низкоприоритетные тела -> ASLEEP. Коллизия и трасса ОСТАЮТСЯ.
2. Мелкие осколки/камни/щепки -> АГРЕГАТ: cluster-proxy/static debris-bed с суммарной
   массой/COM/inertia; при взаимодействии split обратно в релевантный поднабор.
3. Осколки с истёкшим TTL и покоем -> merge в статику/декаль или cull в VFX.
4. Вода/лава -> крупнее зерно (dx↑), merge зёрен, остаток массы в REST-объёме.
   EnforceCaps обязателен; массу НЕ терять.
5. Дальний лес/пропы/камни -> ISM/HISM visual-only + упрощённая коллизия где нужна трасса.
6. Terrain -> LOD-кольцо грубее, коллизия только near.
7. Перегруз остаётся — сузить активный радиус / поднять порог wake / уменьшить job-квант,
   НЕ выключать физику у критических тел. Не сходится — evidence владельцу, не молчаливый чит.

ИНВАРИАНТЫ ГУБЕРНАТОРА:
- Масса/объём/импульс/энергия/термика сохраняются при merge/split/sleep/cull-in-ledger.
- Wake-equivalence, sleep≠NoCollision, island wake, гистерезис/cooldown, никакого wake-pop.
- Детерминизм при ФИКСИРОВАННОМ расписании LOD; governor не меняет исход сценария.
- VFX-cap отдельный; визуал не подменяет тело и не кормит леджер.

## D. МЕЛОЧЬ В VFX — ПРАВИЛА ОФФЛОАДА
ПОРОГ: размер / масса / экранная проекция. Ниже -> VFX-частица или декаль.
НЕ тело, НЕ актор, НЕ коллизия, НЕ тик. Порог — гипотеза до калибровки на 3060
(кандидаты: проекция <4 px, размер <2 см, масса <0.01 кг).

ЛЕДЖЕР vs КАРТИНКА (главное, не перепутать):
- Масса пыли УЧИТЫВАЕТСЯ: m_sum = m_pieces + m_chips + m_dust (канон, замерено).
- VFX-частица, изображающая пыль, массы НЕ несёт и в физику не вмешивается.
- dustFrac ~0.69028/0.69379/0.68651 — ~69% массы керфа в пыли. Крупнейший оффлоад.
- Керф-чипы: k=clamp(round(L/2s),1,8) — КАНОН, не «исправлять».
  R↑ -> s↓ -> чипов БОЛЬШЕ и МЕЛЬЧЕ (count растёт, масса падает).
  Чипы выше порога — тела; ниже — VFX + запись m_dust.

GC-ОСКОЛКИ: carrier low-poly; cap числа; мелкие -> VFX; покой N кадров -> merge/cull.
ВСЕГДА VFX: искры, дым, пар, иней, брызги, пена, срез травы, щепа, листва, угли, окалина.
НИКОГДА не VFX: несущее тело, опора, цель каста, крупный валун, ствол, кусок в контакте.
ДЕКАЛИ вместо постоянной геометрии: копоть, иней, трещины, следы вытаптывания.
POOLING: пулы VFX и обломков, не spawn/destroy на каждое событие.
NIAGARA: GPU-sprites, scalability-группы, cull дальних эмиттеров, spawn rate ∝ importance/distance.
VFX-cap ОТДЕЛЬНЫЙ от sim-cap; оба во frame-гейт.

## E. ПРОЧИЕ ОПТИМИЗАТОРЫ — ЧЕК-ЛИСТ
РЕНДЕР:
- ISM/HISM дальних пропов/деревьев/камней/травы: instancing + per-instance LOD + culling.
- Nanite ТОЛЬКО visual-only; fracture-carrier low-poly convex.
- Cel в материале дешевле полного PBR; M_ST_Master texture-free; triplanar вместо flow-map.
- Вода: REST-поверхность АНАЛИТИЧЕСКАЯ (Gerstner/WPO); SPH-реконструкция ТОЛЬКО
  в активном патче, half-res + upsample. Без SSR/каустики/full-res refraction.
- Текстуры cap 2048 + streaming, VRAM <=6 ГБ. Ветер травы/крон — WPO, не sim.

КОЛЛИЗИЯ:
- ComplexAsSimple ТОЛЬКО статика; симулирующее тело — simple convex.
- <=64 вершины на выпуклую часть, иначе AddCollisionConvexMesh децимирует в bounds-box.
- Коллизия только near-кольцо; спящее тело держит QUERY, не физику.
- Порядок: mesh -> convex -> collision -> SimulatePhysics; transform/rescale ДО sim.

ТИКИ:
- bCanEverTick=false по умолчанию; тикает только активное.
- PropagateHeat только по активным рёбрам, ДО физики. Thermal/fire sleep.
- Дальний активный тир тикает РЕЖЕ. Importance decay 10с — reuse.

СИМУЛЯЦИЯ:
- CFL-субшаги ТОЛЬКО в активном патче. Коэффициент 0.4.
- Job-квант + heartbeat + выход по бюджету. Merge сохраняет COM/inertia.
- Никаких AActor на каплю/мелкий осколок; пулы.

ПРОЦЕСС (тоже экономия, уже оплачено):
- Перед сборкой сверить timestamp DLL vs исходников: 90 «up-to-date» сборок за день — мусор.
- Логи фильтром (имя теста / Error / RESULT), grep ±40, файлы >10КБ не читать целиком.
- Точные имена тестов через +, никогда full-suite (Water.dll краш).
- Детерминизм-хеш вместо полного прогона где достаточно.

## F. ACCEPTANCE — ЧЕМ ДОКАЗЫВАЕТСЯ
Под nullrhi:
- Overload: N тел/осколков/зёрен выше cap -> active<=cap, критические взаимодействия не потеряны,
  масса/энергия леджера сходятся.
- Wake-after-coarsen: каст/удар по упрощённому агрегату даёт тот же рез/дробление/пар,
  что по несжатому эталону.
- Sleep-collision: спящее тело хиттится трассой; каст по спящему будит ДО солвера и даёт эффект.
- Island-wake: опора не проваливается при пробуждении соседа.
- Thermal/fire sleep: ambient-покой не тикает термику; негорящее вне фронта не тикает spread.
- VFX-zero-mass: VFX не меняет леджер; m_dust учтён отдельно.
- Job-cap: membership/публикация ограничена квантом, heartbeat, выход по бюджету.
- Детерминизм при фиксированном LOD-расписании.
Под RHI на 3060 (отдельный батч, редактор открыт, ОДНА короткая PIE-сессия, кадры батчем):
- frame-time «200 тел + активная вода + terrain + VFX» p95 <=33.3 мс, VRAM <=6 ГБ.
- Скриншот + transform-delta, камера look-at из ЖИВОЙ позиции. Флаги — не evidence.

## G. АНТИ-ЧИТ И ЗАПРЕТЫ
Клампы rho/v как стабилизация ЗАПРЕЩЕНЫ. Guards = ассерты + телеметрия;
UE automation валит тест на ЛЮБОМ LogTemp Error -> в продакшене Warning + счётчик.
Не ослаблять assert ради зелени. Не поднимать пороги. Тесты без Step не доказывают физику.
Known-red baseline: pass = ноль НОВЫХ. Статусов только 3: pass/blocked/resolved.
ANTI-LOOP: 2 неудачи одной проверки -> СТОП + evidence. Правка своего харнесса — раскрыть, лимит 3.
Одна сборка на итерацию + одна после доказанного фикса; редактор закрыт (иначе RESULT=11).
Только точные имена через +, wildcard/full-suite ЗАПРЕЩЕНЫ.
Запрещено: GC-core/FractureGC, RuneVoxelBlock.cpp, Presentation.cpp, HeatPad, thr/канон,
математика SliceGeometry/SliceField/FieldResolution, CSV, RuneMatrix/RuneFieldChaos,
RunePhysicsComponent, металлы/камень, другие акторы карты. Engine Water.dll не трогать.
Новых .md не создавать. Self-accept запрещён — приёмка владельца отдельным актом.

## H. ВЫХОД ИСПОЛНИТЕЛЯ (коротко)
diff-summary 4-8; RESULT + pass/fail по точным именам; ключевые числа
(active counts, caps, ledger mass/energy, dust, frame p95 если RHI);
гейт + STATUS-строка; строки AGENTS §7 только доказанные, не дублировать.
Приёмка владельца отдельно. Новых .md не создавать.

## I. СТАТУС НА ДИСКЕ 2026-12-07

Факты репозитория, без планов: что из канона уже реализовано и где это доказано, чего ещё нет.

| # | Блок | Статус на диске | Evidence |
|---|---|---|---|
| A | Лестница сна | Вода — реализована (сон в объём через SleepToVolume); дерево — один процедурный компаунд 13 частей на PMC-корне, отдельного sleep-объёма нет; трава / камни / terrain-чанки — ISM visual-only (NoCollision); лава как полустатичный лист — НЕТ (гейт GEN-3 не заведён, сейчас только покраска Basalt); aggregation осколков — НЕТ | Game.Water.SphSleepFullPath и WATER-2-STAB (512/512 slept) в `Game/Source/Game/Runes/water-gates.json`; Game.Terrain.LakeSleepReturnsMass (GEN-2h, `Game/Source/Game/Terrain/terrain-gates.json`); Game.Terrain.InstancesNoCollision / InstancesIsmCounts (GEN-2j, там же); лава — W3b/TERRA-VIS-2: «lava zone has no molten look (Basalt material)»; TREEBUILT — компаунд 13 частей (`AGENTS.md`) |
| B | Инварианты сна | sleep != NoCollision и wake-equivalence частично доказаны на воде; общего island wake НЕТ | Game.Water.SphWakeOnImpact, SphWakeOnField, SphNoWakeOnSupport, SphNoWakeOnCamera, CouplingWakeOnBody (`Game/Source/Game/Runes/WaterSphCoreTests.cpp`, `WaterCouplingTests.cpp`, WATER-2); island wake — ни гейта, ни теста (FIslandSplitSettings в `Materials/FractureGC.cpp:393` — поле Chaos, не наш инвариант) |
| C | Governor | Только SPH caps 512/4096 и бюджет активных тел 350; общего бюджетного губернатора НЕТ | ActiveCapLocal/ActiveCapGlobal в `Game/Source/Game/Runes/WaterSphCore.h` (+ Game.Water.VfxCapIndependent, WATER-3a); ActiveBodyBudget = 350 в `Game/Source/Game/World/WorldRulesData.h:43`, проверен тестом «body budget» в `WorldRulesTests.cpp:30` |
| D | VFX offload | Счётчики и cap есть (WATER-3a: GetVfxStats / ConsumeVfxEvents, splash pool 3000 = WorldRules::SimLodFluidParticleBudget); Niagara-фид НЕ подключён | WATER-3a pass (`water-gates.json`): «Niagara itself untouched»; W3b: «Niagara splash/ripple visuals are absent (counter feed only)» |
| E | ISM | Чанк-уровень выведен: 9 ISM-слоёв / 2340 инстансов, все NoCollision; гейта PERF-ISM в репозитории нет (grep 0), трава ISM — виновник кадра W3b, PERF-HITCH blocked | Game.Terrain.InstancesIsmCounts / InstancesNoCollision / InstancesBudget (GEN-2j); TERRA-W3B «grass ISM ... is the PIE frame hog»; PERF-HITCH blocked (`terrain-gates.json`) |

Гейт по этому приложению выдавать по ОДНОМУ разделу (A–H) за сессию; раздел I — снимок, не гейт.
