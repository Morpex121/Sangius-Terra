# Gate A — CURRENT_WATER_AUDIT (RU)

Статус всего раздела: `SOURCE_VERIFIED` (исходники прочитаны), `CPU_EXPERIMENT_VERIFIED`
(эксперименты D0–D12 в `raw/results_raw.json`), `UE_NOT_RUN` (свежих UE-прогонов нет;
исторические evidence указаны отдельно), `PRODUCTION_NOT_INTEGRATED` (runtime не менялся).

Baseline: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Все пути ниже
относительно `Game/Source/Game/`.

## 1. Карта реализации

| Слой | Файл | Ключевые символы |
|---|---|---|
| SPH-ядро (данные) | `Runes/WaterSphCore.h` | `WaterSph::FParticle` (29–44), `FVolume` (49–60), `FLedgerEntry` (64–75), `FCoreParams` (77–115), `FCore` (170–315) |
| SPH-ядро (математика) | `Runes/WaterSphCore.cpp` | `Poly6W` (16–22), `Poly6GradW` (24–31), `ResolveCells` (119–160), `AddParticle` (162–179), `GuardMassRadius` (187–205), `CflSubstepCount` (211–233), `AddLatticeGrain` (235–243), `PressureOf` (245–250), `ComputeDensityPressure` (252–280), `StepForces` (282–384), `MergePair` (386–434), `SplitGrain` (436–484), `WakeFromVolume` (487–549), `StepSleep` (615–696), `Step` (698–731) |
| Соседи | `Runes/WaterSphNeighbors.h` | `FNeighborGrid` (7–128): `Build` (27–54), `Row` (99–127) |
| Коарсенинг/капы | `Runes/WaterSphCoarsen.cpp` | `SearchMatches` (6), `SaveSearch` (27), `CoarsenOnce` (45), `EnforceCaps` (54), `CoarsenTo` (63) |
| Лёд | `Runes/WaterIceMotion.cpp` | `AuditPhaseCell` (5–18), `FreezeMovingPatch` (20–46), `ThawMovingPatch` (48–71), `StepIce` (73–89) |
| Фасад/мир | `Runes/RuneShallowWaterSubsystem.h/.cpp` | `URuneShallowWaterSubsystem` (h:57–262): `WakeOnBody` (cpp:194), `WakeOnFieldDeposit` (254), `DrainSphOnFreeze` (272–326), `UndrainSphOnThaw` (328–361), `CatalogWaterDensityKgM3` (186); `URuneShallowWaterSimSubsystem : UShallowWaterSubsystem` (h:269–280, cpp:511–550) |
| Профиль воды | `Materials/MaterialProfile.h` | `MakeWaterProfile` (173–194) |
| Производственное тикание | `Runes/RunePhysicsWorldSubsystem.cpp` | `WaterCore.StepIce(DeltaSeconds)` (387) — единственный production-вызов SPH-ядра |
| Материальный бюджет | `World/SimLoadGovernor.cpp` | `Core.EnforceCaps()` (296) |
| Озёра/террейн | `Terrain/StTerrainLakePatch.*`, `StTerrainLakeVolume.*`, `StTerrainWaterBridge.*`, `StTerrainLakeContact.cpp`, `StTerrainLakeThermal.cpp` | `AStTerrainLakeVolume::StTerrainLakeConfigure` (32), `SyncLakePhase` (177), `Tick` (231), `ExchangeLakeHeat` (9), `ApplyLocalThermalRune` (154) |
| Визуал/сплэш | `Runes/RuneWaterSplashPresenter.*` | presentation-only, ноль массы в леджере (WATER-3a) |
| Тесты | `Runes/Water*Tests.cpp` | 17 файлов `Water*`; `Runes/water-gates.json` |
| Документы-предшественники | `docs/SPH-PRESSURE-SI-1.md/.csv`, `docs/SPH-NEIGHBOR-2.md`, `docs/SPH-PRESSURE-FORM-1.md`, `docs/AM-SPH-INTEGRATION-PREFLIGHT-1/` | историческое evidence |

Производственный stepping SPH: `FCore::Step` в production-коде **не вызывается**
(grep по `Sph.Step|SphCore().Step` — 0 совпадений в `Source/Game` вне тестов; NEXT.md:
«production SPH stepping выключен»). Это подтверждает: SPH сейчас — диагностический/
лабораторный слой, а не рабочая вода TerraLab.

