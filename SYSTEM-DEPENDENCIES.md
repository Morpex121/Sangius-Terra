# SYSTEM-DEPENDENCIES · OPUS-ARCHITECTURE-CONVERGENCE-RD-1

## 1. Зависимости исследовательских пакетов (мои, C++20 header-only)

```
COMPOSITION-RD-1/SOURCE/composition.hpp
   ├── UCT-CORE/SOURCE/uct.hpp                (body, totals, validate)
   ├── ANALYTIC-ADVANCE/SOURCE/analytic_advance.hpp (film, sink)
   ├── THERMO/SOURCE/thermo_cycle.hpp          (step, make_state, pressure, ke)
   └── ELECTROMAGNETIC-CORE/SOURCE/em_core.hpp (Circuit, circuit_step, circuit_stored)

PROTOTYPES/scene_ops.hpp (COMPOSITION-RD-2)
   ├── composition.hpp
   └── UCT-CORE/SOURCE/uct_adapters.hpp       (AM, SPH, phase, fracture)

PROTOTYPES/uct_audit.cpp          -> uct.hpp
PROTOTYPES/thermo_em_audit.cpp    -> thermo_cycle.hpp + em_core.hpp
PROTOTYPES/composition_audit.cpp  -> composition.hpp + uct_adapters.hpp
TESTS/uct_fix_tests.cpp           -> FIXES/uct.hpp + FIXES/adapters/uct_adapters.hpp
PROTOTYPES/time_audit.py          -> CLEAN/C2/SCHEDULER/SOURCE/scheduler.py (Python 3)
```
Компиляция (пример):
```
g++ -std=c++20 -O2 \
  -I COMPOSITION-RD-1/SOURCE -I UCT-CORE/SOURCE -I ANALYTIC-ADVANCE/SOURCE \
  -I THERMO/SOURCE -I ELECTROMAGNETIC-CORE/SOURCE \
  TESTS/composition_tests.cpp -o composition_tests
```

## 2. Зависимости от production (репозиторий Sangius-Terra, cloud-lab)

| исследовательский пакет | к чему подключается в production | зависимость |
|---|---|---|
| UCT-CORE | AM, SMS, WMS, SPH, FRACTURE, CROSS | конвертеры на границе; `validate` на приёме |
| THERMO | AM (масса/энтальпия), SIM-LOAD (нагрузка), TIME (шаг) | масса и энергия через UCT-адаптеры |
| ELECTROMAGNETIC | AM (заряд), WMS (проекции) | заряд — в `uct::State.charge_C` |
| ANALYTIC-ADVANCE | TIME/ADAPT, SIM-LOAD | операторы вместо численных подшагов |
| SCHEDULER (модель) | SAR, SIM-LOAD, ADAPT | `cost_per_step` из SAR |
| COMPOSITION-RD-1 | FRAME (мир), CROSS (обмен) | один `World` = одна секция мира |

## 3. Внешние зависимости
- C++20 (g++ 14.2), стандартная библиотека; сторонних библиотек нет.
- Python 3.13 (только для `time_audit.py` и mutation-скриптов).
- UE/GPU: не требуются для автономной проверки; для интеграции — UE 5.x (по production).

## 4. Обратные зависимости (что сломается при изменении)
- `uct.hpp`: ломает адаптеры, composition, scene_ops, все UCT-тесты. Патч UCT-X1 — одна
  вставка условия `if (!t.composition.empty())`, совместимая с 60/60 и 17/17.
- `thermo_cycle.hpp`: ломает composition и его тесты; патч THERMO-X1 — одна проверка `mt > 0`.
- `em_core.hpp`: ломает composition (circuit) и em-тесты; патч EM-X1 — внутренний подшаг, API тот же.
- `composition.hpp`: ломает только свои тесты и scene_ops.

## 5. Порядок подключения (минимальный риск)
1. `FIXES/uct.hpp` (UCT-X1) → прогнать 60/60 + 17/17 + `uct_fix_tests`.
2. `FIXES/thermo_cycle.hpp` (THERMO-X1) → 45/45.
3. `FIXES/em_core.hpp` (EM-X1) → 41/41.
4. UCT-адаптеры в production (AM/SMS/WMS/SPH) → `validate` на приёме.
5. THERMO как подсистема (через адаптеры массы/энергии).
6. EM L0 как подсистема (через AM заряд).
7. ANALYTIC-ADVANCE операторы для TIME/ADAPT.
8. COMPOSITION-RD-1 → COMPOSITION-RD-2 (scene_ops) для сценариев B/D/E.
9. SCHEDULER-модель → `eps_dot`/`tau` в SAR/SIM-LOAD.
