# ANALYTIC-ADVANCE · INTEGRATION

1. Подключение: `#include "analytic_advance.hpp"`.
2. Паттерн использования в цикле симуляции:
   ```
   StepReport r = aa::advance(op, state, dt_world, tol, [&]{ return external_event_pending(); });
   if (r.applied) {
       dt_world -= r.dt_advanced;
       if (r.woke) { /* пересмотреть допустимость, переключиться на численный шаг */ }
   }
   // остаток dt_world (если r.applied == false или dt_advanced < dt_world) — численно
   ```
3. Для SPH-плёнки (slowmode2): `ViscousFilm{gamma=3ν/H², v_cutoff=3·v_micro}`; сдвиг позиции уже
   входит в `apply` (x,y), внутренняя энергия получает диссипацию.
4. Для охлаждения тел: `NewtonCooling` с `T_min/T_max` = фазовые границы материала.
5. Для теплообмена между телами: `TwoBodyHeat` с C = m·c.
6. Не использовать для процессов с внешними силами/источниками без interrupt-предиката.
7. Гейт допустимости — обязателен; `admissible=false` → численный шаг.
