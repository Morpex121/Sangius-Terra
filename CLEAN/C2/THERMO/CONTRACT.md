# THERMO-CYCLE v2 · CONTRACT

Контракт ядра `thermo::step(Params p, State& s, double dt, double Q_heater, double Q_cool)`.

## Вход
- `dt > 0` конечное; `Q_heater ≥ 0`, `Q_cool ≥ 0` (Дж за шаг); `m_l ≥ 0`, `m_v ≥ 0`; `m_tot > 0`;
  `T(x,m_v,U) ∈ [T_min, T_max]`.
- Нарушение любого условия → `StepReport{ok=false, reason=...}`, состояние НЕ изменяется.

## Выход (`StepReport`)
`dm` (+ испарение, − конденсация), `dW_gas`, `W_ext`, `E_drag`, `E_stop`, `Q_in`, `Q_out`,
`Q_rejected_hi`, `Q_rejected_lo`, `Q_stop`, флаги `limited_by_energy`, `clamped_piston`,
`out_of_window`, `ok`, `reason`.

## Гарантии (проверены тестами 45/45)
1. `closure(p, s0, s) == 0` в пределах машинной точности для любого числа шагов (дискретный леджер точен,
   невязка только от округления; на 6·10⁶ шагах |closure|/Q_in ≈ 1.2·10⁻¹⁰).
2. Масса сохраняется точно: `m_l + m_v == const`.
3. `T == temperature_from_U(U, m_tot, m_v)` после каждого принятого шага; `U` — внутренняя энергия
   флюида (без KE), `E = U + ½ m_p v²`.
4. `presssure() == m_v·R_v·T/V` (идеальный пар).
5. После шага: либо `m_v == m_sat(T,V,m_tot)` (равновесие), либо `limited_by_energy` (пол по T_min).
6. Отказ шага атомарен: `s == backup`.
7. Детерминизм побитовый.

## Канал по умолчанию для стопора
`stop_heat_to_fluid=false`: `E_stop` уходит в раму (наружу); `true`: та же величина возвращается
флюиду как `Q_stop` (внутрь), при этом леджер остаётся замкнут (см. `mech/stop_heat_to_fluid`).

## Что считается нарушением контракта (негативные тесты)
`dt ≤ 0`, отрицательные `Q_heater/Q_cool`, состояние с T вне окна, отрицательные массы,
шаг, выводящий T из окна (расширение), — все отвергаются с кодом причины.

## Совместимость
Заголовок не зависит от production-кода; пространство имён `thermo`; C++20; только `<algorithm>`,
`<cmath>`, `<string>`.