Закрытые/внешние компоненты:
- `UShallowWaterSubsystem` / `URuneShallowWaterSimSubsystem` — движковый плагин (shallow-water
  GPU/Niagara); его внутренний код и алгоритм в этом репозитории отсутствуют → `UNKNOWN`,
  по визуальному поведению не додумываем.
- `UNiagaraFluids` / splash presenter — presentation; `GPU_NOT_MEASURED`.

## 2. Путь воды по этапам

| Этап | Что реализовано | Статус |
|---|---|---|
| Создание воды | `WakeOnBody`/`WakeOnFieldDeposit` → `Notify*` → `WakeNear`; `WakeFromVolume` спавнит решётчатые зёрна `m=rho0·dx³`; REST-объём `FVolume` | SOURCE_VERIFIED; `Step` не подключён к production |
| Материальное состояние | `FVolume.DensityKgM3/TemperatureK/bFrozen/bWellMixed`; `FParticle.TemperatureK` | SOURCE_VERIFIED; нет проводимости/конвекции |
| Частицы/поля | `FParticle` — AoS, float Pos/Vel/ρ/P, double T; поля сил — в `StepForces` | SOURCE_VERIFIED; GPU-буферов нет |
| Соседи | `FNeighborGrid`: TMap-ячейки размером `W=max(2r)`, 27-соседний обход, `Next`-цепочки; fallback на полный перебор | SOURCE_VERIFIED; D9: корректность 6/6 наборов |
| Плотность | Poly6 с поддержкой `2·r_j` для каждого вклада; self-член `m_i W(0,2r_i)`; `ρ = ΣmW·1e6` | SOURCE_VERIFIED; D0: центр решётки 1009.775 (+0.98%), поверхность 520.2 |
| Давление | Tait `B((ρ/ρ0)^γ − 1)`, B=2000 Па, γ=7; без клампа снизу | SOURCE_VERIFIED; D0: P_center=+140.9 Па, P_surface=−1979.4 Па |
| Силы | Парная сила `(P_i+P_j)/(ρ_iρ_j)·∇W(max h)·100^5`, один раз на пару; вязкость `μ·10·W·(v_j−v_i)`; гравитация константой | SOURCE_VERIFIED; D0: сила пары совпадает с SI до 1.5e-16; D3: дефект мощности 2.0008 Вт против 0 у consistent |
| Интегрирование | Полу-неявный Эйлер, `dt_sub = dt/N`, `N` из `CflSubstepCount` (HMax, начальные ρmax/vmax) | SOURCE_VERIFIED; D1: 6–15 подшагов, неустановившиеся vmax 63–128 см/с |
| Столкновения | Только AABB-clamp `ResolveCells` (restitution 0.2 при |v_n|≥100 см/с, иначе 0); реакции на тела нет | SOURCE_VERIFIED; D4: наклон/движ. препятствие/тонкая стенка не поддерживаются |
| Тепло | Только перенос T в леджере/слиянии; `StepIce` — гравитация+стенка; `MakeWaterProfile` — константы | SOURCE_VERIFIED; D8: расхождения с CSV |
| Адаптация | `MergePair`, `SplitGrain`, `CoarsenTo/EnforceCaps`, `WakeFromVolume`; `ActiveCapGlobal=4096`, `ActiveCapLocal=512` | SOURCE_VERIFIED; D7: скачки ρ/P/Uc |
| Визуализация | `RuneWaterSplashPresenter` (presentation), Niagara shallow-water; реконструкции свободной поверхности из SPH нет | SOURCE_VERIFIED; D10: изоповерхность Poly6 даёт 17.3% ошибки объёма |
| Сохранение | `HashState()` (FNV-1a) для детерминизма; WMS-провайдера воды нет (preflight Gate D) | SOURCE_VERIFIED; персистентности SPH-состояния нет |

## 3. Дефекты (RC-xx)

Формат: id, приоритет, статус доказательности, путь/символ, механизм, последствие,
исправление.

