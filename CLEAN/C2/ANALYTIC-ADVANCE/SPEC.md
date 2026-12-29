# ANALYTIC-ADVANCE · SPEC

Универсальный механизм аналитического/полуаналитического продвижения независимых или слабо
связанных физических процессов. `SOURCE/analytic_advance.hpp` (C++20, header-only).

## Интерфейс оператора (concept)
- `admissible(state, tol, why)` — область применимости.
- `max_horizon(state, tol)` — максимальный горизонт при заданной ошибке.
- `wake_time(state)` — момент выхода из области применимости (INF = никогда).
- `apply(state, dt)` — точное (или контролируемое) решение на dt.
- `error_bound(before, dt)` — оценка ошибки (0 для точных решений).
- `conservation_drift(before, after)` — дрейф сохраняемой величины.

## Диспетчер `advance(op, state, dt_world, tol, interrupt)`
1. Проверка dt/tol и `interrupt()` (внешнее событие → отказ, состояние не меняется).
2. `admissible` → при отказе `applied=false`, состояние не меняется.
3. `dt = min(dt_world, max_horizon, wake_time)`.
4. `apply(dt)`; возврат `StepReport{applied, dt_world, dt_advanced, error_bound,
   conserved_drift, woke, interrupted, reason}`.
5. **Причинность**: `dt_advanced <= dt_world` всегда; мировое время не ускоряется.

## Операторы
| оператор | ОДУ | сохраняется | ошибка |
|---|---|---|---|
| ViscousFilm | dv/dt=−γv, dx/dt=v | KE→U (внутренняя) | 0 (точно) |
| NewtonCooling | dT/dt=−k(T−T_env) | U + heat_to_env | 0 |
| TwoBodyHeat | dT1/dt=−k(T1−T2)/C1 и т.д. | C1T1+C2T2 | 0 |
| TwoCompartmentDiffusion | dm1/dt=−k(m1−m2) | m1+m2 | 0 |
| MaxwellRelaxation | dσ/dt=−σ/τ | — (диссипация) | 0 |
| RCDischarge | dV/dt=−V/(RC) | ½CV² + dissipated | 0 |
| DampedOscillator | x''+2ζω0x'+ω0²x=0 (ζ<1) | — | 0 |

## Различение типов
- **Вычислительная оптимизация** — точное решение, тот же результат, что у численного интегрирования
  при том же мировом времени (тест: analytic == 600 шагов по 1/60 с, ошибка < 1e-12).
- **Физическое приближение** — контролируемая ошибка (error_bound), допустимость по tol.
- **Игровое изменение скорости времени** — НЕ поддерживается: `advance` не может продвинуть
  больше, чем dt_world (проверено тестом `causality/dt_advanced_never_exceeds_world_dt`).

## Композиция
- Независимые операторы коммутируют (тест: cooling + diffusion, разница < 1e-15).
- Связанные (viscous + cooling через общую внутреннюю энергию) НЕ коммутируют: порядок даёт
  разницу dT (тест `composition/order_matters_for_coupled_operators`).

## Тесты
`TESTS/analytic_tests.cpp` — 30 проверок; `RESULTS/analytic_results.json`.
