# CONTRACT-DELTA.md — RD-3 (delta к RD-1/RD-2 candidate, READ-ONLY PROPOSAL)

Канонические контракты не изменяются; production/AM/SPH/WMS/ARS/SAR не трогались.
Продолжение `../STRUCTURAL-MATTER-RD-2/CONTRACT-DELTA.md`.

## 1. Дельта по полям/владельцам/версиям

| Слой | Поле/событие (proposal) | Владелец | Единицы | Версия | Инвариант/ошибка |
|---|---|---|---|---|---|
| WGS | `recipe_id`, `region_id`, stable `bond_id`/`face_id`, `material_orientation`, `boundary_conditions[]`, `initial_notch` (рецепт, не prefracture вручную) | WGS recipe / AM state | SI | `wgs.structural.recipe.v2` | recipe не меняется при разрушении; неизвестная версия fail-closed |
| SPF/AM (fracture law) | `fracture_model` ∈ {`bond_critical_stretch`, `phasefield_AT2`, `cohesive_zone`}, `Gc_target_Jm2`, `Gc_used_Jm2`, `ell_internal_m`, `horizon_m`, `A_plane_m2`, `A_actual_est_m2`, `G_f_nominal`, `G_f_actual`, `peak_nominal_Pa`, `lefm_reference` (`G_per_eps2`, `sigma_nominal_c`), `converged_steps/total`, `drift_rel`, `irreversibility_clips` | SPF law / AM solver | J/m², m, Pa | `spf.fracture.law.v2` | `A_plane=ligament*t` — одна плоскость; `G_f_nominal=E_new/A_plane`; `A_actual` отдельно; `Gc_used` и `ell` обязательны и одинаковы training/holdout; `Gc_target` — синтетическая цель, не универсальная |
| AM adaptation | `active_rest_state`, residual moments (`mass/com/L/I/cov/T_mean/T_var/damage/plastic/lineage`), `recon_error_bounds`, `storage_bytes_est`, `cycles`, `no_healing` | AM | SI, bytes | `am.adaptive.v2` | масса/COM/p/L/H/damage/plastic/IDs/topology; microstate НЕ точно восстановим; только bounds; heap-монотонен; запрет healing |
| AM collapse/contact | `support_set` (pin/roller), `removed_support_id`, `gravity_m_s2`, `ground_y_m`, `restitution_e`, `contact_diss_J`, `support_reactions_N`, `PE_gravity_J`, `E_frac_broken_J`, `collapse_metrics` | AM/UE contact | SI | `am.collapse.v1` | без скриптового обрушения; отрицательный контроль устойчив; реакции/вес согласованы в среднем; контакт импульсный (реституция) |
| WMS | structural provider не принят; текущий scope TT5 Copper; для будущего: `entity_id`, `revision`, `tx_id`, `base_revision`, `lineage`, `tombstone`, `active_rest_state`, damage history, quiescent fixed-step boundary | WMS | canonical bytes/SHA-256 | `wms.structural.provider.v1` proposed | BLOCKED_PROVIDER_ABSENT; tombstone не воскрешается; AM/SPH/water вне scope |
| ARS | render-only snapshot/invalidation (`entity_id`, `generation`, `visual_revision`, `bounds_cm`, `material_state_tag`); default OFF; NoCollision | ARS | cm/deg | proposed | visual не авторитет; stale token rejected |
| SAR | observe-only telemetry (`dof`, `bonds`, `G_f_nominal`, `drift_rel`, `step_ms`, `memory_bytes`, `converged`, `gpu_estimate_label`) | SAR | MB/ms только поддерживаемые | SPF-SAR-2.1 pin | actuator NONE; не пишет caps/thresholds; `SAR_SCHEMA_MATCH=false` |
| SPH boundary | `solid_particle_ids`, `wetted_area_cm2`, `heat_exchange_W`, `freeze_thaw_ledger`; AM/SPH bridge **BLOCKED** | AM/SPH | cm, kg, J, K | proposal | PROPERTY_SOURCE_SPLIT открыт; water phase contract не утверждён; stepping OFF |

## 2. Тест-векторы/ошибки (delta)

- Уже проверено RD-3: **M13** неверная площадь (double/half A_plane) ловится; **M14**
  скрытая подгонка (другие Gc/ℓ на holdout) ловится oracle идентичности; **M15** потеря/
  двойной учёт интерфейсной энергии ловится; **M16** healing ловится; **M17** нарушение
  импульса ловится; **M18** ложный stable control (collapse как stable) ловится; core
  SI-векторы детерминированы (3/3 state_hash совпадают).
- Типизированные ошибки (proposal): `UNSUPPORTED_VERSION`, `SYNTHETIC_MATERIAL_IN_PRODUCTION`,
  `PROPERTY_SOURCE_SPLIT`, `PEAK_LEFM_MISMATCH`, `GF_TARGET_MISMATCH`, `NOT_CONVERGED`,
  `HIDDEN_RETUNING`, `WRONG_CRACK_AREA`, `MASS_MISMATCH`, `ENERGY_LEDGER_VIOLATION`,
  `MOMENTUM_VIOLATION`, `HEALING_FORBIDDEN`, `FALSE_STABLE_CONTROL`, `WMS_PROVIDER_ABSENT`,
  `AM_SPH_BRIDGE_BLOCKED`, `SAR_ACTUATOR_DENIED`.
- **Проверка потери опоры для Codex (без UE)**: `results/D3_support_loss_collapse.json`
  (динамическая рама/гравитация/контакт) + `CODEX-HANDOFF.md` §UE; lease/разрешение
  владельца требуется; UE/native/RHI NOT_RUN.
