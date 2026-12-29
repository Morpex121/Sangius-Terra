# GPU_EXECUTION_PLAN — Gate G5 / I (RU)

Статус: `NATIVE_SOURCE_UNVERIFIED`, `BUILD_NOT_RUN`, `GPU_NOT_MEASURED`. Файл
`src/hlsl/WaterDfsphR3.hlsl` не компилировался и не запускался; occupancy/bandwidth/
frame time не заявляются.

## 1. Целевое железо и бюджеты

RTX 3060 Laptop 6 GB VRAM (общая с игрой), i5 10th gen, 32 GB RAM, UE 5.8/D3D12.
Вода не получает все 6 GB: см. `MEMORY_BUDGET.json` (256 MB / 512 MB / 1 GB сценарии
с headroom на рендер/мир/другие системы). Цель — снизить стоимость симулированной
секунды при одинаковой физической точности; не оптимизировать FPS пустой сцены.

## 2. Пайплайн одного DFSPH substep (HLSL R3)

| Шаг | Dispatch | Потоки | Примечание |
|---|---|---|---|
| 1 | CSBuildCellKeys | 64/группа, N/64 групп | ключ = cellId (float→int floor, clamp) |
| 2 | host/GPU radix sort CellKeys | — | ключ uint2(cellId, particleIdx), стабильная сортировка; вне файла (использовать лицензированную библиотеку или свой radix) |
| 3 | CSHistogramCells | N/64 | InterlockedAdd в CellHistogram[cellId] |
| 4 | CSBlockScanCells (64-cell blocks) | NumBlocks | shared Hillis-Steele inclusive scan; block sums |
| 5 | CSAddBlockOffsets | NumBlocks | хост/малый prefix sum по BlockSums → exclusive CellGlobalOff; копия в CellCursor |
| 6 | CSScatterSorted | N/64 | InterlockedAdd(CellCursor[cell]) → SortedIds[pos] = particleIdx |
| 7 | CSBuildNeighborCSRCount | N/64 | 27-cell scan на частицу; overflow → OverflowFlag и отказ (без truncation) |
| 8 | prefix sum NeighborCountOut → NeighborCsrOff | | хост/скан; ёмкость MaxNeighbors*N |
| 9 | CSBuildNeighborCSRFill | N/64 | при OverflowFlag!=0 не публикует; boundary pairs — отдельный CSR (BOffsets/BIds) |
| 10 | CSDensityFactor | N/64 | cubic B-spline h=dx, boundary term c BoundaryPFactor |
| 11 | CSDelta → CSInitDivergence | N/64 | divergence solve init (neighborCount<20 → 0) |
| 12 | loop NV: CSPressureAccel → CSAijPj → CSJacobiStepDivergence → CSReduceBlockResidual | N/64 + NumBlocks | NV = MaxIterationsV (100); residual в BlockResidual (без float atomics в цикле); хост суммирует BlockResidual в фиксированном порядке |
| 13 | CSPressureAccel → CSApplyPressureVelocity | N/64 | финальный velocity update; BoundaryImpulse/Torque по частицам (хост-редукция) |
| 14 | CSExternalAccel → CSMonaghanViscosity | N/64 | поле валидировано хостом до любого dispatch (NonFiniteField reject) |
| 15 | CSDelta → CSInitDensitySolve → loop NP {CSPressureAccel → CSAijPj → CSJacobiStepDensity → CSReduceBlockResidual} → CSPressureAccel → CSApplyPressureVelocity | | NP = MaxIterations (100), min 2; warmstart через PrevP (host scaling dt²) |
| 16 | CSXsph (опция) → CSIntegratePositions | N/64 | ping-pong PosOut/VelOut; boundary particles двигаются хостом/шагом integrate |
| 17 | CSSurfaceThetaTile | 8×8 на активный tile slice | только для поверхности (M3 theta), не для физики |

Все barriers — между dispatch (UAV barrier/resource state transition); **global
barrier внутри dispatch не используется**. Ping-pong буферы Pos/Vel, отдельные
RW для Pressure/Accel/AijPj/DensityAdv. Readback на каждой итерации не делается:
редукция BlockResidual — один маленький буфер (NumBlocks ≤ N/64 floats) на итерацию;
конвергенция проверяется хостом после каждого блока итераций или через GPU-driven
контроль (предложение: D3D12 ExecuteIndirect с args buffer, обновляемым маленьким
шейдером по флагу Convergence; не реализовано).

