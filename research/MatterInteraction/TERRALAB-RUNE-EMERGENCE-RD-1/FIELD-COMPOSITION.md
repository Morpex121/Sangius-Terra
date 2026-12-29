# FIELD-COMPOSITION — полевая модель и композиция над 44 рунами

TERRALAB-RUNE-EMERGENCE-RD-1 · исследовательская модель, НЕ контракт.
База: worktree `Game-Rune-Emergence-RD`, ветка `terralab/rune-emergence-rd-1`,
коммит `b2f8c86889e02de101a673810c7593bc092ac0cb` (дерево `ffb6fa6b0b0d368b835249d380b5aaa3929fcdd5`).
Все пути ниже проверены в этом worktree; строки указаны по состоянию базы.

## 1. Представление поля

`FFieldState` (`Game/Source/Game/Runes/FieldState.h:98-186`) — состояние в точке,
не пространственная сетка (CANON §4). 17 каналов:

| Канал | Тип | Единицы | Дефолт | Clamp() |
|---|---|---|---|---|
| Temperature | float | K (абсолютная) | 293.15 | ≥ 0 |
| ThermalShock | float | игровые единицы (размах K × хрупкость) | 0 | нет |
| Charge | float | игровые единицы заряда | 0 | нет (кламп ±1000 на применении) |
| Velocity | FVector | игровые ед. скорости (ориентируется в м/с на границе) | (0,0,0) | нет |
| Wind | FVector | uu/s (LOG-47, пишет URuneWindSubsystem) | (0,0,0) | нет |
| MagneticField | FVector | Тесла | (0,0,0) | нет |
| ElectricPotential | float | Вольты | 0 | ±1000 (EMTuning.h:7) |
| Gravity | FVector | м/с² (StandardGravity=9.81, PhysicalUnits.h:31) | (0,0,−9.81) | нет |
| LightFlux | float | игровые единицы света | 0 | нет |
| Entropy | float | норм. 0..1 | 0.5 | [0,1] |
| LifeForce | float | норм. 0..1 | 0.5 | [0,1] |
| DeathForce | float | норм. 0..1 | 0.5 | [0,1] |
| Void | float | 0..1000 (LOG-42) | 0 | [0,1000] |
| TimeRate | float | множитель локального времени | 1.0 | НЕТ в Clamp(); [0,2] на применении |
| Resistance | float | норм. 0..1 | 0 | [0,1] |
| Memory | float | норм. 0..1 | 0 | [0,1] |
| SpaceDistortion | float | норм. 0..1 | 0 | [0,1] |

Служебные: `bThermalShockRequested`, `ThermalShockMultiplier` (FieldState.h:113-120).
`Clamp()` (FieldState.h:101-115) клампит только 6 нормированных каналов + T≥0 +
ElectricPotential + Void. **TimeRate, Charge, Velocity, LightFlux, Gravity в Clamp()
не ограничиваются** — ограничения живут на границе применения (см. §5).

`FEnvironmentState` (FieldState.h:188-260): Material (10 классов EMaterialType),
Humidity [0,1], HeatCapacityOverride/ConductivityOverride (−1 = из SI),
SI-калибровка (DensityKgPerM3/SpecificHeatJPerKgK/ConductivityWPerMK),
MaterialBrittleness [0,2], FractureThreshold, MagicBackground [0,1].
Коэффициенты теплоёмкости/проводимости — безразмерные, SI-нормированные к Stone
(EnvNorm, FieldState.h:30-95; LOG-17/F2a). Дефолты fracture по материалу
(ApplyMaterialDefaults): Wood 30/0.3, Stone 50/0.8, Metal 120/0.6, Water 999/0.0.

## 2. Модель вычисления Result = f(runes, order, magnitudes, environment, state, time)

Фактический конвейер (проверено по исходникам):

