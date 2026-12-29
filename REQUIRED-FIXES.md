# REQUIRED-FIXES · OPUS-ARCHITECTURE-CONVERGENCE-RD-1

Каждый пункт: где, что, почему, как исправлено, тесты, риск.

## FIX-1 · UCT-X1 — `apply_exchange` отвергает тела без `composition` (БЛОКИРУЮЩИЙ)
- **Где**: `UCT-CORE/SOURCE/uct.hpp`, `apply_exchange()`, строки ~858–863.
- **Симптом**: `am_to_state`/`sph_to_state`/`sms_to_state`/`wms_*` не заполняют `composition`;
  `validate()` это разрешает, а `apply_exchange` возвращает `exchange_composition_mismatch`.
  Любой обмен массой/энергией для таких тел невозможен.
- **Исправление**: проверка массы состава выполняется только если `composition` непуста.
  Файл: `FIXES/uct.hpp`, патч: `FIXES/uct-exposure.patch`.
- **Тесты**: `TESTS/uct_fix_tests.cpp` (8/8): AM-тело, SPH-частица, состав отслеживается —
  проверка остаётся; частичный состав на неотслеживаемом теле отвергается; атомарность.
- **Регрессия**: оригинальные 60/60 и 17/17 на исправленном заголовке.
- **Риск**: низкий. Семантика: «состав не отслеживается» теперь единообразна в `validate` и `apply_exchange`.

## FIX-2 · THERMO-X1 — нулевая масса принимается
- **Где**: `THERMO/SOURCE/thermo_cycle.hpp`, `step()`.
- **Симптом**: `step(p, {0,0,0,300}, ...)` → `ok=true`, T=293.15, поршень движется.
- **Исправление**: `if (!(mt > 0.0)) return refuse("zero_mass");` — `FIXES/thermo_cycle.hpp`.
- **Тесты**: `thermo/DEFECT_X1_zero_mass_must_be_refused` (в `PROTOTYPES/thermo_em_audit.cpp`).
- **Регрессия**: 45/45.
- **Риск**: низкий.

## FIX-3 · EM-X1 — жёсткий контур даёт NaN
- **Где**: `ELECTROMAGNETIC-CORE/SOURCE/em_core.hpp`, `loop_step()` (явный RK4).
- **Симптом**: `R=1, L=1e-6, dt=5e-5` → `I=-nan, x=-nan`. Порог устойчивости RK4 ~2.8·L/R.
- **Исправление**: внутренний подшаг `dt_sub ≤ 0.5·L/R` (API не меняется) — `FIXES/em_core.hpp`.
- **Тесты**: `em/DEFECT_X1_stiff_loop_must_stay_finite`, `em/stiff_loop_accuracy`
  (ошибка < 1e-3 от эталона); `em/rk4_fourth_order`.
- **Регрессия**: 41/41.
- **Риск**: низкий (стоимость растёт только при жёстких параметрах).

## FIX-4 · Допуски с абсолютным полом 1.0 для малых тел (НЕ блокирует, но важно)
- **Где**: `uct::rel()`, `validate()`, `audit()` — `floor_scale = max(1.0, |величина|)`.
- **Симптом**: тело 1e-6 кг с ошибкой массы 1e-9 кг (0.1 %) проходит `validate()`.
- **Что делать**: масштаб брать из объекта (`mass_kg`, `|U|`, `|P|`), либо явно задавать
  характерный масштаб сцены. До исправления — не использовать UCT-допуски для частиц SPH.
- **Тест**: `uct/tiny_body_absolute_floor_passes` (документирует поведение).

## FIX-5 · Потеря заряда при SPH-представлении
- **Где**: `uct_adapters.hpp`, `sph_to_state` (charge не переносится).
- **Симптом**: `body → SPH → body` теряет заряд (проверено `scenD/sph_representation_loses_charge`).
- **Что делать**: запретить SPH-переход для заряженных тел или добавить канал переноса заряда.

## FIX-6 · COMPOSITION-RD-1: отсутствуют сценарии B, D, E
- **Где**: `COMPOSITION-RD-1/SOURCE/composition.hpp`.
- **Симптом**: нет разрушения (split), нет смены представления, нет save/load.
- **Что делать**: взять `PROTOTYPES/scene_ops.hpp` (27/27): `destroy`, `roundtrip_am`,
  `save_world/restore_world`. Не переписывать оригинал Haiku.

## FIX-7 · Отсутствует политика восстановления после отказа кадра
- **Где**: `composition.hpp`, `world_frame` (при `thermo_stuck` кадр не применён, но нет
  политики «вернуть состояние в окно»).
- **Что делать**: на уровне мира — либо откат к последнему снапшоту (FIX-6), либо явное
  правило «заморозить подсистему и сообщить».

## FIX-8 · Нет оценки накопленной ошибки (не дефект, а пробел)
- **Где**: `ANALYTIC-ADVANCE`, `COMPOSITION`.
- **Что делать**: `error_accum` на подсистему (ORIGINAL-IDEAS I-2), `error_bound` для
  полуаналитических операторов (сейчас `error_bound = 0`).

## Порядок применения
FIX-1 → FIX-2 → FIX-3 → (регрессия всех пакетов) → FIX-4/FIX-5 → FIX-6 → FIX-7 → FIX-8.
