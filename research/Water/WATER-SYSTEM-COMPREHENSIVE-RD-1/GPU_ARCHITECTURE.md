# Gate F — GPU_ARCHITECTURE (RU)

Статус: `GPU_NOT_MEASURED` (ни один GPU-шейдер/буфер не запускался; RHI/D3D12 runtime
запрещён условиями). Всё ниже — архитектурный проект на основе `SOURCE_VERIFIED`
алгоритмов (cuNSearch/CompactNSearch, SPlisHSPlasH DFSPH/PBF, DualSPHysics cell-division,
splashsurf) и `CPU_EXPERIMENT_VERIFIED` D9/D11. Числа производительности GPU — НЕТ.

## 1. Текущее состояние

- CPU-only `FCore` (`WaterSphCore.cpp`), AoS `FParticle` (36+ байт), TMap-ячейки
  (`WaterSphNeighbors.h`), hard cap 4096 зёрен (`HardParticleLimit`, `WaterSphCore.h:183`),
  `ActiveCapLocal=512`, `ActiveCapGlobal=4096`.
- GPU в проекте для SPH отсутствует; `URuneShallowWaterSimSubsystem` — движковый
  shallow-water (внутренности `UNKNOWN`); `RuneWaterSplashPresenter` — Niagara presentation.
- Целевая машина: RTX 3060 Laptop 6 GB VRAM (общая с игрой), i5 10-го поколения, 32 GB RAM,
  UE 5.8 / D3D12 (проверено по AGENTS.md/NEXT.md/SIM-LOAD.md).

## 2. Бюджет памяти (оценка, НЕ замер)

Принято: SoA, float32 позиции/velocities/rho/P, uint32 индексы. На одну частицу:
pos 12 + vel 12 + rho 4 + P 4 + mass/radius 8 + cell/key 8 + neighbor count/offset 4
= ~52 Б; CSR neighbor list при среднем k соседях: 4k Б; временные буферы (predicted pos/vel,
pressure lambda, alpha) ~32 Б. Итого ~ (84 + 4k) Б/частица.

| N зёрен | k=32 | k=64 | Примечание |
|---:|---:|---:|---|
| 4 096 | 0.88 МБ | 1.40 МБ | текущий hard cap |
| 65 536 | 14.0 МБ | 23.1 МБ | локальный активный пул |
| 262 144 | 56.0 МБ | 92.3 МБ | крупный водоём/ритуал |
| 1 048 576 | 224 МБ | 369 МБ | только coarse/LOD, не для 6 GB вместе с игрой |

Поверхность: поле плотности сетки 128³ float = 8 МБ, 256³ = 64 МБ; marching cubes
таблицы/индексы ~ несколько МБ; screen-space рендер требует color/depth/thickness RT
(например 1920×1080×4×3 ≈ 25 МБ). Бюджет 6 GB: активный SPH-пул ≤ ~1–2 млн простых
частиц теоретически, но с учётом UE/Chaos/текстур реалистичный предел первой
TerraLab — 64k–262k активных частиц + REST/coarse для остального.

## 3. Проект GPU-конвейера (D3D12 HLSL, double-buffered)

Кадр (один substep, SoA буферы ping/pong `Pos[2]`, `Vel[2]`, `Rho`, `P`, `NeighborCnt/Ids`):

1. **Cell keys**: `CSBuildCellKeys` — cell = floor(x/h_max), clamp в сетку; ключ
   `(cellId, particleIdx)` сортируется host/GPU radix sort (cuNSearch/CompactNSearch pattern).
2. **Counting sort + offsets**: histogram по cellId (atomically или sort), exclusive scan
   (prefix sum, один compute pass с shared memory), `SortedIds` scatter.
3. **Neighbor CSR**: два прохода: count соседей в 27 ячейках → prefix sum → scatter.
   Прототип в `src/hlsl/WaterSph.hlsl::CSBuildNeighbors` (однопоточный на частицу, учебный);
   production-вариант — двухпроходный CSR без динамических массивов.
4. **Density/Pressure**: `CSDensityPressure` (Poly6/cubic, Tait, опц. boundary density —
   Akinci2012 ghost volume в отдельном boundary buffer). Точность: fp32 для rho/P может
   дать ошибку на большой глубине (Tait^7 чувствителен); смешанная точность — rho/P в fp64
   или Kahan-суммирование, проверить отдельно.
5. **Pressure forces**: `CSPressureForces` — consistent divergence form `Pi/ρi²+Pj/ρj²`,
   gather по CSR (без атомиков, детерминированный порядок суммирования, если CSR отсортирован).
6. **Integrate + boundary**: `CSIntegrate` + отдельный boundary pass (AABB/SDF/Akinci).
   Double buffering: чтение `PosIn/VelIn`, запись `PosOut/VelOut`, swap после кадров;
   для подшагов CFL — повтор шагов 4–6 без перестройки соседей (если сдвиг < h/2),
   иначе перестройка grid.
7. **Surface** (отдельная подсистема): плотность/нормали в 3D-текстуру (splashsurf-подход)
   или screen-space билборды; временная стабильность — exponential moving average глубины.

### Синхронизация CPU/GPU

- GPU-resident state: позиции/скорости не покидают VRAM между кадрами; readback только
  для телеметрии (раз в N кадров), кольцевой буфер readback (2–3 кадра latency).
- Привязка к AM/WMS: checkpoint (readback) по событию сохранения/сна; не каждый кадр.
- Determinism: GPU atomic add недетерминирован; использовать gather-CSR и
  детерминированные суммы или зафиксировать допуск. CPU-эталон (D3/D9) хранить в тестах.

### HLSL/D3D12 vs CUDA

- CUDA (DualSPHysics, cuNSearch, CubbyFlow CUDA) — источник алгоритмов
  (cell-division, CSR, DFSPH/PBF iterations), не автоматическая зависимость.
- HLSL SM6.6/D3D12: compute shaders, root constants CB, StructuredBuffer/RWStructuredBuffer;
  для radix sort/prefix sum — отдельные проходы или внешняя библиотека (проверить
  лицензию); на UE — RDG/ComputeShader (не в этом пакете).

## 4. Что нужно измерить до production (GPU_NOT_MEASURED)

1. Время/память на партиях 64k/256k частиц на RTX 3060 Laptop (с учётом игры в кадре).
2. Точность fp32 rho/P против CPU fp64 (особенно Tait^7 на глубине > 1 м).
3. Стоимость сортировки/CSR vs текущего TMap-grid (D9 доказал только корректность).
4. Число подшагов CFL после перехода на consistent/incompressible решатель.
5. VRAM пик при 6 GB с текстурами/UE-буферами; поведение при нехватке.
6. Визуальная приёмка: RHI-скриншот + LastRenderTime + look-at камера (канон AGENTS.md).

## 5. Вывод

GPU-путь реален только после смены решателя/границ (Gate H): перенос текущего CPU WCSPH
на GPU ускорит неустойчивый алгоритм и не решит RC-01..RC-07. Порядок: CPU-эталон
(этот пакет) → выбрать решатель → SoA/CSR CPU-прототип → HLSL compute на изолированной
подсистеме → замеры RTX 3060 → интеграция через контракт AM (ADAPTIVE_WATER_CONTRACT).