### RC-01 [CRITICAL][PROVEN: SOURCE + CPU + UE-history] Дефицит соседей на свободной поверхности → отрицательное давление/растягивающая неустойчивость
- Путь: `WaterSphCore.cpp:252–280` (`ComputeDensityPressure`), `245–250` (`PressureOf`),
  `119–160` (`ResolveCells`); нет ghost/boundary-частиц.
- Механизм: у поверхностного зерна ρ≈0.52ρ0 (D0; у разрежённого — 0.196ρ0 self-only),
  Tait даёт P=2000·((0.52)^7−1)=−1979 Па (минимум −B=−2000 Па). Сумма парных сил
  направлена внутрь, сжимая поверхность; давление не ограничено снизу.
- Последствие: самопроизвольное движение/схлопывание, «кипящий» REST; D1: vmax 63–128 см/с
  при пороге `MicroSpeedCmS=1`, core ρ колеблется 1012–1152, P_max до 7564 Па; D10:
  P_min=−1997 Па; исторический UE: свободный блок приобрёл 0.23126 Дж, REST 477/512
  активны, vmax 245.4 см/с (`tests/SphLedgerThawLatticeStep`, `SphSleepFullPath` —
  known-red из `docs/NEXT.md`); SPH-PRESSURE-SI-1 §«CFL и REST».
- Исправление: boundary particles/ghost layer или boundary integral (Akinci2012 /
  Koschier2017 / DFSPH boundary), плюс ограничение отрицательного давления или
  EOS с tensile-free policy; проверить на D1/D10 после пере-базиса.

### RC-02 [HIGH][PROVEN: SOURCE + CPU + UE-history] Несогласованная парная форма давления
- Путь: `WaterSphCore.cpp:300–339` (`StepForces`), `323`: `(P_i+P_j)/(ρ_iρ_j)`.
- Механизм: при вариационно согласованной баротропной модели работа давления должна
  равняться `−Σ m P/ρ² dρ/dt`; для неодинаковых ρ и h=max(h_i,h_j) форма
  `(P_i+P_j)/(ρ_iρ_j)` не совпадает с `P_i/ρ_i²+P_j/ρ_j²` и с индивидуальными
  поддержками; мощность не сокращается.
- Последствие: D3 при одинаковом состоянии: current — дефект мощности 2.0008 Вт и
  ΔE/E0=+23.8% (dt=1 мс, 60 шагов) / +4.98% (dt=0.0625 мс); consistent — дефект 0.0000 Вт,
  ΔE/E0=+4.77% / −0.38%; исторический UE: дефект 35.417/7.994 Вт, +4.56% на мелкой сетке
  (SPH-PRESSURE-SI-1). Нарушение согласованности сохраняется при любом dt.
- Исправление: перейти на `(P_i/ρ_i² + P_j/ρ_j²)·∇W(h_ij)` с индивидуальными `h` или
  верифицировать C1 force (SPF) и пере-базировать тесты; это решение модели, не локальный баг.

### RC-03 [HIGH][PROVEN: SOURCE + analytic CPU] Жёсткость EOS не соответствует масштабу водоёмов
- Путь: `WaterSphCore.h:81–82` (`StiffnessPa=2000`, `PolyGamma=7`), производная
  `c0=sqrt(Bγ/ρ0)` в `WaterSphCore.cpp:225`.
- Механизм: c0=3.74 м/с против физических ~1480 м/с; при B=2000 Па теоретическая
  Tait-ошибка плотности: 5.87% на 0.1 м, 28.88% на 1 м, 58.85% на 5 м, 74.89% на 10 м.
  Для 1 км мира GEN-2 / глубоких озёр это неприемлемо; CFL с физическим c0 требует
  ~1542 подшага на кадр dt=1/60 (расчёт в D1).
- Последствие: либо огромная сжимаемость и ложная плотность/плавучесть на глубине, либо
  неприемлемая стоимость CFL; B=20000 (D1) даёт theory error 0.95%, но 15 подшагов и
  всё ещё vmax 115 см/с (RC-01 не лечится жёсткостью).
- Исправление: incompressible/velocity-based solver (DFSPH/PBF/PCISPH) для «воды игрока»,
  либо EOS с c0 по глубине/скорости (weakly compressible, c0≥10·vmax) и отдельный
  гидростатический фон для глубоких водоёмов (REST-объём); замер после выбора модели.

