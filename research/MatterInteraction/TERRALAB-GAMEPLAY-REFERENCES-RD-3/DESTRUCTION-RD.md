# DESTRUCTION-RD — Research D: разрушаемость мира как инструмент

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · source-only + offline model. **Runtime NOT RUN.** База `0d35d803`.
Референс: Red Faction (GeoMod 1.0 CSG-пробитие → новые пути; GeoMod 2.0 pre-broken meshes +
структурные точки → обрушение). Дополнительно Noita (масштабирование: dirty rects/chunking).
НЕ копируем proprietary algorithms, уровни, визуал, оружие, ресурсы. Модель:
`reference_models/structure_model.py` (HYPOTHETICAL_REFERENCE_MODEL_NOT_UE).

---

## 0. Принцип (из референса → абстракция)
OBSERVED (E07): GeoMod 1.0 — real-time CSG, оружием пробить стену/пол → новый путь/тактика.
OBSERVED (E08): GeoMod 2.0 — pre-broken meshes под stress/impact; ослабить структурные
точки → здание обрушится на врагов. INFERRED principle: **разрушение = изменение
возможностей (новые/закрытые пути, потеря опоры, контакты/видимость), читаемая целостность,
локализация расчёта, структурные зависимости и последствия.** Не только эффект.

---

## 1. Аудит существующих систем (file:line, visual vs authority)

**Четыре сущности, которые НЕЛЬЗЯ путать:**
- **Визуальный осколок** — render/VFX proxy, масса 0, NoCollision, НЕ меняет проходимость
  (ARS render-only OFF; WATER-3a VFX counters presentation-only, ledger mass 0).
- **Авторитетное физическое тело** — Chaos body с массой/коллизией/состоянием; носитель
  идентичности и сохранения (SLICE halves, GC convex leaves, SpawnCompoundPiece).
- **Структурный узел** — элемент графа опор (MISSING в коде; proposed M-D2).
- **Материальный остаток** — kerf chips + dust в ledger (масса сохранена, не удалена).

