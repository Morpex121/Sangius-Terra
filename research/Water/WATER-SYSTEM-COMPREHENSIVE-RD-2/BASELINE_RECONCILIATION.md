# BASELINE_RECONCILIATION — RD-2 (RU)

Дата: 2026-12-24.

## 1. Зафиксированные SHA

| Роль | Ветка | SHA | Worktree |
|---|---|---|---|
| RD-1 (сохранён без изменений) | `terralab/water-system-comprehensive-rd-1` | `40eb6a52` | `C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD1` |
| Центральная база RD-2 | `codex/central-integration-1` | `7abb51be6d543091abc9835c6a63f0f2b225ccae` | (общая) |
| RD-2 worktree | `terralab/water-system-comprehensive-rd-2` | создан от `7abb51be` | `C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD2` |
| Read-only AM numerical | `terralab/am-numerical-core-native-1` | `72763a869ccb2e389324a36182cabd0811cfb9cf` | `Game-NumericalCoreNative` |
| Read-only Matter interaction | `terralab/matter-interaction-native-1` | `e781300f8fdd00273754effaecbd5ed22f3efcef` | `Game-MatterInteraction-Native-1` |

RD-1 (`Game-WaterSystemRD1`, `40eb6a52`) в RD-2 не изменялся: в worktree RD-2 только
новый пакет `Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2/`; чужие ветки/worktree не
изменялись (read-only через `git show` / `git diff`).

## 2. Отличия центральной базы `7abb51be` от базы RD-1 (`edf378e7`)

1. **WaterSphCore не изменился.** `git diff --stat 7abb51be edf378e7 -- Game/Source/Game/Runes/WaterSph*`
   пуст; SHA-объект `WaterSphCore.cpp` одинаков: `4cc34452fc04c3b68dda897446293a9b7d089dfa`.
   `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`,
   `RuneShallowWaterSubsystem.*` также не изменились.
2. **`Materials/MaterialProfile.h` изменился** (единственный water-файл в diff):
   `MakeWaterProfile()` на `7abb51be` (строка 174) делегирует в
   `Materials/TerraWaterCatalog.h` (generated from `docs/data/materials.csv`,
   Revision `4d1e1bbb...`):
   - density 1000, kth 0.6, cp_solid 2217, cp_liquid 4217, cp_gas 2067,
     t_melt 273.0, t_boil 373.0, latent_fusion 350016, latent_vaporization 2350080.
   - Это устраняет числовой дрейф RD-1 RC-08 (`cp_solid 2090`, `Lf 334000`, `Lv 2260000`,
     `t_melt 273.15`, `t_boil 373.15`) → RC-08 становится `PARTIALLY_FIXED`.
   - `WaterSphCore.h::LatentFusionJPerKg = 350016` остался литералом (совпадает по
     значению с каталогом), `StepIce`/тепло/фазы в SPH не добавлены.
3. **`Central/TerraR3.h`** на baseline проверяет паритет `FMaterialProfile` с
   `TerraWaterCatalog`; `Central/WaterInputTests.cpp` — сценарий ввода воды через
   `UMaterialStateComponent` (Isa/Fehu, enthalpy), не SPH.
4. **Production-вызовы SPH на `7abb51be`:** `FCore::Step` не вызывается (0 совпадений в
   `Source/Game`), только `WaterCore.StepIce` (`RunePhysicsWorldSubsystem.cpp:388`) и
   `Sph.StepSleep(0.f)` (`RuneShallowWaterSubsystem.cpp:323`). Production SPH stepping OFF.
5. **WMS:** в baseline есть только медный контур (`WmsCopperRuntime.*`), провайдера воды нет.

## 3. Read-only ветки

### `terralab/am-numerical-core-native-1` @ `72763a869ccb2e389324a36182cabd0811cfb9cf`
Новые файлы `Game/Source/Game/AM/` (default OFF, не вызываются из production):
`AMNumericalCore.*` (FP64/FP32 utilities, reductions, adaptive scalar),
`AMSphHydroCandidate.{h,cpp}` — SI double SPH candidate:
- ядра Poly6 и cubic B-spline, Tait EOS (B=2000 default, `bNoTension` флаг);
- density C1 с pair support `H_ij=max(H_i,H_j)`;
- сила `-m_i m_j (P_i/ρi²+P_j/ρj²) ∇W` (симметричная пара);
- Monaghan viscosity (α=0.05, ε=0.01, опция), dissipation power в ledger;
- локальный CFL (acoustic/advective/viscous/accel, safety 0.8, post-check ≤1,
  budget `MaxSubsteps`/`MaxPairVisits`), canonical neighbor grid (pairs I<J, explicit
  `NeighborCapacityExceeded` без silent truncation);
- hard AABB boundary с restitution 0.2 при |v|≥1 м/с, impulse + safety corrections;
- `EvaluateState` возвращает `MixedResolutionUnsupported` при пересечении разных h;
- SPLIT/MERGE только как ledger-предложение с инвариантами (не физический переход);
- reference builders hydrostatic/dam-break.
`AMObserveAdapter.*` — observe-only ARS/SAR DTO (actuator запрещён).
`AMNumericalCoreTests.cpp` — 13 тестов, NOT_RUN (source-only).

### `terralab/matter-interaction-native-1` @ `e781300f8fdd00273754effaecbd5ed22f3efcef`
Новые файлы `Game/Source/Game/Materials/Matter/` (default OFF, production call sites нет):
`MatterThermalCore.*` (консервативный граф теплообмена, 1D Crank-Nicolson, энтальпийный
фазовый CV, phase cycle fixture cp_s=2217/cp_l=4217/cp_g=2067/Tm=273.15/Tb=373.15/
Lf=350016/Lv=2350080), `MatterGasCore.*`, `MatterReactionCore.*` (стехиометрия, element
ledger), `MatterActiveCoarseCore.*` (active-chunk diffusion, coarsen/refine с
консервативным переносом mass/volume/species/enthalpy), `MatterAdapters.*` (enthalpy
material provider, heat-to-state adapter, field source capture).
`FMatterWaterProfileDecision` блокирует активацию водного профиля до `bRatified=true`
(`WATER_PROFILE_OPEN`); вода как таковая не активирована; термальные ядра — кандидаты
для интеграции фаз/энтальпии с выбранным DFSPH-кандидатом.

## 4. Влияние на классификацию RC

Код SPH-ядра на `7abb51be` идентичен базе RD-1 → все дефекты RC-01..07, 09..15
подтверждены повторно (CONFIRMED); RC-08 `PARTIALLY_FIXED` (числовой дрейф свойств
устранён каталогом, тепло/фазы в SPH и дублирующий литерал `LatentFusionJPerKg`
остались). Детали — `RC_RECLASSIFICATION.json`.