### RC-04 [HIGH][PROVEN: SOURCE + CPU + UE-history] CFL не гарантирует устойчивость
- Путь: `WaterSphCore.cpp:211–233` (`CflSubstepCount`), `698–731` (`Step`).
- Механизм: `HMax` (а не `h_min`), `RhoMax`/`VMax` берутся один раз до цикла подшагов;
  внутри подшагов плотность и скорость меняются, `c(ρ)=c0(ρ/ρ0)^3` оценивается по
  старому максимуму; ускорение не учитывается; `dt_sub` пересчитывается только на кадр.
  Для `dt≤0` возвращается 1 (D12: отрицательный dt молча интегрирует назад).
- Последствие: исторический UE: отношение фактического `dt_sub` к акустическому пределу
  до 2.93 (E-world) и 6.207 (колонна), к ускорительному до 2.065; за шаг ρ до 1311 кг/м³.
  D1: при dt=1/60 6 подшагов, т.е. `dt_sub=2.78 мс`, при этом c0=374 см/с и h=4 см →
  акустический предел 0.4·4/374=4.28 мс (по HMax), но для h_min и повышенной ρ предел
  меньше; неустойчивость D1 наблюдается при 6–7 подшагах.
- Исправление: локальный CFL по `h_min`, текущим `c(ρ)`, `vmax`, `a_max`, `ν` на каждом
  подшаге (или адаптивный dt внутри шага), плюс отказ от интегрирования при `dt≤0`;
  стоимость учитывать отдельно (D11/UE cost).

### RC-05 [HIGH][PROVEN: SOURCE + CPU + UE-history] Merge/Split/Coarsen ломают решётку и EOS-энергию
- Путь: `WaterSphCore.cpp:386–484` (`MergePair`, `SplitGrain`), `WaterSphCoarsen.cpp:45–63`,
  `WaterSphCore.cpp:487–549` (`WakeFromVolume`).
- Механизм: слитое зерно получает `R=(M/ρ0)^{1/3}=2.52 см` (для двух r=2), поддержка
  `h=5.04` и массу 2m; в окружении r=2 плотность после прохода 502.2 кг/м³ (−50%),
  P=−1983.9 Па. Split: дочерние r=1.587, плотности 857.6 и 334.9; позиции ±0.5r
  не восстанавливают исходную решётку. Блочное укрупнение 64→32: mean ρ=729.9 (−27%),
  Uc 0.2817→0.3172 Дж (+12.6%).
- Последствие: каждый merge/split/coarsen вносит неоплаченный скачок Uc и давления
  (D7: +0.009008 Дж merge, +0.002527 Дж split; UE: 2.2536→2.2750→2.3431 Дж). На стыке
  разрешений ложные силы; это и есть mixed-resolution дефект из preflight `SPH-B1/B5`.
- Исправление: не менять поддержку скачком — хранить per-grain h-поле и перестраивать
  плотность/давление с учётом соседей своего уровня, либо multi-resolution coupling
  (SPH↔coarse SPH/FLIP/heightfield) с явным обменом импульсом/энергией; калибровать
  r по решётке (схема Bender 2019 / coarse-graining) и оплачивать ΔUc в леджере.

### RC-06 [HIGH][PROVEN: SOURCE + CPU] Примитивная граница: только AABB-clamp
- Путь: `WaterSphCore.cpp:108–160` (`SetBoundary`, `ResolveBoundary`, `ResolveCells`).
- Механизм: позиция зажимается в `[min+r, max−r]`, нормальная скорость либо 0, либо
  `−e·v_n` при `v_n≥100 см/с`. Нет ghost/boundary частиц, нет наклонных/кривых/тонких/
  движущихся границ, нет реакции на препятствие, импульс стенке не пишется в леджер.
- Последствие: D4: (a) 64 зерна 300 шагов — выходов 0, но импульс изменён с [17.86,−9.64,−6.58]
  до [−0.22,−12.53,0] без записи в леджер; (b) тонкая стенка 3 см при r=2: оба clamp
  срабатывают, позиция телепортируется в x=1 (противоположная стенка), v=0; (c) поворот
  g на 30° на AABB уводит колонну в боковую стенку (дрейф −51.9 см) вместо наклонной
  свободной поверхности; (d) moving obstacle API отсутствует.
