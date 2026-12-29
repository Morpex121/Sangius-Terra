# SI-delta-table — F2a нормализация среды (10 phystype)

**Статус: PROVISIONAL — PENDING OWNER APPROVAL.** Канон не правился.
Основание: LOG-17 (CANON.md §5), спека C-1B-DATA1 блок 2, F-research-notes §2.
Контракт: **Stone не изменился (1.0 / 0.1)** — якорь калибровки; остальные типы —
осознанный ребаланс, пины `Game.Data.EnvironmentParity` обновлены под эту таблицу.

## Формула (функция; коэффициенты — данные, канон §5)

Реализация: `Runes/FieldState.h`, namespace `EnvNorm` (данные — constexpr
SI-профили, формулы — inline-функции). Hardcoded gameplay-таблица удалена.

- `HC(T) = 1.0 * (rho_T * cp_T) / (rho_Stone * cp_Stone)` — объёмная теплоёмкость
  относительно Stone (Дж/(м³·К) / Дж/(м³·К));
- `Cond(T) = 0.1 * kth_T / kth_Stone` — теплопроводность относительно Stone,
  масштабированная к legacy-коэффициенту Stone 0.1.

cp — фазно-корректный при 293 K: solid для твёрдых, liquid для Water (4217),
gas для Air (1005). Якорь Stone: Granite ρ=2700, cp_s=769, kth=2.5
(materials.csv:1052; ρ·cp = 2 076 300 Дж/(м³·К)).

## Дельта-таблица

| phystype | oldHC | newHC | oldCond | newCond | SI-обоснование (представитель materials.csv) |
|---|---|---|---|---|---|
| Stone | 1.0 | **1.0** | 0.1 | **0.1** | Granite:1052 — ρ 2700, cp_s 769, kth 2.5. Якорь LOG-17, без изменений |
| Wood | 1.5 | 0.631530 | 0.05 | 0.007 | Oak:1550 — ρ 873, cp_s 1502, kth 0.175 |
| Metal | 0.5 | 1.964423 | 2.0 | 3.2 | Iron:407 — ρ 7874, cp_s 518, kth 80 |
| Water | 4.0 | 2.031017 | 1.5 | 0.024 | Water:3031 — ρ 1000, **cp_l 4217**, kth 0.6 |
| Flesh | 3.5 | 1.612965 | 0.75 | 0.016 | Bioluminescent:4203 — ρ 1000, cp_s 3349, kth 0.4 (ближайший к MakeFleshProfile 1060/3500/0.5) |
| Crystal | 0.8 | 0.611352 | 0.5 | 0.26 | Quartz:3245 — ρ 2650, cp_s 479, kth 6.5 |
| Air | 0.25 | 0.00058084 | 0.01 | 0.00104 | LOG-18: ряда в CSV нет; MakeAirProfile — ρ 1.2, cp_g 1005, kth 0.026 |
| Soil | 1.0 (fall through) | 0.765280 | 1.0 (fall through) | 0.02 | Loam:1324 — ρ 1350, cp_s 1177, kth 0.5 |
| Fiber | 1.0 (fall through) | 1.034677 | 1.0 (fall through) | 0.0016 | Cotton:2563 — ρ 1550, cp_s 1386, kth 0.04 |
| Food | 1.0 (fall through) | 0.257670 | 1.0 (fall through) | 0.0024 | Bread:2968 — ρ 250, cp_s 2140, kth 0.06 |

Soil/Fiber/Food больше НЕ fall through: выделенные SI-профили в `EnvNorm::ReferenceFor`.

## Геймплейные последствия (честная цена LOG-17)

- Солвер: `EffectiveHeatCapacity = max(HeatCapacityFloor=0.1, HC*(1+Humidity))` —
  Air (HC≈5.8e-4) упирается в floor 0.1, деление на нуль исключено.
  `FRunePhysicsProfile.HeatCapacity` ClampMin расширен 0.05 → 0.0 (Air).
- Контактный обмен (`ComputeHeatExchange`) берёт min(CondA, CondB): воздух и
  дерево теперь заметно хуже проводят тепло, металл лучше (3.2 vs 2.0).
- Влажность применена РОВНО ОДИН раз — в `URuneEffectSolver::ApplyChain`
  (RuneEffectSolver.cpp). Дубль `*(1+Humidity)` в
  `FRunePhysicsProfile::GetEffective*` (RunePhysicsTypes.cpp) удалён; геттеры
  профиля возвращают сухие коэффициенты, Humidity доходит до солвера через
  `ToEnvironmentState()`. Контактный путь теперь использует сухие SI-коэф.
- Round trip `FromMaterial → ToEnvironmentState`: identity (Material/Humidity/
  Brittleness/Fracture) + сырые коэф. (HeatCapacityOverride/ConductivityOverride,
  sentinel −1) + SI-тройка (DensityKgPerM3/SpecificHeatJPerKgK/ConductivityWPerMK)
  сохраняются без потерь; `FromMaterial` заполняет SI-тройку из `EnvNorm`.

## Сопутствующие правки F2a

- `Data/MaterialData.cpp`: generic `HeatCapacity` читает `specific_heat_solid`
  (legacy `cp_s` fallback, 840 только если обе пусты) — колонки `cp` в CSV нет,
  старый код всегда давал 840. Granite теперь 769, Water liquid 4217 — в
  фазном поле `SpecificHeatLiquid` (импорт :130-139 не менялся).
- `Materials/MaterialProfile.h` + `ToProfile`: добавлены `Porosity`,
  `TensileStrength_MPa` (D2); `YoungModulus_GPa`/`ThermalExpansion_1perK`
  уже экспортировались.
- Тест `Game.Data.EnvironmentParity` изменён под LOG-17/SI-ребаланс: пины —
  независимые литералы, вычисленные из CSV (не из EnvNorm), добавлены проверки
  round trip, override-шва и сухих геттеров. Ослаблений нет: проверок стало больше.

## Открытые вопросы владельцу

1. Утвердить представителей (Flesh=Bioluminescent, Food=Bread, Soil=Loam и т.д.)
   или заменить на другие строки CSV.
2. Утвердить объёмную нормализацию HC (ρ·cp) против массовой (cp): выбор F2a —
   объёмная (среда — единица объёма); массовая дала бы иные дельты.
3. Air HC 5.8e-4 физически честен, но gameplay-floor 0.1 доминирует — ок?
