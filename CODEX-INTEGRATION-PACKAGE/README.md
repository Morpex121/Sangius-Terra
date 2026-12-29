# CODEX-INTEGRATION-PACKAGE

Компактный переносимый набор для интеграции в production.

## Содержимое
| файл | назначение |
|---|---|
| `uct.hpp` | UCT-CORE с FIX-1 (UCT-X1) |
| `thermo_cycle.hpp` | THERMO с FIX-2 (THERMO-X1) |
| `em_core.hpp` | EM с FIX-3 (EM-X1) |
| `scene_ops.hpp` | COMPOSITION-RD-2 прототип (сценарии B/D/E) |
| `uct_fix_tests.cpp` | тесты FIX-1 (8) |
| `scene_ops_tests.cpp` | тесты сценариев B/D/E (27) |
| `patches/*.patch` | унифицированные диффы к оригиналам Haiku |

## Сборка (проверено)
```
# тесты FIX-1
g++ -std=c++20 -O2 -I . -I <uct_adapters dir> uct_fix_tests.cpp -o uct_fix_tests && ./uct_fix_tests
# тесты сценариев B/D/E (нужны заголовки композиции и ядер)
g++ -std=c++20 -O2 -I . -I <composition> -I <uct> -I <aa> -I <thermo> -I <em> \
    scene_ops_tests.cpp -o scene_ops_tests && ./scene_ops_tests
```
Оригинальные заголовки Haiku лежат в `../CLEAN/C2/<пакет>/SOURCE/`.

## Правила применения
1. Один патч — один коммит с регрессией.
2. Сверить актуальный production перед вставкой (строки могли сдвинуться).
3. Не переписывать оригиналы Haiku — только патчи.