- Исправление: boundary particles (Akinci2012/DualSPHysics dynamic boundaries) или
  signed-distance boundary integral (Koschier2017), поддержка произвольных мешей и
  движущихся тел, запись wall impulse в леджер.

### RC-07 [HIGH][PROVEN: SOURCE] Нет двусторонней связи SPH ↔ твёрдые тела/Chaos/SMS
- Путь: `WaterSphCore.h` — в `FCore` нет rigid body/obstacle API; `RuneBuoyancyComponent.*`
  читает MaterialState/Chaos (выталкивание по FBodyInstance mass), не SPH;
  `RunePhysicsWorldSubsystem.cpp:387` вызывает только `StepIce`.
- Механизм: гидродинамическая сила на тело не вычисляется; тело не вытесняет воду
  (нет объёмной границы); импульс между водой и Chaos не передаётся; D5: давление у дна
  колонны 4×4×12 1962.3 Па против аналитических 2158.2 Па (ratio 0.909), но это
  неприменимо: нет поверхности тела для интегрирования, Archimedes NOT_REACHABLE.
- Последствие: плавучесть/сопротивление/вытеснение — вне SPH; «вода — часть общей физики»
  не выполнена на уровне ядра.
- Исправление: boundary-coupled body sampling (particle-based body/SDF) с двусторонним
  импульсом и записью в леджер; либо оставить Chaos-контакты и считать гидродинамику
  на GPU-решателе с body boundary (см. SOLVER_COMPARISON/INTEGRATION_HANDOFF).

### RC-08 [HIGH][PROVEN: SOURCE + CSV + CPU] Тепло/фазовые переходы не в SPH; дрейф констант профиля
- Путь: `Materials/MaterialProfile.h:173–194` (`MakeWaterProfile`), `docs/data/materials.csv:3400`
  (Water), `Runes/WaterSphCore.h:111–114` (`LatentFusionJPerKg=350016`),
  `Runes/WaterIceMotion.cpp:73–89` (`StepIce`).
- Механизм: в `MakeWaterProfile` жёстко: MeltingPoint 273.15 (CSV 273), Boiling 373.15
  (CSV 373), cp_solid 2090 (CSV 2217), latent_fusion 334000 (CSV/пин 350016),
  latent_vaporization 2260000 (CSV 2350080), cp_gas 2020 (CSV 2067). `StepSleep` берёт
  `MakeWaterProfile` только для проверки Liquid-окна, а латент в леджере — по пину
  350016. `StepIce` — независимые твёрдые посылки (только g + стенка), без теплопроводности,
  плавления/испарения/конденсации; конвекции/диффузии тепла между зёрнами нет.
- Последствие: D8: расхождение скрытой теплоты плавления 16016 Дж/кг, испарения 90080 Дж/кг,
  cp_solid 127 Дж/(кг·К); при фазовом переходе через `MakeWaterProfile` и через пин
  получаются разные энергии; калориметрия на границе фаз не сходится. Цикл freeze→thaw
  по пин-константе даёт 0 (by construction), но это не проверяет физику.
- Исправление: единый authority свойств (CSV через `ImportFromRow`/`EnvNorm`, без
  дублирующих литералов), eos/enthalpy-ledger по `GetStateFromEnthalpy`, проводимость
  (SPH heat transfer или сеточный/частичный diffusion), плавление/испарение как SPF-процессы
  над AM-полями; см. `ADAPTIVE_WATER_CONTRACT.md`.

### RC-09 [MEDIUM][PROVEN: SOURCE + CPU] Производительность/структуры данных CPU-only
- Путь: `WaterSphNeighbors.h:27–128`, `WaterSphCore.cpp:252–366`.
- Механизм: AoS `FParticle`, TMap-хэш-ячейки с `FIntVector` ключами, `Next`-цепочки,
  размер ячейки `W=max(2r)` (для смешанных радиусов 2/8 см — ячейка 16 см, лишние
  кандидаты), 27 ячеек; сортировки/compaction/SoA/GPU-резидентного состояния нет;
  fallback на `Sequential()` (O(N²)) при NaN или |x|≥W·16777216 (D12).
