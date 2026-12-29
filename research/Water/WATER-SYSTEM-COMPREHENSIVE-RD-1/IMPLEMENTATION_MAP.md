# IMPLEMENTATION_MAP — исследовательские компоненты и куда они отображаются

Все компоненты — вне production; `NATIVE_SOURCE_UNVERIFIED` / `GPU_NOT_MEASURED`.
Отображение «текущий код → предложение → статус» для Codex.

| Компонент | Файл пакета | Отображение в проект | Статус |
|---|---|---|---|
| CPU-зеркало ядра | `scripts/sph_lab.py` | `Runes/WaterSphCore.cpp` (`ComputeDensityPressure`, `StepForces`, `CflSubstepCount`, `ResolveCells`, `Step`) | CPU_EXPERIMENT_VERIFIED (D0) |
| Сценарии D0–D12 | `tests/run_experiments.py` | тесты `Runes/Water*Tests.cpp` (концептуально) | CPU_EXPERIMENT_VERIFIED |
| Сырые результаты | `raw/results_raw.json`, `raw/run_log.txt` | — | evidence |
| Матрица причин | `ROOT_CAUSE_MATRIX.json` | `Runes/water-gates.json` (будущие evidence-поля) | REVIEW_PENDING |
| C++ kernels | `src/cpp/WaterSphResearch.h` (Poly6/Cubic, `NeighborhoodList`, `CountingSortGrid::Build`, `BuildNeighbors`, `AddBoundaryDensity`, `BoundaryPressureAccel`, `ComputeDensityPressure`, `ComputePressureAccelConsistent`, `ApplyXsph`, `DfsphStep`, `ComputeLocalCflSubsteps`) | замена `Poly6W/GradW`, `FNeighborGrid`, `StepForces`, `CflSubstepCount`; новый DFSPH-класс | NATIVE_SOURCE_UNVERIFIED |
| HLSL compute | `src/hlsl/WaterSph.hlsl` (`CSBuildCellKeys`, `CSInitNeighborCounts`, `CSBuildNeighbors`, `CSDensityPressure`, `CSPressureForces`, `CSIntegrate`, `CSApplyXsph`) | будущий GPU-модуль (не UE-плагин здесь) | NATIVE_SOURCE_UNVERIFIED + GPU_NOT_MEASURED |
| Контракт адаптации | `ADAPTIVE_WATER_CONTRACT.md` | `Runes/WaterSphCore.h::FVolume/FLedgerEntry`, `Terrain/StTerrainLake*`, `World/SimLoadGovernor.*` | DESIGN |
| Контракт поверхности | `SURFACE_RECONSTRUCTION.md` | `Runes/RuneWaterSplashPresenter.*` (presentation-only), новый surface-компонент | DESIGN |
| Передача Codex/Qwen | `INTEGRATION_HANDOFF.md` | — | REVIEW_PENDING |

## Приоритет первого UE-гейта (после решения владельца и слота)

1. `MakeWaterProfile` → EnvNorm/CSV row 3400 (маленькая правка, снимает RC-08 частично).
2. Тесты-мутации D12 в UE (валидация входов) — узко, без смены модели.
3. Прототип boundary particles + consistent pressure law на изолированном классе
   (не включая production stepping) — пере-базис 79 тестов PressureSI/Form.
4. DFSPH CPU-прототип в изолированном файле + CPU-эталоны D0–D12 на C++ без UE-слота
   (отдельная задача).
5. Только затем — UE-слот, GPU, визуал.
