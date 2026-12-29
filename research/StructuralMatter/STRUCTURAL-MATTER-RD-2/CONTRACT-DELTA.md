# CONTRACT-DELTA.md — Gate F: delta к STRUCTURAL-MATTER-CONTRACT-CANDIDATE (RD-1)

READ-ONLY PROPOSAL. Канонические контракты не изменяются; WMS/ARS/SAR/SPF/SPH-код не
трогался. Учитывает текущий scope WMS **TT5 Copper**, PROPERTY_SOURCE_SPLIT
(`MakeWaterProfile` vs `materials.csv`) и AM/SPH stepping OFF. Все поля ниже — предлагаемый
delta к `../STRUCTURAL-MATTER-RD-1/STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md`.

## 1. Поля / владельцы / authority (delta)

| Слой | Поле / событие (proposal) | Владелец / authority | Единицы | Версия | Инвариант / ошибка |
|---|---|---|---|---|---|
| WGS | `recipe_id`, `region_id` (stable), `material_id` (или `synthetic:S_*`), `topology_edges[]` с stable bond_id, `material_orientation` (axis + anisotropy ratio), `boundary_conditions[]` | WGS генерирует рецепт; изменённое состояние — не WGS | SI; orientation unit vector | `wgs.structural.recipe.v1` | запрет ручного prefracture; при несовместимости версии — fail-closed `UNSUPPORTED_RECIPE` |
| SPF/AM | `stress_tensor`, `strain_tensor`, `damage_scalar`/`damage_tensor`, `plastic_strain`, `fracture_energy_dissipated_J`, `fracture_energy_target_J`, `process_zone_length_m`, `fracture_law_id` (bond-critical-stretch vs crack-band vs cohesive), `horizon_m`, `internal_length_scale_m` | SPF — допустимость законов; AM — локальный решатель | Pa, безразм., J, m | `spf.structural.law.v1` | закон обязан объявлять `internal_length_scale`; mixed-resolution — явный отказ или заявленная ошибка; запрет молчаливого изменения `G_c`/`σ0` между сетками |
| AM phase | `enthalpy_J`, `temperature_K`, `phase` (solid/liquid/gas), `liquid_fraction`, `latent_heat_remaining_J`, `heat_source_ledger_J`, `synthetic_material_flag=true` | AM владеет фазовым состоянием; канон воды — отдельно | J, K, доля | `am.phase.reference.v1` | `H(T)` с плато; `Q_in=ΔH`; масса/импульс сохраняются; AM/SPH bridge **BLOCKED** до утверждения канонического контракта; свойства воды не дублировать из MakeWaterProfile |
| WMS | `entity_id` (stable), `revision`, `tx_id`, `base_revision`, `parents[]/children[]`, `lineage`, `tombstone`, `active_rest_state` (`active|rest` + residual moments), `damage_history` (monotone), `plastic_state`, `residual_bounds`, `quiescent_fixed_step_boundary` | WMS — durable/ревизии/tombstone; AM — физика | canonical UTF-8/SHA-256; revision int64 | `wms.structural.provider.v1` (proposed; вне текущего TT5 Copper) | атомарность split/merge/break/refine; CAS base_revision; tombstone не воскрешается; water/structural provider отсутствует — BLOCKED; `active_rest` состояние переносится только на quiescent boundary |
| ARS | `entity_id`, `generation`, `visual_revision`, `bounds_cm`, `material_state_tag`, `level_of_detail`, `tombstone` | ARS render-only, default OFF, NoCollision | cm/deg | `ars.structural.snapshot.v1` (proposed; ARS-контракт не в master) | visual никогда не меняет физику/ID/массу; stale token отвергается; tombstone постоянный |
| SAR | read-only telemetry: `dof`, `bonds`, `elements`, `step_ms`, `memory_bytes`, `dropped_steps`, `surface_correction_applied`, `horizon_ratio` | SAR observe-only, actuator NONE | MB/ms (только поддерживаемые измерения) | SAR-SPF-2.1 pin (без изменений) | SAR не пишет caps/CFL/thresholds; `SAR_SCHEMA_MATCH=false` остаётся; предложения бюджета только через существующий SimLoadGovernor |
| SPH boundary | `solid_particle_ids`, `wetted_area_cm2`, `heat_exchange_W`, `phase_state_ref`, `freeze_thaw_ledger` | AM/SPH (`URuneShallowWaterSubsystem`/FCore); SPH stepping OFF | cm, kg, J, K | `am.sph.structural_boundary.v1` (proposal) | масса/энтальпия/латент не дублируются; смешанные разрешения/CFL/REST открытые блокеры; production stepping не включается |