- Последствие: D9 корректность 6/6 (пары совпадают с oracle, дублей 0); extreme coords
  уходят в O(N²). Исторический UE cost (`Game.Water.PressureSI.TickCost`): 512 зёрен,
  1 тик/5 подшагов median 31.608 мс / max 38.192; 4 тика/27 подшагов median 148.144 мс;
  718740 попаданий. D11 (Python CPU, не бюджет): step 6.4 мс@125 → 93.4 мс@1728;
  surface grid 512@28³ 0.227 с + marching 1.312 с.
- Исправление: SoA/CSR neighbor list, counting sort по ячейкам (CompactNSearch/cuNSearch
  подход), сетка по локальному h (multi-level grid), GPU compute (HLSL CS) с double
  буферизацией; см. `GPU_ARCHITECTURE.md`.

### RC-10 [MEDIUM][PROVEN: SOURCE + CPU] Отсутствие валидации входов и guard'ов конечности
- Путь: `WaterSphCore.cpp:252–280`, `282–384`, `245–250`, `211–233`.
- Механизм: NaN-позиция проходит `FNeighborGrid::Build` как Full/sequential и даёт NaN
  плотности/силы всем соседям (D12: 8/8 частиц NaN); m=0 → ρ→KINDA, P=−2000 Па, NaN
  в делении у C++? В C++ пара пропускается (`else if (Mass>0&&Mass>0)`), но вклад в
  плотность `m_j=0` и деление на `m_i` в `StepForces` equal-mass ветке для 0.008/0 —
  ветка unequal с guard; вязкость делит на `max(m, KINDA)`; зеркало после guard'а даёт
  P0=−2000 Па без NaN. r=0 → self-член 0; при всех r=0 HMax=0 → N=1, PairH=0 → давления
  нет вообще. dt<0 → N=1, интегрирование назад (KE 1.2509 Дж). B=0 → P=0, c0=0, предел
  CFL по KINDA. Сжатие ×1000: ρmax 1566.7 (в этом тесте локально, из-за перепада),
  Pmax 44333 Па; переполнение float32 примерно при ρ≈1.07e8 кг/м³. g=inf → v=inf.
- Последствие: одно плохое зерно (поле, руна, загрузка) способно заразить область NaN;
  отрицательный dt/битый профиль не диагностируются.
- Исправление: явные `IsFinite`-проверки на входах `AddParticle`/`Step`, санитизация
  параметров (B>0, γ>0, r>0, dt>0), счётчик/лог отказов, тест-мутации в UE (D12-аналоги).

### RC-11 [MEDIUM][PROVEN: SOURCE + CPU] Реконструкция поверхности/визуал не связаны с SPH
- Путь: `RuneWaterSplashPresenter.*`, `RuneShallowWaterSubsystem.h:269–280`; в `WaterSph*`
  нет surface reconstruction.
- Механизм: визуал — Niagara splash + shallow-water плагин; поле плотности SPH не
  извлекается. D10: изоповерхность Poly6 (0.6·ρ_center) даёт объём 4912.55 см³ против
  4188.79 (истинный шар R=10) → +17.28%; cubic — +21.56%; смена изо-уровня 0.50–0.70
  меняет объём на +23.27%…+7.58%. Причина: Poly6-плотность на решётке dx=2 даёт
  поверхностные колебания; нет анизотропного ядра/нормалей.
- Исправление: splashsurf-подход (anisotropic kernel density + marching cubes/
  subdomain), либо screen-space fluid rendering; см. `SURFACE_RECONSTRUCTION.md`.

### RC-12 [HIGH][PROVEN: SOURCE] Разрыв с production и AM-подсистемами
- Путь: `RuneShallowWaterSubsystem.cpp`, `RunePhysicsWorldSubsystem.cpp:387`,
  `World/SimLoadGovernor.cpp:296`; preflight `docs/AM-SPH-INTEGRATION-PREFLIGHT-1/REPORT.md`.
- Механизм: `FCore::Step` не вызывается в игре; WMS-провайдера воды нет; ARS/SAR-мостов
  нет; FCore/лёд вне AM-02/WMS-формата; леджер in-memory; `MakeWaterProfile` — отдельный
  authority (см. RC-08, preflight `PROPERTY_SOURCE_SPLIT`).
