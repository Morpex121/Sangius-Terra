# ENERGY_BALANCE

Все единицы SI; ledger — double; event-id exactly-once; источник/резервуар учитывается явно.

## 1. Формулы

- Кинетическая: `K = ½ m v²` [J].
- Потенциал поля: `U = m φ(x)` [J] (φ в J/kg).
- Теплота: `Q = m·cp·T` или `ΔH` по энтальпийной модели материала (в S14 — линейно `m cp T`,
  cp=1000 J/(kg·K), T в K).
- Работа консервативного поля: `W_pot = −ΔU`.
- Работа внешнего/движущегося источника: `W_ext` (например, движущийся портал `W = ΔK`).
- Резервуар захвата: `E_res` (масса+энергия переносятся, не удаляются).
- Полный баланс закрытой сцены:
  `ΔK + ΔU + ΔH_thermal + ΔE_reservoir + ΔE_source + W_ext = 0` с точностью до порога теста.

## 2. Фактические остатки (CPU experiments, 2026-12-24)

| Сценарий | Ledger/инвариант | Измерено | Порог SPEC | Статус |
|---|---|---|---|---|
| S01 | uniform ballistic exact; zero-g drift | 2.2e-14 m; drift <1e-12 | <1e-4; <1e-12 | PASS |
| S02 | Verlet E drift / L drift | 2.44e-11; 3.02e-14 | <1e-4; <1e-9 | PASS |
| S03 | N-body E drift / momentum / COM | 4.17e-11; 2.2e-15; 1.25e-16 | <1e-4; <1e-10; <1e-10 | PASS |
| S04 | softened trace vs analytic | 6.0e-13 отн. | <1e-6 | PASS |
| S05 | conservative loop work | 8.03e-7 J/kg (N=32) | <1e-6 | PASS |
| S05 | nonconservative vortex work rel err | 2.51e-5 | <1e-3 | PASS |
| S05 | moving source closed-system E residual | 1.78e-14 | <1e-9 | PASS |
| S05 | double deposit events | 0 | ==0 | PASS |
| S08 | Policy A conservation residual | 4.21e-12 | <1e-9 | PASS |
| S08 | Policy B ledger residual | 3.98e-12 | <1e-9 | PASS |
| S08 | freeze/unfreeze cycle residual | 2.73e-12 | <1e-9 | PASS |
| S09 | mass/species/energy balance | 0 / 0 / 0 | <1e-9 | PASS |
| S10 | moving portal work ledger | 0 | <1e-12 | PASS |
| S10 | momentum ledger (body+portal) | 0 | (info) | PASS |
| S11 | mass/flux transform | 0; 7.7e-17 | <1e-12 | PASS |
| S12 | mass conserved in cut | 0 | <1e-12 | PASS |
| S13 | capture reservoir E residual rel | 5.67e-8 | <1e-6 | PASS |
| S13 | capture mass residual | 0 | <1e-12 | PASS |
| S14 | mechanical energy + portal work residual | 3.30e-10 J | <1e-6 | PASS |
| S14 | enthalpy + thermal reservoir residual | 5.64e-11 J | <1e-6 | PASS |

## 3. Что НЕ является доказательством баланса

- `FEnergyLedger` в production — float, tolerance 1e-3, «gameplay does not consume it yet»;
  он не заменяет double-ledger этого пакета.
- Conservation ledger сам по себе НЕ доказывает сходимость: сходимость проверяется отдельно
  (S01 порядок 2.000; S02 dt/2 drift 2.44e-11 → 1.57e-12; S05 порядок Симпсона 3.84).
- S13 — вымышленный proxy; его остаток не доказывает физику горизонта ОТО.
- S05 `res_res` (диагностика) — не критерий; критерий — энергия закрытой системы (body+source).
- Приливной SMS load mapping не проверялся на production-материалах; E3/HIGH-04 не закрыты.
- Двойной депозит проверен в S05/S15 через event-id ledger; production тепловые пути
  (`MagicInjectionJBySource`) имеют собственные LEDGER-источники (R3_CAUSE) — не менялись.
