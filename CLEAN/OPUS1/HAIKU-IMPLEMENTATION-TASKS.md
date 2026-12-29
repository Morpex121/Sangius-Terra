# HAIKU-IMPLEMENTATION-TASKS · переносимые реализации (контракт central/1)

Каждая задача — отдельный пакет с `SOURCE/solve.py`, `TESTS/`, `RESULTS/`, как в CLOUD-LAB-CAMPAIGN-1.
Все — CPU-only, без UE, с детерминизмом.

## HT-1 · Оператор переноса экстенсивных величин
**Контракт.** `solve(case) -> {mass, momentum, angular, energy, charge}` — невязки после разбиения.
Вход: тело (масса, центр, скорость, ω, тензор инерции, заряд, внутр. энергия) + список детей
(веса, позиции, тензоры инерции).
**Требование.** Невязки ≤ 1e-12; негативные случаи (веса не в сумме 1, отрицательные массы) → exit 2.
**Готовый прототип:** `PROTOTYPES/conservation/conservation.py`.
**Тесты.** Как в `TESTS/test_opus.py` (раздел conservation) + случайные разбиения.

## HT-2 · Планировщик активности
**Контракт.** `solve(regions, budget, dt_window) -> {levels, total_cost, within_budget}`.
**Требование.** Бюджет не превышается, если он достижим; если нет — `within_budget=false`;
детерминизм; монотонность по активности.
**Прототип:** `PROTOTYPES/adaptivity/activity.py`.

## HT-3 · Пристеночное замыкание (вариант B для CL-001)
**Контракт.** Как CL-001: `solve(case) -> [residual, sleep_to_volume]`, но `mode=wall_dx`.
**Требование.** 0 в std, deep, mid; 0 при c∈[2,8]; чувствительность при c=1 зафиксировать в отчёте.
**Прототип:** `PROTOTYPES/sph_boundary/sph_boundary.cpp` (`--mode wall_dx`).

## HT-4 · Ускорение медленной моды (опция)
**Контракт.** `solve(case) -> [residual, sleep_to_volume]`, `mode=slowmode`.
**Требование.** 0 в std и deep при 600 кадрах; энергия списывается в леджер; не срабатывает при
`|v| > 3 v_micro`.
**Прототип:** там же (`--mode slowmode`).

## HT-5 · Термодинамический цикл
**Контракт.** `solve(case) -> {ledger_residual, efficiency, closed}`.
**Требование.** невязка ≤ 1e-8, `closed=true`, `η ≤ η_Карно`.
**Прототип:** `PROTOTYPES/thermo/thermo_cycle.py`.

## HT-6 · Электромагнитная пара
**Контракт.** `solve(case) -> {coulomb_imbalance, magnetic_imbalance, field_momentum_drift}`.
**Требование.** кулон = 0; магнитный небаланс > 0; дрейф поля того же порядка; сила Лоренца не
совершает работу; джоулев леджер точен.
**Прототип:** `PROTOTYPES/em/em_minimal.py`.

## Общие требования ко всем HT
1. `solve(case: dict) -> JSON value`; CLI stdin→stdout; нечисловые входы → exit 2.
2. Детерминизм: два запуска — одинаковый вывод.
3. `RESULTS/` с эталоном, граничными, негативными и свойственными тестами.
4. `SPEC.md` с единицами и инвариантами; `LIMITATIONS.md` — честные границы.
5. Не ослаблять критерии и не подгонять под сценарий (проверка: тот же сценарий в другой геометрии).