```
цепь (1..15 рун, M∈[0.1,10])
  → ValidateChain            RuneEffectSolver.cpp:17-40
  → ApplyChainInternal       RuneMatrix.cpp:30-72, 4 фазы:
      фаза 1: все соло-руны по порядку (asset-first ApplyRuneById,
              RuneEffects.cpp:329+; скаляры из docs/data/runes.csv)
      фаза 2: все соседние пары по порядку (ApplyPairInteraction)
      фаза 3: все соседние тройки по порядку (ApplyTripleInteraction)
      фаза 4: если запрошен шок (смежность Fehu-Isa в любом порядке):
              ThermalShock = (peak−trough) × Brittleness × Multiplier;
              peak/trough копятся по ВСЕМ фазам; затем Clamp()
  → BuildEffectPackage       RuneEffectSolver.cpp:73-200:
      Initial = КАНОНИЧЕСКИЙ дефолт (не накопленное состояние компонента)
      factor = 1 − clamp(ResistanceSnapshot, 0, 0.8)
      ориентация Velocity один раз по базису каста (ComputeCastBasis)
      капы 30 м/с / 30 м/с²; деление на EffectiveHeatCapacity;
      MagicBackgroundWeight только для Heat/Charge; positive-part каналы
  → ApplyCast                RunePhysicsComponent.cpp:124-272:
      энтальпия AddHeatEnergy + леджер MagicInjectionJBySource["Cast"],
      импульс, статусы, клампы T[0,3000], Q±1000, TimeRate[0,2]
```

Ключевые свойства:

- **Фазы НЕ чередуются**: пары видят состояние после ВСЕХ соло-рун. Это отличает
  модель от «последовательного применения операторов» и создаёт неочевидные
  эффекты (например, velocity-руны в фазе 1 усиливают друг друга по направлению,
  а парные Vx-бонусы приходят уже после).
- **Зависимость от state**: в production-пути Initial всегда дефолт; состояние
  тела входит через `Profile.ToEnvironmentState()` (материал, влажность,
  хрупкость, порог) и `ActiveResistance` (RunePhysicsComponent.cpp:138-139),
  а также через энтальпийную модель при применении тепла. Накопленного
  FFieldState на компоненте нет — поле per-cast.
- **Зависимость от time**: TimeRate — канал поля; применение —
  `CustomTimeDilation = clamp(1+Δ, 0, 2)` (RunePhysicsComponent.cpp:356-362).
  Парные часы `TimeRatePairClock = min(clamp(A), clamp(B))` (RunePhysicsTypes.h:64-70),
  истинный ноль достижим и замораживает процесс. Фикс-шаг 1/60 с
  (RunePhysicsTypes.h:52), catch-up ≤8 шагов, backlog ≤0.25 с.
- **Зависимость от environment**: Humidity применяется РОВНО ОДИН раз в
  BuildEffectPackage (RuneEffectSolver.cpp:150-156, F2a dedup);
  MagicBackground только Heat/Charge (W∈[1,2], RunePhysicsTypes.h:212-224).

## 3. Коммутативность, обратимость, насыщение (измерено анализатором)

Анализатор: `analyzer/rune_emergence.py`, 37/37 самопроверок, результаты
`analyzer/results/`. Детерминированный (Perthro зафиксирован фактором 1.0).

**Пары (1936 упорядоченных, включая повторения — они допустимы, ValidateChain
не запрещает одинаковые руны):**
- 1896 коммутативны на уровне поля, 40 порядко-зависимы.
- Источники некоммутативности:
  1. асимметричные пары Fehu↔Raidho (+50T/+50Vx против +30/+30) и
     Isa↔Raidho (−30/+30 против −20/+20) — RuneMatrix.cpp хвостовой switch;
  2. Balance с любой руной, меняющей LifeForce/DeathForce/Entropy (релаксация
     к 0.5 нелинейна и зависит от порядка);
  3. velocity-feedback (Hagalaz/Antagonia/TheOne + Balance и др.): направление
     добавления зависит от текущей скорости;
  4. клампы (насыщение делает порядок значимым).
- 5 «обратимых» пар (нулевая дельта поля): Jera+Kairos (TimeRate +0.25−0.25),
  Entropia+Synthesis (Entropy +0.1−0.1), Balance+Balance **только в фикс-точке
  0.5** (из другого состояния это не ноль). Fehu+Isa НЕ обратима: T cancelling,
  но остаются Entropy +0.02, LightFlux +50 и запрос шока.
- 31 вырожденная пара (нет ни одного package-канала): комбинации
  Wunjo/Wyrd/Synthesis/Cosmos/Balance — их эффект живёт только в поле
  (отрицательная энтропия, Void, LightFlux) либо в космическом триггере.
- 136 классов сигнатур эффектов (набор каналов + fracture) на 1936 пар.

**Тройки (85184 упорядоченных):**
- 10 известных паттернов (только {Fehu, Isa, Raidho}, RuneMatrix.cpp:682-811,
  ApplyTripleInteraction);
- 7800 содержат взаимодействующую смежную пару (любые две из первых 10 рун
  взаимодействуют: все 55 неупорядоченных пар с повторениями покрыты);
