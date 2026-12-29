# INTEGRATION_HANDOFF — RD-3 (RU)

Статус: `PARTIAL`, `PRODUCTION_NOT_INTEGRATED`, `INDEPENDENT_REVIEW_PENDING`,
`BUILD_NOT_RUN`, `GPU_NOT_MEASURED`, `UE_NOT_RUN`.
База: RD-2 `021b09293a4fc14e98d69517fb16bba51f3cb20c`; центральная
`7abb51be6d543091abc9835c6a63f0f2b225ccae`. RD-1 `40eb6a52` и RD-2 `021b0929`
не изменялись.

## 1. Что сохранить / заменить / адаптировать (обновление RD-2)

### Сохранить
- `WaterSphCore.h/FVolume` (double MassKg), `FLedgerEntry` (double Mass/Volume/Enthalpy),
  `WakeFromVolume` решётчатый спавн, `WakeNear`/antilist, `FCore` как диагностический
  эталон (production stepping OFF), `TerraWaterCatalog`/CSV row 3400 как authority
  свойств (НЕ менять каталог под fixture 273.15 — вопрос 273.0/273.15 открыт),
  `RuneWaterSplashPresenter` (presentation-only), `AMSphHydroCandidate` (reference),
  `MatterThermalCore` (кандидат enthalpy/phase, WATER_PROFILE_OPEN).

### Заменить (в следующем production-гейте, не в RD-3)
1. Решатель: RD-2 DFSPH-порт → R3-кандидат (`WaterDfsphR3.*`, default OFF);
   baseline RD-2 reference сохраняется как test-only variant.
2. `WaterSphNeighbors.h` TMap → counting-sort CSR (R3 C++/HLSL) с explicit overflow;
   Verlet skin reuse — опция (1 rebuild vs 10, PASS).
3. Границы: AABB clamp → boundary particles (regular V_b=h³; baseline factor 1.0;
   factor 2 отклонён FAIL); moving boundary velocity поддержана (C7 PASS, H6 98.6%).
4. CFL → adaptive frame (velocity + force CFL, rho guard, retry/rollback); без
   substepping dt=1/60 FAIL сохранён.
5. Merge/Split активного DFSPH-патча: наивный merge/split отключить; переходы
   представлений — через `WaterTransferLedger` (snapshot→plan→validate→commit/rollback,
   dedup/stale/generation/owner, unresolvedEnergyJ). Mixed-resolution в одном патче
   запрещён до отдельного гейта (V0/V1/V2 FAIL).
6. Вязкость LegacyLump → Monaghan (alpha 0.05) с ledger; XSPH только как research
   variant (снимает surface deficit, но диссипативен и vmax 0.0884 FAIL).
7. Surface: number-density θ + sparse tiles (identical volume; 90.6%/69.2% точек);
   GPU extraction proposed; M4 anisotropic FAIL.

### Адаптировать из открытых источников (MIT)
- SPlisHSPlasH `043c3730`: DFSPH (TimeStepDFSPH.cpp), cubic kernel, Akinci boundary
  idea, CFL defaults; clean-room port, MIT notice в LICENSE_NOTICES.md.
- CompactNSearch/cuNSearch: CSR/counting-sort/prefix-sum pattern (C++/HLSL).
- splashsurf: surface reference (future).
- fluid-engine-dev/CubbyFlow: FLIP/APIC/PCISPH долгосрочно; DualSPHysics — идеи
  (LGPL-2.1, без копирования).

## 2. Patch order (для Codex; каждый шаг — отдельный гейт/ветка)

