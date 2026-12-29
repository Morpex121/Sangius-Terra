# UCT-CORE · INTEGRATION

## Точки входа
- `#include "uct.hpp"` — ядро (header-only, C++20).
- `#include "uct_adapters.hpp"` — адаптеры (AM, SMS, WMS, SPH, PHASE, FRACTURE).

## Порядок интеграции (без изменений production)
1. AM: `am_to_state` / `am_from_state` — прямая замена ручному копированию полей при split/merge.
   Проверять `validate(state)` перед использованием.
2. SMS: `sms_to_state` (заряд опционален: `has_charge`).
3. WMS: `wms_split_off` — отделение массы от владельца с переводом новому owner; проверять
   `accept_transfer`.
4. SPH: `sph_to_state` для частиц; `sph_coarse_grain` — усреднение (диссипация относительной KE
   уходит в U). Для SPH-частиц I=0 и L = r×P (спин = 0).
5. PHASE: `phase_change(donor, receiver, {m, L, heat_from_donor}, ledger, code)` — масса, заряд,
   импульс, момент и латентное тепло переносятся явно; при нехватке U — атомарный отказ.
6. FRACTURE: `fracture_planar(parent, halves, policy)` — исправляет D-001 (заряд не удваивается).

## Правила вызова
- Всегда проверять `result.ok` и `result.code`; при `ok=false` состояние не изменено.
- Использовать `Policy::Strict` по умолчанию; `AllowEnergyChannel` — только когда допустима
  диссипация/подкачка внутренней энергии (и записывать канал в леджер).
- `audit(parent, children)` — обязательная проверка после любого преобразования в тестах/CI.
- `rigid_field_defect` — проверка кинематической согласованности (не только сумм).

## Что нельзя делать
- Распределять L/P/U/заряд пропорционально массе без проверки поля скоростей.
- Считать, что split сохраняет KE при произвольных дочерних I_i.
- Переносить состояние копированием (двойное владение) — только `transfer_ownership`.