## 3. Оценки (формулы/assumptions, НЕ измерения)

При N частицах, среднем k соседях, NumBlocks=ceil(N/64):
- Память на частицу (SoA): Pos/Vel/Vol/Rho/P/Delta/DensityAdv/Factor/Accel/AijPj ≈
  4×3+4×3+4×8+... ~ 100–140 Б; CSR k=32: 4+128=132 Б; k=64: 260 Б; boundary CSR
  добавляет k_b×4; Verlet candidates ×2. Для N=262144, k=32: ~70–90 МБ; k=64:
  ~110–140 МБ. Surface grid 128³ f32 = 8 МБ, 256³ = 64 МБ.
- Трафик на density/factor: чтение k×(Pos 12+Vol 4+mass) ≈ 16k Б/частица ×N.
- Dispatches на подшаг (без surface): ~ (сортировка/скан: 5–7) + density 1 +
  delta/init 2 + div loop 4×NV + apply 2 + accel/visc 2 + density loop 4×NP +
  apply 1 + xsph/integrate 2 ≈ 15 + 4(NV+NP). При NV~1..20, NP~2..50 на подшаг
  ориентировочно десятки–сотни dispatch; при 4 подшагах/кадре — сотни; стоимость
  dispatch overhead на GPU не измерена (NOT_MEASURED). Для GPU-driven варианта —
  один indirect dispatch на итерационный цикл (proposed).
- Bandwidth/occupancy/frame time: **NOT_MEASURED**; нет утверждений о 10× или FPS.

## 4. Static correctness checklist (NOT RUN → findings)

- Layout/alignment: StructuredBuffer<float4> Pos/Vel (16 B aligned), uint2 CellKeys,
  float scalars; все индексы uint; проверки i>=NumFluid.
- Races: CellHistogram/CellCursor/OverflowFlag — InterlockedAdd (корректны, но
  CellCursor меняет порядок SortedIds внутри ячейки → плотность/силы зависят от
  порядка float-суммирования; в R3 остаток и W_pressure считаются без float atomics
  и суммируются хостом; для детерминизма сил требуется сортировка CSR ids по
  particle index после fill — добавлено в GPU_EXECUTION_PLAN как требование).
- Bounds: MaxNeighbors overflow → OverflowFlag + отказ; нет тихого обрезания.
- NaN propagation: ExternalAccelBuf валидируется хостом; NaN в Pos → host validate
  до dispatch (R3 C++ Validate); shader дополнительно defensive isnan/isinf.
- UAV barriers/ресурсные состояния: каждый pass пишет свой RW-буфер, следующий pass
  читает через SRV — требует ResourceBarrier(UAV→SRV) / RB в UE RDG; прописано.
- Асинхронный compute: возможен только после анализа зависимостей (surface/render
  могут идти в async queue; физика последовательна из-за Jacobi-итераций) — proposed.
- `CellBlockSums` prefix в CSAddBlockOffsets делает линейный проход по блокам внутри
  шейдера — для NumBlocks>~1024 заменить на второй уровень scan (proposed).
- CSSurfaceThetaTile: research O(N) на точку — production должен использовать
  particle grid для narrow-band/tiles (proposed; CPU tile work измерен в G7).

## 5. Будущие UE/GPU benchmarks (все NOT_MEASURED)

| Цель | Frame budget ориентир | Water share (гипотеза) | N / active fraction | p50/p95 GPU ms | VRAM | Stalls | Visual cost |
|---|---:|---|---|---|---|---|---|
| 30 FPS | 33.3 ms | 15–25% (5–8 ms) | 64k / 25% active | NOT_MEASURED | ≤512 MB | NOT_MEASURED | RHI screenshot |
| 60 FPS | 16.7 ms | 10–20% (2–3 ms) | 64k–256k / 10–25% active | NOT_MEASURED | ≤512 MB | NOT_MEASURED | RHI screenshot |

Метрики: p50/p95 GPU time (timestamp queries), VRAM peak, readback stalls, dispatch
count, active fraction, visual acceptance (look-at камера + LastRenderTime/скриншот).