- Последствие: вода не сохраняется между сессиями через WMS, адаптация (ARS) не управляет
  представлениями, бюджет (SAR) не связан с реальным SPH; интегрировать «как есть» нельзя.
- Исправление: см. `ADAPTIVE_WATER_CONTRACT.md` и `INTEGRATION_HANDOFF.md` (порядок
  контрактов, identity, ledger, persistence, ARS/SAR read-only ports).

### RC-13 [MEDIUM][PROVEN: SOURCE] Вязкость и EOS-параметры — эвристики без размерности
- Путь: `WaterSphCore.cpp:345–366` (`Viscosity = 0.018`, множитель `10·W·Rel`),
  `WaterSphCore.h:83`.
- Механизм: член `μ·10·W·(v_j−v_i)/m` не является лапласианом скорости (нет
  `(v_j−v_i)·∇²W`/`(r·∇W)`); «tuned lump» подобран, не выведен; поверхностного натяжения
  и XSPH/DFSPH-демпфирования нет; `Viscosity` в Pa·s не участвует в CFL как физическая ν
  корректно (в CFL берётся `mu/rho0*1e4`, но в силе — другая формула).
- Последствие: диссипация зависит от разрешения и массы; энергобаланс D3 без вязкости,
  а с вязкостью не проверялся; при ударе/разбрызгивании нет физической вязкости.
- Исправление: стандартный вязкий член (Morris/Monaghan) с размерной калибровкой или
  искусственная вязкость Monaghan только для ударов; проверить на D3/D4.

### RC-14 [MEDIUM][PROVEN: SOURCE] Потенциальная энергия и локальная гравитация
- Путь: `WaterSphCore.cpp:373–380` (`EnergyJ`), `296–299` (одна константа
  `Params.GravityCmS2`).
- Механизм: `EnergyJ = KE + m·g·max(z,0)·1e-4` предполагает вертикальную гравитацию и
  плоскость z=0; для произвольного/локального поля (невесомость, наклон, неоднородность)
  потенциал не определён; API поля нет.
- Последствие: D6: изолированная частица точно следует любому вектору g (ошибка 0), но
  неоднородное поле невыразимо; повёрнутая гравитация в колонне даёт vmax 69 см/с и
  mean ρ 967 (нет гидростатики); sleep-порог `EnergyJ` некорректен для рун/невесомости.
- Исправление: per-particle acceleration field (функтор/объёмное поле) и честный
  потенциал (интеграл поля) в леджере; отказ от `max(z,0)`.

### RC-15 [MEDIUM][PROVEN: SOURCE] Sleep/REST-семантика не проверяет гидростатику
- Путь: `WaterSphCore.cpp:615–696` (`StepSleep`), `WaterSphCore.h:104–108`.
- Механизм: критерий — `EnergyJ < SleepEnergyJ(50 Дж)` и `|v| < MicroSpeedCmS(1 см/с)`
  N=30 кадров; энергия не включает давление/плотность; допуск на выброшенный импульс
  жёсткий (`K>1e-6`), но проверяется на зерно; уход в REST добавляет массу в `Volume.MassKg`
  и пишет леджер, но состояние сна не является гидростатическим решением (Tait P может
  быть далеко от ρ0·g·h). В mixed/split после смены поддержки зерно может «уснуть» с
  неверным ρ.
- Последствие: known-red REST (`SphSleepFullPath` 497/512, `SphLedgerThawLatticeStep`
  361/375, `LakeSleepReturnsMass` 477/512) — не сходится не из-за порога, а из-за RC-01/03/04.
- Исправление: sleep только после проверки гидростатического равновесия/давления и
  отсутствия прогрева (или REST как отдельное представление с hydrostatic pressure-only
  решением, не требующим SPH-покоя); критерий не ослаблять.

## 4. Что НЕ проверено в Gate A

- Свежие UE-прогоны `GameEditor`/automation/RHI: `UE_NOT_RUN` (запрещены условиями задачи).
- Внутренности `UShallowWaterSubsystem` (движковый плагин): `UNKNOWN`.
- GPU-путь: `GPU_NOT_MEASURED`.
- Память/профиль на RTX 3060: не измерялись в этой сессии; исторические NullRHI-числа
  приведены только как история.
