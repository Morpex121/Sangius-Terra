# RUNE_FIELD_MAPPING — существующие руны → поля/часы/пространство

Основано на `Game/docs/data/runes.csv` (44 строки, 16 колонок: `gravity_z`, `time_rate`,
`space_distortion`, `velocity`, ... — только скаляры), `Runes/RuneEffects.h`,
`Data/RuneEffectScalarParity.h`, `Runes/RuneEffectSolver.cpp:135-191`,
`Runes/RuneCasterComponent.cpp:551-600`, `Runes/RuneMatrix.cpp:429-546`, `Runes/RunePhysicsComponent.cpp`.

**Важно:** в каталоге нет колонок потенциала/градиента/приливного тензора/локального времени
метрики. Новые свойства НЕ выдумываются из 5286 строк materials.csv или 44 строк runes.csv;
новые величины — явные gameplay/PROPOSED константы, перечисленные ниже как PROPOSED.

## 1. Фактическая таблица (production, как есть)

| Руна/механика | ru.csv поле | Solver/Effect | Где применяется | Класс | Статус |
|---|---|---|---|---|---|
| Gebo (Гебо) | `gravity_z=5` (скаляр) | `RuneEffectSolver`: `GravityDelta` cap 30 м/с² | `RuneCasterComponent`: `SpawnWell(Radius=4000cm, Mu=800, Life=10s, kind=0)`; `ApplyGravityStatus` (не персонаж, 3 с) | GAMEPLAY_ABSTRACT (floor 12 м/с², non-conservative по форме) | PRODUCTION |
| TheOne | `gravity_z=1`, `time_rate=0.05`, `velocity=5`, `temperature=10`, `light_flux=10`, `life_force=0.05`, `memory=0.05`, `entropy=0.02` | `TimeRateDelta += 0.05·M`; spawn star (kind=1, μ=2500, CosmicRadius/Life) | `SpawnWell` + `ApplyTime`; звёздный нагрев `RuneWellFieldStarHeatKPerS=200` | FICTIONAL + GAMEPLAY | PRODUCTION |
| Cosmos | `entropy=-0.15`; `gravity_z` идёт от других рун | spawn black hole (kind=2, μ=6000, CosmicRadius/Life) | `SpawnWell`; нагрев 400 K/с; при消亡 — token cube | FICTIONAL_LAW_EXTREME_FIELD_PROXY | PRODUCTION |
| Uruz/Ansuz/Wunjo/Hagalaz/Nauthiz/Perthro в парах с Gebo | `RuneMatrix.cpp:429-546` | добавляют `Gravity.Z` | только Z-компонента | GAMEPLAY/канон | PRODUCTION, не трогать |
| Jera | `time_rate` | `Jera_TimeRateDelta=0.25` | `ApplyTime`: `CustomTimeDilation = clamp(1+Δr, 0, 2)` | FICTIONAL_LAW_CLOCK_RATE_MAP (визуально-тиковый) | PRODUCTION |
| Dagaz | `time_rate` | `Dagaz_TimeRateDelta=0.2` | то же | то же | PRODUCTION |
| Chronos | `time_rate` | `Chronos_TimeRateDelta=0.5` | то же | то же | PRODUCTION |
| Kairos | `time_rate` | `Kairos_TimeRateDelta=-0.25` | `1+Δr` → 0.75 | то же | PRODUCTION |
| Akasha | `time_rate=0.3`, `memory=0.4` | `Akasha_TimeRateDelta=0.3` | `ApplyTime` | то же | PRODUCTION |
| Aether | в каталоге есть строка; `RuneParkour::AetherTeleport` | blink along view (`TeleportDistance=800cm`, cost 30, cooldown 1s, exit margin 60, probe 40) | `SetActorLocation` | GAMEPLAY_ABSTRACT (не портал) | PRODUCTION |
| Space school (любая руна с `space_distortion`) | `space_distortion` | `ApplySpace`: `SpaceBlinkDistanceCm=distortion·1000` | sweep `SetActorLocation(..., true)` | GAMEPLAY_ABSTRACT | PRODUCTION |
| Fehu / Isa | `temperature`, `light_flux` | нагрев/охлаждение (вне темы) | Thermal/Material | PHYSICS_THERMAL | PRODUCTION |
| Stellar BlackHole | `StellarPhysics.cpp` | `OutTimeRateDelta=-0.9·dt`; `TimeRateClamp[0,2]`; true zero | `StellarField.TimeRate`, `CustomTimeDilation` | FICTIONAL_LAW_CLOCK_RATE_MAP | PRODUCTION |
| Pair-clock | — | `min(rA,rB)` | контакты/тепло/радиация/озеро | FICTIONAL (Policy A) | PRODUCTION |
| Порталы/топология/приливный тензор/резервуар | НЕТ | — | — | — | **ABSENT** |

## 2. Что сохраняется (contract)

- Оба даша: `VDashDistanceUU(R)=200+126.5√R` uu (V), `ShiftDashUU=1200` uu (double Shift);
  `Dash`/`ParkourAddLaunch` не меняются.
- Двойной прыжок: Space в воздухе → `ExplosionJump` (Height=600, cost 15) → `ParkourAddLaunch`;
  additive launch, оба импульса сохраняются; `ParkourAddLaunch` — единственный путь.
- Свобода комбинаций: `RuneMatrix.cpp` (пары/тройки) и `RuneEffects` скаляры не меняются;
  лимиты/иммунитеты игрока не вводятся.
- `Runecast` результат `Outcome.bUnsupportedGravity` для персонажа — остаётся.

## 3. PROPOSED (не активировать без Codex/владельца)

| Эффект | Вход из существующего | Новый контракт | Класс | Дефолт |
|---|---|---|---|---|
| Произвольная гравитация (вектор, наклон/local up) | `GravityDelta` (3D) + `GravityWell` | `GravityFieldService` (φ, a, T; ExternalWorkLedger) | PHYSICS_NEWTONIAN + GAMEPLAY | OFF |
| Наблюдаемый прилив | `T_ij` | SMS load mapping `σ_proxy` once per event | PROPOSED (E3/HIGH-04 OPEN) | OFF |
| Локальное замедление/остановка | `TimeRate`/`StellarField.TimeRate` | ClockDomainService (Policy A default; B opt-in) | FICTIONAL | OFF |
| Парный rigid portal | Aether blink как существующий аналог | PortalService + CCD + work ledger | FICTIONAL | OFF |
| Non-isometric chart | — | AffineChart + Jacobian validation | FICTIONAL/geometry | OFF/расширенный |
| Topology rupture | — | TopologyTransaction (graph, generation) | FICTIONAL | OFF/расширенный |
| Extreme proxy | Cosmos/BlackHole | SoftenedField + reservoir capture | FICTIONAL | OFF/расширенный |

Соответствие тестам: S01 gravity orientation; S04 tidal; S05 work/superposition; S07–S09 clocks;
S10 portal; S11 chart; S12 topology; S13 extreme; S14 combined; S15 mutants.
