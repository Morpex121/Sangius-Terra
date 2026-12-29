# UCT-CORE · SPEC (Universal Conservative Transfer Core)

Переносимое C++20 ядро (header-only, без зависимостей): `SOURCE/uct.hpp`.
Адаптеры-контракты: `SOURCE/uct_adapters.hpp` (AM, SMS, WMS, SPH, PHASE, FRACTURE).

## Модель состояния (`uct::State`)
mass_kg, composition (species→mass), com_m, momentum_kgms, angular_momentum_kgm2s (об origin),
inertia_kgm2 (о com), internal_energy_J, charge_C, temperature_K, volume_m3, owner_id, state_id.

Производные (`derive`): v_cm = P/m; ω = I⁺(L − r_cm×P) (псевдообращение через собственное
разложение; вырожденный тензор — стержень/точка — допускается, если спин в нуль-пространстве = 0).

## Операторы
- `split(parent, specs, policy, tol)` — разделение на N частей (weights, com, inertia).
- `merge(parts, policy, tol)` — объединение (параллельная ось, диссипация относительной KE).
- `split_by_mass_points(...)` — точное разделение по реальной подгеометрии (ΣI_i + J ≡ I).
- `transfer_ownership(from, to, code)` — атомарный перенос владения (источник опустошается).
- `apply_exchange(state, ex, ledger, code)` — явный внешний источник/сток + леджер.
- `audit(parent, children)` — дефекты mass/momentum/charge/angular/energy/... (относительные).
- `rigid_field_defect(parent, children)` — соответствие поля скоростей жёсткому полю родителя.

## Политики
- `Strict` — любой дефект > tol → отказ (атомарный, состояние не меняется).
- `AllowEnergyChannel` — угловой момент решается поправкой ω (если A = ΣI_i + J невырожден);
  дефект кинетической энергии ΔKE уходит в/из внутренней энергии (явный канал, U ≥ 0).
- `AllowCenterRelax` — центры детей не обязаны воспроизводить com родителя (смена привязки).

## Математическая граница (не обещаем невозможного)
Для произвольных дочерних тензоров инерции одновременно сохранить L, KE и заданные I_i нельзя:
KE_children = ½ωᵀ(ΣI_i + J)ω, L_children = r_cm×P + (ΣI_i + J)ω. Если ΣI_i + J ≠ I_parent,
то либо L, либо KE (либо оба) не совпадут. Ядро: (1) при Strict — отказ
`angular_momentum_incompatible` / `kinetic_energy_incompatible`; (2) при AllowEnergyChannel —
L сохраняется точно поправкой ω, а дефект KE передаётся во внутреннюю энергию с записью канала;
при недостатке U — отказ `insufficient_internal_energy`.

## Тесты (`TESTS/`)
- `uct_tests.cpp` — 60 проверок: аналитика, негативные, 1000 случайных разбиений, 1000
  произвольных (несогласованных) геометрий, 200 циклов split/merge, перестановки, детерминизм,
  владение, обмен, тайминг.
- `uct_adapters_test.cpp` — 17 проверок адаптеров.
- `mutation_test.py` — 14 мутантов.

## Результаты
`RESULTS/uct_results.json`, `RESULTS/uct_adapters_results.json`, `RESULTS/mutation.json`.
