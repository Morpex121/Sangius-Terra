# UCT-CORE · CONTRACT

## Гарантии операторов (при успешном завершении `ok=true`)
| величина | split | merge | exchange |
|---|---|---|---|
| масса | Σ m_i = m | Σ m_i | ±Δm (≥0 итог) |
| состав | Σ mass_{i,s} = mass_s | Σ | явный, обязан следовать массе |
| заряд | Σ q_i = q | Σ q_i | ±Δq |
| импульс | Σ P_i = P | Σ P_i | ±ΔP |
| момент импульса | Σ L_i = L (после коррекции ω) | Σ L_i | ±ΔL (+r×ΔP) |
| инерция | I_parent = ΣI_i + J только для точной геометрии | I = Σ(I_i + m_i·par_axis) | не меняется |
| внутренняя энергия | Σ U_i = U − ΔKE | Σ U_i + диссипация | ±ΔU |
| кинетическая энергия | = ½mv² + ½ωᵀ(ΣI_i+J)ω (не обязана = KE_parent) | ½mv² + ½ωᵀIω ≤ ΣKE_i | не меняется |
| объём | Σ V_i = V | Σ V_i | — |

## Отказы (коды)
parent:*, child_spec_invalid, no_children, too_many_children, weights_not_normalized,
center_mismatch, angular_momentum_incompatible, kinetic_energy_incompatible, inertia_singular,
insufficient_internal_energy, child_invalid:*, merge_energy_defect, merge_negative_dissipation,
source_empty, target_occupied, exchange_composition_mismatch, exchange_rejected:*.

При отказе состояние-владелец НЕ изменяется (все операции работают на копиях).

## Атомарность и владение
- `Holder` — единственный владелец `State`; `transfer_ownership` опустошает источник.
- Повторный перенос в занятый Holder → `target_occupied`.
- Никаких указателей на внутренние буферы; копирование состояния = копирование значения.

## Внешние источники/стоки
Только через `Exchange` + `Ledger` (mass_in/out, charge_in/out, energy_in/out, momentum_in/out,
angular_in/out, events). Обмен обязан нести состав, согласованный с массой.

## Область применимости
- Твёрдые тела/частицы с жёсткой кинематикой; композитные материалы (состав по видам).
- НЕ моделирует: деформацию (тензор напряжений), фазовые переходы (это адаптер PHASE),
  электромагнитные силы (только заряд как экстенсивная величина).
- Точная геометрия (mass points) — единственный путь, где L и KE сохраняются без канала.
