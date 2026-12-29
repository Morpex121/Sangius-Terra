# tests/reference — эталонные реализации (индекс)

Эталонные численные реализации живут в research-пакетах (не дублируются):

- SPH/вода: `research/Water/AM-SPH-PHYSICAL-CANDIDATE-1/` (C++ ядро-кандидат,
  clang++ -std=c++17), `research/Water/SPH-HYDRODYNAMIC-CORRECTION-RD-2/`.
- Конструкции: `research/StructuralMatter/STRUCTURAL-REFERENCE-RD-1/`
  (эталонные задачи), `STRUCTURAL-MATTER-RD-1/2/3` (перидинамика/FEM python).
- Поля/материя: `research/MatterInteraction/MATTER-INTERACTION-RD-1/`,
  `ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/`, `SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/`.
- Время: `research/AdaptiveTime/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/` (grid_stepper).
- Оптимизация: `research/Optimization/SIMULATION-OPTIMIZATION-RD-2/` (CSR).
- Разреженные поля: `research/SparseFields/SPARSE-FIELD-FINAL-RD-1/`.
- WGS/мир: `research/WorldSimulation/WGS-*/`, `WORLD-SIMULATION-RD-1/`.
- SPF-оракулы: `project/External/SPF/` (thermal, circuits, reference).

Запуск пакетных тестов: из каталога пакета `python -B tests/test_package.py`.
C++: `clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math`.
Новые эталоны задач CL-* добавлять сюда с provenance (базовый SHA, пакет).