## 2. События и порядок (delta)

1. `WGS.recipe -> AM.stage`: стабильные ID/связи/ориентация/BC; `synthetic:S_STRUCT_DAMAGE`
   и `S_PHASE` явно запрещены в production-каталоге MaterialId (только research).
2. `SPF.validate`: проверка конститутивной области, `ε_c>ε_0` (crack-band),
   `internal_length_scale`/`horizon` заявлены, `G_c>0`, mass/energy positive; иначе typed error.
3. `AM.step`: surface-corrected PD / FEM damage / phase; каждое изменение damage/plastic
   пишется в ledger; численная ошибка (drift) отделена от физической диссипации.
4. `AM.adaptation`: coarsen/refine/active-rest меняет представление, сохраняя mass/COM/p/L/
   H/damage/plastic/ID/topology в bounds; `auto-refine` при достижении остаточной прочности;
   запрет численного самовосстановления прочности без физического механизма.
5. `WMS.commit`: одна операция = одна ревизия; `tx_id`/`base_revision`; tombstone;
   `active_rest` пишется только на квиесцентной границе; structural provider вне TT5 Copper
   → `BLOCKED_PROVIDER_ABSENT`.
6. `ARS.publish` (read-only invalidate) → `SAR.telemetry` (read-only) → никаких actuator
   команд в физику.

## 3. Ошибки / отказоустойчивость / миграция

- Типизированные ошибки: `UNSUPPORTED_VERSION`, `UNSUPPORTED_MATERIAL_ID` (synthetic в
  production), `PROPERTY_SOURCE_SPLIT`, `INVALID_SOFTENING_PARAMS` (ε_c≤ε_0), `MASS_MISMATCH`,
  `ENERGY_LEDGER_VIOLATION`, `MOMENTUM_VIOLATION`, `DAMAGE_HEALING_FORBIDDEN`,
  `HORIZON_SCALE_UNSUPPORTED`, `BOUNDARY_DOMINATED_FAILURE`, `WMS_PROVIDER_ABSENT`,
  `STALE_REVISION`, `TOMBSTONE_RESURRECTION`, `SAR_ACTUATOR_DENIED`.
- Rollback: черновик AM-операции отбрасывается до commit; WMS — атомарный HEAD/receipt;
  активные FCore не сериализуются; tombstone не откатывается.
- Миграция: v1 поля только добавляются; неизвестные поля → fail-closed; `synthetic:*`
  не мигрирует в каталог; PROPERTY_SOURCE_SPLIT должен быть закрыт до любого water/phase
  bridge; WMS TT5 Copper provider не расширяется без owner-решения.

## 4. Тест-векторы (delta, offline проверенные + будущие)

- Уже проверены RD-2: масса/энергия/импульс адаптации (50 циклов, ≤1e-12); двойная масса
  интерфейса (M7) ловится; momentum-нарушение на интерфейсе (M11) ловится; latent heat
  (F1/F2, M10) ловится; damage healing (M9) ловится; surface correction ×2 (M12) ловится;
  G_f калибровка ×4 (M6) ловится; Kirsch/no-hole статика (D1); первая трещина у полости
  после volume correction (D2).
- Будущие контрактные векторы: WMS `tx_id` replay/conflict/stale/tombstone; ARS stale
  generation/visual_revision; SAR observe-only telemetry (без actuator); SPH boundary
  heat/phase без двойного счёта; `G_c`/peak load сходимость (открытая FAIL-цель Gate B).
- **Проверка потери опоры для Codex (НЕ запускать UE)**: использовать `results/gate_C3.json`
  (реакции/момент, удаление опоры, negative control, каскад) + `CODEX-HANDOFF.md` §первый
  UE-эксперимент; требуется lease/разрешение владельца; сейчас UE/native/RHI NOT_RUN.