- 77384 не имеют взаимодействий вовсе (руны 11–44 не участвуют в парах/тройках);
- 15180 мультимножеств, из них 2684 порядко-чувствительны;
- 14 обратимых, 210 вырожденных, 1270 с клампом.

**Насыщение и пороги:**
- нормированные каналы клампятся [0,1] уже в поле (LifeForce насыщается при
  Uruz×5 M1, Entropy при Hagalaz×10 и т.п.);
- T≥0 в поле; на применении T∈[0,3000] K (RunePhysicsTypes.h:131-132);
- капы пакета: |Δv|≤30 м/с, |Δg|≤30 м/с² (RunePhysicsTypes.h:88-90);
  достигаются Claw×3 M1 / Gebo×6 M1;
- на применении: Charge±1000, Resistance≤0.8 (5 с), TimeRate[0,2];
- fracture: ThermalShock > FractureThreshold (Stone 50, Metal 120, Wood 30,
  Water 999 при brittleness 0 → шок всегда 0).

**Задержки и обратные связи:**
- пассивная релаксация T к ambient τ=10 с, заряд τ=5 с, контактный ток τ=1 с
  (RunePhysicsTypes.h:135-141); статусы: гравитация 3 с, сопротивление 5 с,
  реген 5 с; Void decay τ=10 с (ResonanceComponent.cpp Recover);
- положительная обратная связь внутри цепи: velocity-руны усиливают вдоль
  текущей скорости (RuneEffects.cpp ApplyRaidho и др.);
- звёздная само-обратная связь УДАЛЕНА (H1/LOG-26): StellarField.Gravity —
  нечитаемый выход, повторные тики не компаундят множитель
  (RunePhysicsComponent.cpp:692-696).

## 4. Суперпозиция: что доказано, что нет

- **Аддитивное ядро**: соло-руны пишут независимые дельты по каналам
  (линейно по Magnitude, кроме Balance и Perthro). В этом смысле вклады
  складываются — подтверждено структурой ApplyAssetScalars
  (RuneEffects.cpp:280-326) и самопроверками анализатора.
- **НЕ линейная суперпозиция в целом**: пары/тройки — условные бонусы
  (зависят от смежности и порядка), клампы нелинейны, Balance — релаксация,
  шок — функционал пути (peak−trough), а не финальной дельты. Утверждать
  «поле = сумма рун» нельзя: анализатор показывает 7800 взаимодействующих
  троек и 40 некоммутативных пар.
- **Пространственная суперпозиция не реализована**: CANON §4 — сейчас
  мгновенный расчёт при касте; пространственная симуляция полей отложена
  (PH2). Носитель пространственных полей — граф контактов Chaos
  (ThermalPropagationSubsystem, CANON §4/§13). Отдельной сетки полей нет.

## 5. Потери информации при сведении рун к полям и пакетам

**руны → поле: потерь нет.** Все 44 руны пишут только в каналы FFieldState
(проверено: ни одна Apply* не трогает ничего кроме S). Но:
- Perthro вносит недетерминизм (фактор [0.75,1.25] на Memory, per-cast FRand);
- Balance теряет «абсолютную» величину (зависит от текущего состояния).

**поле → пакет (BuildEffectPackage): потери есть,** это главный фильтр:
1. `LightFlux`, `Void`, `Wind`, `MagneticField`, `ElectricPotential` —
   НЕ каналы пакета. LightFlux потребляется презентацией/звёздным путём,
   Void — отдельный счётчик кастера (FFieldState.Void ≠ VoidEnergy кастера,
   ResonanceComponent.h:318-324), EM — остров (CANON §13).
2. Отрицательные части сбрасываются: ChaosIntensity=max(0,ΔEntropy),
   MemoryDelta=max(0,ΔMemory), SpaceBlink=max(0,ΔSpaceDistortion),
   DeathDamage=max(0,ΔDeathForce). Synthesis/Cosmos/Wunjo сами по себе
   не дают исходов каста (вырожденные пары §3).
3. ThermalShock сжимает весь температурный путь цепи в (peak−trough):
   две цепи с одинаковой финальной T, но разным путём, дают разный шок.
4. Velocity ориентируется один раз по базису каста и капается 30 м/с;
   Gravity капается 30 м/с². Информация о направлении внутри поля теряется
   при капе (сохраняется только направление).
5. Heal не аттенюируется сопротивлением, остальные каналы — да (factor).

