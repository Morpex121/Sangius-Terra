# Arrhenius A/Ea — F2b (LOG-17), provisional-pending-approval

Статус: **provisional-pending-approval** (один ребаланс LOG-17, батч с F2a).
Скорость реакций: `k(T) = A * exp(-Ea / (R*T))`, `R = PhysicalUnits::MolarGasConstant`
= 8.314462618 Дж/(моль·К) (`Physics/PhysicalUnits.h:33`). Реализация:
`ChemTuning::ArrheniusRate` (`Physics/ChemTuning.h`), интеграция
`progress += k(T)*dt` (bounded, не более одного события за вызов).

## Якоря A (предешены владельцем: k(T_anchor) = зелёный темп FI2/FI3)

dt reaction-path = fixed-step `RunePhysicsTuning::FixedStepSeconds = 1/60 с`
(`Runes/RunePhysicsTypes.h:46`, `StepWorld`); тик контактов
`MaterialContactReactionsTickSeconds = 0.25 с`. Якорь калибровки — fixed-step 1/60.
Формула: `A = (step/dt) / exp(-Ea/(R*T_anchor))`. ОДИН якорь на реакцию.

| Реакция | Ea дефолт, кДж/моль | A, 1/с | T якоря, K | k(T якоря), 1/с | Источник Ea |
|---|---|---|---|---|---|
| Окисление металлов (ApplyOxidation) | 150 | 6.8636681978e11 | 600 | 0.06 = 0.001/(1/60) | литература: окисление металлов 100–170 кДж/моль (~150) |
| Горение/пиролиз (ApplyContactReaction, экзотермическая) | 120 | 5.0946765421e15 | 450 | 60 = 1 событие/(1/60) | литература: пиролиз/горение древесины 100–150 кДж/моль (~120) |

Проверка якоря: `k_ox(600) = 0.060000`, `k_comb(450) = 60.000000` (double-расчёт).
Рабочие точки: `k_ox(700) = 4.401875 1/с` (FI2: было 0.001/вызов, стало k*dt),
`k_comb(500) = 1482.681 1/с` (ChemTests/ContactHeat: одно событие за dt = 1/k).

T-пороги (450/600 K) СОХРАНЕНЫ как якоря калибровки и гейты применимости
(`TryReact`, строгий `T > 600` для окисления); скорость больше не step-per-call.
Атермические события таблицы (растрескивание Stone+Water, намагничивание
Lightning) применяются сразу — Arrhenius-интеграция только для экзотермической.

## Per-material Ea (CSV activation_energy, Дж/моль)

Источник: `docs/data/build_materials.py::derive_physical` (детерминированный
`_rv(id, 12, ...)`), колонка добавлена в `COLS` последней (позиционный repair
индексов 16/17/19 не затронут). Импорт: `Data/MaterialData.cpp` →
`UMaterialData::ActivationEnergy` → `FMaterialProfile::ActivationEnergy_Jmol`
(0 = fallback на дефолт реакции в ChemTuning).

| Класс (phystype/category) | Ea, кДж/моль | Процесс |
|---|---|---|
| Metal / Ore / MagicOre / MagicAlloy / Alloy | 130–170 (центр ~150) | окисление |
| Wood / Fiber / Flesh / Food + Cloth / Flora / Creature | 100–140 (центр ~120) | пиролиз/горение |
| прочее | 120 (дефолт) | пиролиз-дефолт |

## Тепло и массы (LOG-17)

- `UpdateBurning`: потреблённая масса = `MassKg * (сожжённые секунды / FuelTotalSeconds)`;
  тепло = `ConsumedMassKg * ChemTuning::ExothermicEnergy` (15 МДж/кг, древесина,
  литература) через `AddHeatEnergy` РОВНО один раз; duplicate fixed heat
  "до max(T+25, 450K)" удалён.
- `ProcessContacts`: `ApplyContactReaction` только для НЕгорящих тел (дубль
  нагрева удалён); `ApplyOxidation` с dt = 0.25 с.
- `StepWorld`: реальные массы `GetBodyMassKg()` вместо дефолтной 1 кг; dt = `DeltaSeconds`.
- `MaterialTransform`: per-body `TransformProgressSeconds` вместо процесс-глобального
  таймера; мутации продукта — из immutable определения (`ProductDensityScale` и т.п.).

## Осознанно изменённые тесты (ребаланс LOG-17/Arrhenius, не ослабление)

- `Game.Physics.Chem.Oxidation`: пин 0.001/вызов → `k(700)*dt` + пин калибровки
  `k(600) = step/dt`; строгий порог и падение проводимости сохранены.
- `Game.Materials.ReactionData.OxidationUsesCapability`: тот же паттерн k*dt.
- `Game.Materials.ReactionData.ContactHeatAddsEnergyOnce`: вместо +25K/+50K за
  1/2 вызова — половина шага без тепла, два половинных = одно событие, энергия
  ровно раз на потреблённую массу, линейность по массе (2 кг → 2×энергия),
  assert сохранения энергии (GetStateFromEnthalpy roundtrip) СОХРАНЁН.
- `Game.Materials.Transform`: добавлена изоляция per-body прогресса (усиление).
- `Game.Data.ReimportParity`: Checks дополнен `activation_energy` (усиление;
  зелёный после реимпорта ассетов).
- FI2/FI3 (`ContactOxidation`/`FireSpreads`) и `HeatSpreads`, `Enthalpy.*`,
  `IronNameAloneDoesNotOxidize` — код тестов не менялся, пороги-входы выше якорей.
