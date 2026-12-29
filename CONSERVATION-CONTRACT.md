# CONSERVATION-CONTRACT · OPUS-ARCHITECTURE-CONVERGENCE-RD-1

Минимальный общий контракт сохранения для production-интеграции (Gate B).
Основан на проверенных пакетах UCT-CORE (60/60 + 17/17 + адверсариальные 42/42),
COMPOSITION-RD-1 (35/35) и моих пробниках.

## 1. Одна структура состояния на весь мир

```
uct::State {
  mass_kg, composition[], com_m, momentum_kgms, angular_momentum_kgm2s (об origin),
  inertia_kgm2 (об com), internal_energy_J, charge_C, temperature_K, volume_m3,
  owner_id, state_id
}
```
`uct::Derived{velocity, omega, kinetic_orbital, kinetic_spin, kinetic}` — производные, не хранятся.
`E_system = internal_energy_J + kinetic_orbital + kinetic_spin`.

## 2. Законы, которые обязаны выполняться после КАЖДОЙ операции

| величина | операция | допуск (относительный, с полом 1.0) |
|---|---|---|
| масса | split / merge / exchange / transfer | 1e-9 |
| состав (по видам) | split / merge / exchange | 1e-9 |
| центр масс | split | 1e-9 (иначе только `AllowCenterRelax`) |
| импульс P | split / merge / exchange | 1e-9 |
| момент L (об origin) | split / merge / exchange (импульс в точке `point_m`) | 1e-9 |
| тензор инерции: Σ I_i + J == I_parent | split_by_mass_points | 1e-9 |
| заряд | split / merge / exchange | 1e-9 |
| энергия U+KE | split / merge (через `Policy::AllowEnergyChannel`) | 1e-9 |
| внутренняя энергия | exchange (может уходить в минус → отказ) | — |

**Тождество split**: `Σ U_i = U_parent − ΔKE`, `ΔKE = KE_children − KE_parent`, `ΔKE` — явный
канал (`SplitResult::energy_channel_J`). `AllowEnergyChannel` НЕ создаёт энергию: он переносит
дефект кинетической энергии во внутреннюю. Физическая допустимость: `U_parent − ΔKE ≥ 0`, иначе
отказ `insufficient_internal_energy`.
**Тождество merge**: `ΔKE = KE_parts − KE_merged ≥ 0` идёт во внутреннюю (`merge.energy_dissipated_J`);
отрицательная диссипация → отказ `merge_negative_dissipation`.

## 3. Жёсткое поле скоростей (проверено < 1e-12)
Дети получают `P_i = m_i (v_cm + ω × d_i)`, `L_i = r_i × P_i + I_i ω`. Это отличает корректный
сплит от «масштабирования полей по весу» (паттерн D-001). В production обязателен
`uct::rigid_field_defect()` в приёмочных тестах — он ловит нарушение даже когда суммы совпадают.

## 4. Вырожденная инерция и псевдообращение
- `derive()` использует собственное разложение `I`; направление с нулевым моментом инерции
  допустимо только при нулевой проекции `L` на него, иначе `spin_angular_momentum_without_inertia`.
- `split` при необходимости корректирует ω: `A = ΣI_i + J`, `dω = A⁺ (L − Σ L_i)`;
  сингулярный `A` с ненулевой проекцией дефекта → отказ `inertia_singular`.
- Проверено: стержень (I = diag(0, I1, I2)) — спин вдоль нулевой оси не представим и отвергается;
  спин вдоль ненулевой оси проходит; `split_by_mass_points` сохраняет энергию и для стержня.
- **Псевдообращение** `pseudo_inverse_sym(A, rel_tol, out, residual, rank)` — порог `1e-12·max|λ|`;
  ранг и невязка возвращаются вызывающему, дефект L проверяется отдельно.

## 5. Допуски: важное ограничение (найдено аудитом)
`uct::rel(a,b,floor_scale)` и `validate()` используют `max(1.0, |величина|)` как масштаб.
Следствие: для тел массой < 1 кг (частицы SPH, капли, осколки) допуск становится **абсолютным**
(1e-9 кг, 1e-9 Дж). Квантифицировано: тело 1e-6 кг с ошибкой массы 1e-9 кг (0.1 %) проходит
`validate()`. Для production:
- для величин < 1 ввести масштаб из характерного значения объекта (`mass_kg`, `|U|`, `|P|`), а не 1.0;
- либо считать допуск в единицах минимального представимого объекта сцены (например, 1e-6 кг).
Это НЕ блокирует интеграцию, но должно быть исправлено до использования на частицах SPH.

## 6. Владение и атомарность
- `Holder{valid, owner, state}`, `transfer_ownership(from, to, code)` — источник опустошается в той
  же операции; цель занята → `target_occupied`; пустой источник → `source_empty`; self → отказ.
- `apply_exchange` атомарен: при любом отказе состояние не меняется (проверено по хэшу).
- `split`/`merge` возвращают `ok=false` + `code`; при отказе `children`/`merged` не используются.

## 7. Минимальный безопасный production-интерфейс (без избыточной абстракции)

| подсистема | интерфейс | обязательные инварианты |
|---|---|---|
| AM (масса/энтальпия) | `am_to_state` / `am_from_state` | масса, U; `composition` НЕ заполняется → см. UCT-X1 |
| SMS (структура) | `sms_to_state` / `sms_from_state` | масса, I, P, L; заряд только при `has_charge` |
| WMS (вода/мир) | `wms_split_off(owner_state, mass, com, inertia, ...)` | масса уходит из владельца атомарно |
| SPH | `sph_to_state`, `sph_coarse_grain` | точка: I=0, спин=0; заряд НЕ переносится (см. §8) |
| фазовый переход | `phase_change(donor, receiver, {m, L, heat_from_donor}, ledger, code)` | масса/заряд/импульс/момент переносятся явно; скрытая теплота — явный Exchange; при нехватке U — отказ |
| разрушение | `fracture_planar(parent, halves, policy)` | заряд не удваивается (D-001) |
| внешние источники | `apply_exchange(state, ex, ledger, code)` | `Ledger` копит in/out по массе/заряду/энергии/импульсу/моменту |

**Обязательные к вызову после адаптеров**: `validate(state)`; для приёмочных тестов —
`rigid_field_defect`, `audit(parent, children)`.

## 8. Что теряется при смене представления (найдено аудитом)
- SPH-частица не несёт заряд (`charge_C = 0` всегда) → переход `body → SPH → body` теряет заряд.
- `sph_to_state` переносит `internal_energy_J` и `temperature_K`, но не `composition` и не `volume`.
- Проверено в `TESTS/scene_ops_tests.cpp` (`scenD/*`): масса/импульс/энергия сохраняются,
  заряд теряется — это должно быть явным правилом (запрет перехода для заряженных тел или
  отдельный канал переноса заряда).

## 9. Обязательные исправления до production
1. UCT-X1 (`apply_exchange` + пустая `composition`) — `FIXES/uct.hpp`.
2. THERMO-X1 (нулевая масса) — `FIXES/thermo_cycle.hpp`.
3. EM-X1 (жёсткий контур) — `FIXES/em_core.hpp`.
4. Масштаб допусков для малых тел (§5).
5. Явное правило потери заряда при SPH-представлении (§8).