**пакет → тело (ApplyCast): ещё один слой:**
- TemperatureDelta конвертируется в джоули через энтальпию
  `H1−H0 = Enthalpy(T+Δ)−Enthalpy(T)` × масса (RunePhysicsComponent.cpp:170-196):
  фазовые плато поглощают энергию, финальная T тела ≠ T+Δ пакета;
- Charge клампится ±1000; TimeRate → CustomTimeDilation [0,2];
- кинетикаunsupported для несимулирующих тел (bUnsupportedKinetics),
  гравитация unsupported для персонажей (bUnsupportedGravity);
- космические руны TheOne/Chaos/Cosmos обходят пакет: TriggerCosmicFromRune
  (RunePhysicsComponent.cpp:660-690) сеет Star/Supernova/BlackHole напрямую;
- Claw в ведущей позиции маршрутизирует production-каст в резку
  (RuneTypes.h RuneCutMapping::IsCutRune) — тоже мимо пакета.

## 6. Минимальный набор полевых примитивов (исследовательская модель)

НЕ контракт, не предложение к реализации — язык для описания того, что уже есть:

| Примитив | Семантика | Где в коде |
|---|---|---|
| `source(channel, Δ·M)` | аддитивный вклад | ApplyAssetScalars |
| `relax(channel, target, k·M)` | притяжение к цели | Balance |
| `stochastic(source, shift)` | случайный множитель | Perthro |
| `bonus_if_adjacent(pattern, Δ)` | условный парный/тройной бонус | ApplyPair/TripleInteraction |
| `path_functional(peak−trough)` | шок по пути | ApplyChainInternal фаза 4 |
| `saturate(channel, lo, hi)` | кламп | Clamp() + капы пакета |
| `orient(vector, basis)` | поворот в мир каста | ComputeCastBasis |
| `attenuate(Δ, 1−R)` | защита | BuildEffectPackage factor |
| `divide(Δ, C_eff)` | теплоёмкость среды | EffectiveHeatCapacity |
| `positive_part(Δ)` | отсечение отрицательного | max(0,…) каналы |
| `integrate_enthalpy(ΔT, m)` | джоули через фазы | AddHeatEnergy |
| `decay(state, τ)` | пассивная релаксация | StepPassive/Recover |

Граф зависимостей (исследовательский):
```
runes.csv ─→ solo(source/relax/stochastic) ─→ field
RuneMatrix pairs/triples ─→ bonus_if_adjacent ─→ field
field ─→ path_functional ─→ ThermalShock
field + env ─→ orient/attenuate/divide/saturate/positive_part ─→ package
package + body(mass, profile, phase) ─→ integrate_enthalpy/impulse/statuses ─→ body state
body state ─→ decay/contact exchange ─→ (следующий каст видит env, не field)
```

## 7. Прямое исполнение vs полевая композиция

- **Прямое (текущее)**: каждый каст — независимый ApplyChain от дефолта;
  состояние тела непрерывно (T, Charge, статусы), поле — нет. Плюсы:
  детерминизм пакета при фиксированных env/R, простота паритета.
  Минусы: нет накопления поля, нет пространственного распространения,
  комбинаторика ограничена смежностью (пары/тройки только соседние).
- **Полевая композиция (гипотеза, не реализовано)**: персистентное поле
  с суперпозицией источников и переносом по графу контактов. Потребовала бы:
  носителя (граф контактов уже есть для тепла), схемы дискретизации
  (сейчас её нет для полей; CANON §4 откладывает до этапа мира),
  правил интерференции (не доказаны линейность/суперпозиция §4),
  сохранения состояния поля (WMS scoped только на один TT5).
  Информация при сведении рун к полям НЕ теряется (§5), но при сведении
  поля к пакету теряется существенно — любой полевой редактор должен
  показывать именно пакетные исходы, а не «сырое» поле.

## 8. Границы документа

- Не симулированы: Chaos-контакты, энтальпийные плато, звёздные фазы,
  распространение тепла по графу, SPH-вода. Анализатор останавливается
  на пакете; маппинг пакета в тело описан по исходникам с file:line.
- Perthro зафиксирован (стохастический в игре); все результаты с Perthro
  помечены STOCHASTIC в results/pairs.json.
- Float32 не эмулируется; допуски 1e-6 (поле) / 1e-9 (пакет).
- Расхождения канон/код, найденные по пути, вынесены в OPEN-BLOCKERS.json
  (бюджет тел 200 vs 350; устаревшие комментарии резонанса).