| Система | Статус | Факт (file:line) |
|---|---|---|
| SLICE cut | IMPLEMENTED (production) | `SliceRouter.cpp:399` TrySlice (PMC-root compounds `:415-419`, Solid/SolidFraction>0, kerf clearance) → CutAndSpawnEx → 2 halves + chips; `FinishCut:60` Transfer + CommitCut + RetireSource; room cap 200 (`:26`). Mass closure `\|m0+m1−m_src\|≤1e-6·m_src` (`SliceContinuation.cpp:186-188`). |
| GC runtime cut/shatter | IMPLEMENTED (production) | `FractureGC.cpp:914` RuntimeCut → `:670` BuildClusteredCollection (LOD0 extract, PlaneCutter, AutoCluster, **CreateNonOverlappingConvexHullData = real convex leaf bodies**, mass rescale 2500 kg/m³×V `:775-805`); `:1075` ProductionFracture (retire collision `:1089`, profile copy `:1097-1103`, burst 150, crumble 0.2s). **RequestedPieces=4 hardcoded** во всех production callers (`RunePhysicsComponent.cpp:296,1198,1295`, `RuneCasterComponent.cpp:167`). |
| GC box/D6 path | ISLAND | `FractureGCSpawnFragments:184` (cap FragmentCap 32), `FractureGCPlanarCut:325` — **0 production callers** (tests only). RD-2 finding подтверждён. |
| SpawnCompoundPiece | IMPLEMENTED (authoritative factory) | `MaterialLabSliceBody.cpp:634`: 1 actor/side, PMC root at mass-weighted centroid, N sections + N AggGeom convex; **>64 hull verts → 8-vert bounds-box fallback** (`:606-627`); mass Σρ·V·FillFraction (`:574-604`), SetMassOverrideInKg `:723`, COM `:729`; EnergyJ per piece. Callers: SliceContinuation, ZoneBodyRestore, WmsCopperRuntime:1160, StTerrainLabTargets, PlayableLabDirector. |
| Voxel fallback | IMPLEMENTED | `RuneVoxelBlock.cpp:249` SpawnFractureDebris (GC refuse → source-mesh cells, InheritThermalState `:305`, profile copy `:313`, ScatterVoxels). Callers `RunePhysicsComponent.cpp:300,1204,1300`. |
| Voxel room pipeline | ISLAND | `RuneRoomSparseVoxel.h:13-16` CellsPerChunk 4096/MaxChunks 128/MaxEdits 4096 (константы подтверждены), но consumers только TestItem/TestRoom fixture → **не production GameMode**. |
| RuneHybridSliceCut/FMeshPlaneCut | ISLAND | `RuneHybridPlaneCut.cpp:46-47` — tests only, no kerf/cap, superseded by SliceGeometry. |
| Impact gate | IMPLEMENTED | `RunePhysicsComponent.cpp:1044-1199`: **pre-solve closing speed** (не body speed), `v_min=max(ImpactMinClosingSpeedMs, 2·g·dt)` (`:1096-1099`, опорный контакт ≠ удар), E=½mv², load vs EffectiveImpactThreshold; cascade **8 fractures / (1/30s)** (`:40-41`) + ActiveBodyBudget gate. |
| State inheritance | IMPLEMENTED (partial) | `InheritThermalState` (`FractureGC.cpp:105-119`): Temperature/StoredCharge/Profile(Humidity)/MaterialProfile. `SliceContinuation.Transfer:73-131`: energy by mass share, surface/core T, burning/fuel, oxidation/conductivity/magnetization (same material), charge, velocity→kerf impulse. **MagicInjectionJBySource НЕ копируется при fracture** (находка аудита: per-source ledger теряется,.persisted только в save). |
| Structural support graph | **MISSING** | Нет body-to-body connectivity/anchor graph. GC ConnectionGraph — intra-collection (`FractureGC.cpp:120-150`); ThermalPropagation contact graph — тепловой, не структурный; `SimLoadShard.bCritical` — classifier data. «Опора удалена → обрушение» не существует beyond Chaos contacts. Island-wake NOT implemented. |
| ARS | ISLAND (render-only OFF) | `ArsContracts.h:112,179` IsDefaultActivationEnabled false; NoCollision; caps 1200 actors/50000 instances; **visual proxy, NEVER physics authority**. ActuatorGrant NONE. |
| SAR | ISLAND (observe-only) | SangiusAdaptiveRuntime; `FArsSarShadowAdapter` (`ArsContracts.h:97-125`) shadow-only proposals (bShadowOnly=true, bApplied=false), actuator denied; SAR_SCHEMA_MATCH=false. |
| AM/SimLoadGovernor | IMPLEMENTED (water caps only) | `SimLoadGovernor.h`: FrameBudgetMs 33.3, CalmP95 28, ladder 0→1(half SPH)→2(quarter+VfxScale telemetry)→3(Overload warning); body metric max(budget, census ≤2000 comps). **Only water caps actuated**; general body governor NOT implemented. |
| SimLoadShard | STUB/ISLAND adoption | classifier Body/Aggregate/Vfx, dust <2cm OR <0.01kg, AggregateMaxParts 64, VfxCap 3000; ledger m_sum=bodies+aggregates+dust. Production wired **only as chip classifier hook** (`MaterialLabSliceBody.cpp:26-49`); FractureGC/SliceRouter adoption deliberately NOT wired (owner decision). |
| WGS | ISLAND | test-only read-only projection harness (`StTerrainWgsNativeReadonlyHarnessTests.cpp`), schema wgs.terralab.projection/1, generator baseline unratified; terrain_step UNSUPPORTED. |
| WMS | BLOCKED/OFF (copper scoped) | `WmsCopperRuntime.cpp:55` cvar ST.Wms.CopperRuntime **default 0**; `:624-630` IsWmsEnabledByConfig = GIsAutomationTesting && cvar≠0 (**test-build only**, #else false); kCopperRootId TT5_Copper + .N lineage; crash-durable storage, canonical JSON 1.1, restore via SpawnCompoundPiece `:1160`. **NOT covered: non-copper, water/SPH, trees/props, menu-load, multibody.** |
| Zone persistence AM-02 | IMPLEMENTED (TerraLab copper scope) | `ZoneStateSubsystem` RecordZoneChange/ForgetZone **0 production callers** (tests + TerraSaveVisual opt-in). Live path: PublishCut ← ZoneBodyPersistence.CommitCut ← SliceRouter.FinishCut; RestoreZoneEx on grove activation (`StTerrainLabTargets.cpp:214,392`). Disk SchemaVersion=2 (`ZoneDisk.cpp:91`, accepts 1\|2, quarantine). FBodyStateContainer (charge/humidity/3T/EM/InjectionJBySource), FZoneBodyRecord Role Source\|Side\|Chip\|Dust\|Tombstone, double MassKg/InternalEnergyJ. Forgetting player-action-only (канон). |
| Navigation after destruction | **MISSING** | 0 navmesh/NavigationSystem; Creature `SetActorLocation(pos+dir*Step)` **unswept → проходит сквозь новые обломки** (inference, labelled). Debris меняет маршруты только для physics-driven игрока, не AI. |
| Terrain deformation | **MISSING** | Production ground = StTerrain heightfield (32m chunks, collision Near only); **no height-edit/carve API**; ALandscape editor-only (`LandscapeAuthorHelper.h:11-16`); voxel room pipeline ISLAND; runtime terrain deformation отсутствует. |

**Что существует после разрушения:** авторитетные тела (halves/convex leaves) с массой/
коллизией/унаследованным T/charge/profile; kerf chips + dust в ledger (масса сохранена);
источник retired (hidden, sim off, NoCollision). **Что сохраняется:** T/charge/humidity/
profile/energy (по mass share); zone cut persisted (copper scope). **Что НЕ сохраняется:**
MagicInjectionJBySource per-source (теряется при fracture), структурный граф (нет),
навигация (нет), persistence вне принятого scope.

---

## 2. Три уровня fidelity

### Уровень 1 — функциональное разрушение ограниченных объектов (TODAY, M-D1)
- Что: cut/shatter зарегистрированных тел (SMC hull / PMC compounds incl. 13-part trees,
  3 minerals TT3-TT5) существующими production-путями (SLICE/GC/voxel fallback).
- Инварианты идентичности: body_id lineage (ParentId/CutOrdinal/Role), source retired не
  respawn; halves/leaves наследуют material/state.
- Масса/энергия/импульс: mass closure 1e-6, kerf = точный остаток (dust never lost),
  energy by mass share + piece ledger; **внешняя работа (каст-инъекция) и диссипация явно**
  (MagicInjectionJBySource, CastHeatLedger); импульс удара по closing speed.
- Число тел: FragmentCap 32, ActiveBodyBudget 350, cascade 8/33ms, room 200 pieces,
  chips ≤26; GC carrier low-poly (27445 shards → PIE hang).
- Коллизии: convex hulls ≤64 verts/part (else bounds-box decimation — проверять по частям).
- WMS поддержка: **только copper TT5 scoped**, experimental OFF; multibody/crash/menu-load
  НЕ верифицированы — не расширять без гейта.
- Навигация: MISSING — debris меняет маршрут игрока (physics), не AI; fail-closed для affordance.
- Persistence: AM-02 zone (copper scope), player-action forgetting; **fail-closed при
  недоступной persistence** (не заявлять сохранность вне scope).
- НЕ «скрывать» разрушенные тела самовольно и НЕ удалять материю (dust в ledger).
- Визуальный LOD отдельно от физического состояния и потерь симуляции.

### Уровень 2 — связные структурные элементы с графом опор (M-D2, L, OWNER)
- Что: SupportGraph поверх identity тел (рёбра «A опирается на B»), capacity=f(material,
  integrity, state), нагрузка=транзитивная масса/число опор; потеря пути к земле ИЛИ
  overload → fall (DEBRIS) → каскад. Авторитетно через Chaos (не SetActorLocation).
- Инварианты: identity элементов, масса/энергия сохранены при фрагментации/падении,
  порядок-независимость (structure_model S6), reset-идентичность (S7).
- Число тел/бюджеты: lab PROPOSED 32 (canon 350 не менять); каскад budget.
- WMS/persistence графа: **только принятый scope**; граф опор — новый канон (OWNER D4).
- Island-wake NOT implemented → выгруженные опоры fail-closed (affordance unavailable).
- Offline-оракул готов: structure_model.py (S1-S10, 6/6 мутаций). UE — отдельный гейт после OWNER.
- **OWNER_RATIFICATION_REQUIRED**: новый игровой канон структурного разрушения, capacity-числа,
  persistence графа. Альтернатива: остаться на уровне 1 (ограниченные объекты) без графа.

### Уровень 3 — масштабируемая сценовая разрушаемость (M-D3, XL, OWNER, later)
- Что: spatial partitioning + sparse active regions + budgets; агрегация debris-bed
  (SimLoadShard Aggregate tier, AggregateMaxParts 64); physical coarsening явно отдельно
  от render LOD; визуальный осколок (ARS/VFX) масса 0, не меняет проходимость.
- Принцип масштабирования (Noita E09): dirty regions (обновлять только меняющееся),
  детерминированный порядок обновления, явная граница частица↔тело; НЕ мощностью.
- Инварианты: масса сохранена при coarsening (AM-03A), идентичность агрегатов, энергия explicit.
- Бюджеты: FrameBudgetMs 33.3, ladder SimLoadGovernor (расширить на general body governor —
  NOT implemented, OWNER); VfxCap 3000 (Niagara feed absent, counters only).
- Cliff cases: cascade 8/33ms, room 200 pieces, GC carrier low-poly, 27445 shards hang,
  >64 verts decimation, unswept AI через debris.
- **Не менять канонические бюджеты без ратификации**; отчётное значение 350 тел
  (WorldRulesData.h:43, CANON §11 «200» устарел — FB-12).
- Performance plan — измерения, не предположения (см. §4). Не начинать до D1/D2 acceptance.

---

## 3. Минимальный лабораторный пример (оригинальная структура)
Оригинальная малая структура из поддержанных элементов (НЕ копия уровня): 2 опоры-колонны
(камень), балка (дерево), плита-перекрытие (камень), 2 парапета (камень). structure_model.py
инициализирует именно её (INITIAL_ELEMENTS, масса 1100 кг).
- **Контроль без воздействия:** scenario_control → 0 изменений (S8).
- **Контролируемое разрушение существующим методом:** термошок плиты (stone) / импульс
  балки; в UE — SLICE/GC production, не новый алгоритм.
- **Изменение проходимости/контактов:** плита fracture → platform закрыт, underpass/beam_top
  открыт; каскад (балка) → underpass заблокирован обломками (S2, routes_after_*).
- **Независимость cast order/material:** cascade vs reverse → идентичный hash (S6);
  wood термошок resist (material negative control).
- **Безопасный reset:** побитовое восстановление identity/mass/state (S7).
- **Negative controls:** визуальный эффект без изменения проходимости (S3/M2); дублирование
  массы (S4/M3); ложная сохранность (S1/M1); dangling supports (S5/M4); stale navigation
  (MISSING — AI unswept, зафиксировать как gap, не заявлять решённым).
- **Многотельная WMS — только после фактического принятого гейта**; persistence разрушений
  не предполагать вне copper/zone scope.

Оракулы модели (выполнены): S1 масса, S2 маршрут, S3 visual-only, S4 no duplication,
S5 dangling, S6 order, S7 reset, S8 control, S9 энергия explicit, S10 budget.
**10/10 PASS, 6/6 мутаций обнаружены, воспроизводимо.** Масса 1100→1100 кг (cascade),
тел 10≤32. Энергия: injection 50000 J/cast, fracture work 30%, dissipation 70% (PROPOSED,
явно в ledger; **не тепловой двигатель**).

---

## 4. Performance plan (целевое железо RTX 3060 Laptop 6 GB, i5 10gen, RAM 32 GB)
**Никаких заявлений о FPS/latency без UE-замеров.** План измерений (отдельный гейт, lease):
- Budget масштабирования: canon 350 тел / 33.3 мс (30 FPS, LOG-47); докладанные замеры
  (SIM-LOAD §1, dev-машина НЕ RTX3060): покой p50 16.667/p95 17.412; 200 тел p50 20.456/
  p95 24.994/max 34.9 → headroom ~12.8 (p50)/8.3 (p95) мс. **Повторить на целевом RTX3060
  в Standalone** (HUMAN-QUEUE фаза E решение владельца об оптимизации 200 тел).
- Cost per active piece/contact/update: измерить CPU (Chaos sim/contact graph PreSolve),
  GPU (render fragments/Instanced), memory (bodies/ledger). Граф контактов O(пары)
  MaxCachedPairs 1000; fracture cascade per-world window 8/33ms.
- Sparse active regions: SimLod Near 5000uu/Medium 15000uu (tick 0.5s)/Far (1 game-hour);
  importance wake 10s; обновлять только активное (Noita dirty-rect принцип).
- Physical coarsening vs render representation: SimLoadShard Aggregate (debris-bed) ≠
  ARS visual LOD; coarsening сохраняет массу, render LOD не меняет физику.
- CPU/GPU/memory раздельно; potential cliff cases: 27445 shards hang, >64 verts decimation,
  cascade overflow, unswept AI, GC carrier high-poly.
- **Не менять канонические бюджеты без ратификации**; отчётное значение уточнить по коду
  (350, WorldRulesData.h:43) и канону (LOG-47), не по устаревшему §11 «200».

---

## 5. Что НЕ делать
- Не выдавать ARS visual proxy за физическое тело; визуальный осколок масса 0.
- Не «скрывать» разрушенные тела и не удалять материю самовольно (dust в ledger).
- Не копировать GeoMod algorithms/уровни/визуал/оружие; не реконструировать stress-graph internals.
- Не расширять WMS scoped (copper TT5) на группы/crash/menu-load без гейта.
- Не заявлять runtime terrain deformation (MISSING); voxel room pipeline ISLAND.
- Не заявлять navigation solved (AI unswept сквозь debris — gap).
- Не менять канон-бюджеты/числа без OWNER; не заявлять FPS без замеров.
- Структурный граф (D2) и сценовая разрушаемость (D3) — OWNER_RATIFICATION, не self-accept.