1. **Preflight/ownership**: заморозить RD-3 package; прочитать
   `BASELINE_REPRODUCTION.md`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`.
2. **Safe contract-only PR** (docs/headers, default OFF): `WaterTransferLedger.h`
   + ADAPTIVE_INTERFACE_CONTRACT.md; согласовать с CROSS-SYSTEM-COUPLING-NATIVE-1
   поля (owner, stableId, generation, epoch, unresolvedEnergyJ, externalWorkJ);
   WMS DTO — research only, не production provider.
3. **Build-only gate** (нужен эксклюзивный UE/compile slot): скомпилировать
   `WaterDfsphR3Tests.cpp` (изолированно, без подключения к Game.Build.cs production
   пути), прогнать C++ fixtures (NOT_RUN сейчас), сверить с Python raw.
4. **Physics acceptance gates before runtime**:
   - S1 vmax≤0.01 (сейчас PARTIAL 0.0884 XSPH / 0.1364 baseline) — решить:
     физическая вязкость/вязкая граница или REST-представление для покоя;
   - surface cohesion/surface deficit (B-RD3-02);
   - energy policy: S5 −70.41% vs ideal 5.07%; не переводить в тепло без решения
     владельца; добавить выбранный numerical-loss канал в AM/SPF ledger;
   - C6/H2 tilted hydrostatic pressure slope FAIL (калибровка pvec/релаксация);
   - C8 floating body (нужен rigid coupling с Chaos/SMS; cross-system).
5. **Neighbor/CSR + HLSL compile gate**: counting-sort CSR/overflow/Verlet; HLSL
   passes + barriers/RDG; GPU_NOT_MEASURED до реальных замеров RTX 3060 Laptop.
6. **Mixed-resolution gate** (отдельно): density/volume-map coupling (Bender2019) или
   per-level rest density + согласованный constraint Jacobian; повторить M1/M2;
   до этого runtime-архитектура: homogeneous patches + TransferLedger transitions.
7. **Runtime feature flags default OFF**: `bEnableDfsphR3=false`, `bEnableTransferLedger=false`,
   `bEnableWarmStart=false`, `bEnableXsph=false`, `bEnableVerletSkin=false`,
   `bEnableAccelField=false`; production SPH stepping остаётся OFF.

## 3. Ownership / coupling dependencies

- Вода (DFSPH patch) — кинематическое представление; масса/импульс/энтальпия/фаза/
  species принадлежат ledger-региону (TransferLedger/AM).
- SPF (`MatterThermalCore`, e781300f): enthalpy phase CV, conduction; воду не
  активировать без `bRatified`; t_melt 273.0/273.15 — решение владельца.
- SMS E3 (Structural Matter `6f23e8ea`): mixed-resolution blocker открыт; split/merge
  ledger передаёт unresolvedEnergyJ и потерю градиентов, не обещая микросостояние.
- Character Physics `5d6dea12`: двусторонний импульс тело↔вода отсутствует (C8 NOT_RUN);
  boundary particles + boundary impulse/torque готовы как точка интеграции.
- World Simulation `acce7359`: read-only HEAD; контракт событий/epoch совместим с
  observe-only ARS/SAR; SAR v2/v2.1 mismatch остаётся (SAR_SCHEMA_MATCH=false).
- ARS/SAR (AMNumericalCore branch `72763a86`): observe-only; TransferLedger не вызывает
  actuator; SAR — только budget/telemetry.
- WMS: `WmsCopperRuntime` только медь; water provider — отдельный гейт; TransferLedger
  `to_dto/from_dto` — research DTO, не production provider.

## 4. Rollback / migration

- Миграция: только добавление новых файлов/пакетов/docs; production-файлы baseline не
  изменены. Rollback = удалить пакет RD-3/ветку; RD-1/RD-2/центральная база не затронуты.
- C++ R3 несовместим с production API по дизайну (namespace WaterDfsphR3, no UE
  headers); PORT_MATRIX.json фиксирует gaps (AijPj recompute gradW, dense C++ grid,
  boundary CSR в Verlet-пути отсутствует, AMNumericalCore не подключён).

## 5. Приоритеты независимого ревью Qwen

1. Сверить SHA/ancestry/untouched RD-1/RD-2 (BASELINE_REPRODUCTION.md).
2. Воспроизвести `python tests/run_rd3_experiments.py` (полный прогон ~9–10 мин CPU;
   digest `f128986184f6e225…` без timing; при расхождении сообщить, не подгонять).
3. Проверить формулы R3 lab/C++/HLSL против SPlisHSPlasH `TimeStepDFSPH.cpp`:
   factor, delta (включая moving boundary v_b), pressure accel/aij (ordered CSR
   без double-count), dt scaling, warmstart, stopping criteria, self-term.
4. Проверить D1/D2 oracle: mass-weighted projection, разницу equality/unilateral,
   почему single-step DFSPH ≠ ideal projection (tolerance-controlled stopping, p≥0).
5. Проверить FAILs: S1 vmax, C6/H2 slope, E mixed, warmstart trade-off, D1 criterion;
   убедиться, что ни один FAIL не помечен PASS.
6. Проверить TransferLedger: dedup/stale/rollback/ownership/species/enthalpy,
   отсутствие утечки массы; DTO не заявлен WMS provider.
7. Проверить C++/HLSL статически (include, types, ownership, barriers/races,
   overflow, precision); BUILD_NOT_RUN/GPU_NOT_MEASURED честны.

## 6. Следующий конкретный шаг

Codex/владелец: (a) утвердить policy numerical loss (B-RD3-04) и 273.0/273.15;
(b) выделить compile/UE слот для изолированной компиляции R3 C++ tests и переноса
RD-2/RD-3 S1–S5/H/J в UE automation (baseline reference + variants); (c) решить
B-RD3-01 (вязкость/REST) и закрыть C8 coupling с CROSS-SYSTEM-COUPLING-NATIVE-1;
(d) mixed-resolution — отдельный исследовательский гейт (density/volume maps), не
блокирует безопасную архитектуру однородных патчей + TransferLedger.
