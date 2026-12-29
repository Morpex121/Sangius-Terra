# GPU_ARCHITECTURE — только source/design (GPU_NOT_MEASURED)

Файл: `src/hlsl/FieldSampleTiledCS.hlsl` (НЕ компилировался, НЕ запускался).
GPU — только кандидат для батчевой выборки поля (запросы × аналитические примитивы) и,
возможно, batched pair-force; НЕ authoritative solver, ledger только CPU (double).

## 1. D3D12/HLSL дизайн

- Model: batched analytic primitives (uniform / softened point), query points out.
  Root constants: `NumQueries`, `NumPrimitives`, `WantGradient`.
- Resources:
  - `t0` StructuredBuffer<FFieldPrimitiveGPU> (32 байта: center/accel float3, mu, softening,
    kind, 2 pad);
  - `t1` (в полном дизайне) StructuredBuffer<float3> QueryPositions (12 байт);
  - `u0` RWStructuredBuffer<FFieldOutGPU> (Accel float3, Phi float, Tidal 9 floats, Status uint
    ≈ 52–64 байта с выравниванием).
- Dispatch: `groups = ceil(NumQueries/64)`, group (64,1,1). Каждая группа грузит тайл из
  `TILE_PRIMS=32` примитивов в groupshared, `GroupMemoryBarrierWithGroupSync()` между тайлами.
- Barriers: UAV barrier (`D3D12_RESOURCE_BARRIER_TYPE_UAV`) между данным compute-проходом и
  потребителем; при readback — `CopyBufferRegion` в READBACK-буфер + fence, CPU ждёт fence.
- Buffer lifetime: persisted SRV-буфер примитивов (обновляется при изменении generation
  источника), UAV-выход — ping-pong ring на 2–3 кадра, readback-слот на кадр; при переполнении
  бэклога readback — отбрасывать старейшие счётчики (не терять authoritative ledger).
- Readback: только агрегаты/импульсы для CPU-ledger; CPU сверяет/применяет в double.
  GPU float (или fp32+компенсация) не держит массу/энергию.
- Determinism: порядок примитивов фиксирован; атомарные float-аддитивные редукции на GPU
  недетерминированы → для ledger запрещены; батч-выход по запросу детерминирован.

## 2. VRAM оценка (RTX 3060 Laptop 6GB, общая для всей игры)

| Буфер | Размер | Пример |
|---|---|---|
| Primitive buffer | 32 B × P | P=256 → 8 KB |
| Query positions | 12 B × Q | Q=65 536 → 768 KB |
| Output (52–64 B × Q) | ~64 B × Q | Q=65 536 → 4 MB |
| Groupshared tile | 32 B × 32 × groups resident | ~несколько KB/группу (ограничено occupancy) |
| Readback ring | 2× output | ~8 MB при Q=65 536 |

Рабочий набор ~6–16 MB при Q≈64k, P≈256 — доли процента 6GB; но 6GB делится со всей игрой,
поэтому бюджетировать ≤16–32 MB на этот сервис и не держать Q=1M буферы резидентно.
Particle-mesh grid 16³ float = 16 KB (3 поля × 4 B × 4096) — дёшево; 32³ = 128 KB/поле.

## 3. Когда GPU оправдан / когда нет

- Оправдан: тысячи–десятки тысяч query-точек в кадре при малом P, либо PM-grid/дальнее поле.
- Не оправдан: единичные рунные wells (P≤8, Q small) — CPU analytic быстрее без round-trip;
  authoritative физика тел/ledger/часы остаются на CPU.
- Не обещать FPS; GPU_NOT_MEASURED; все оценки аналитические.
- Выбор fp64 на GPU недоступен повсеместно (SLI/consumer); ledger — CPU double; при
  необходимости — mixed precision (GPU fp32 + CPU double ledger, Kahan/Neumaier на CPU).

## 4. Безопасность/конечность

- В шейдере проверяется `isfinite`; при invalid primitive/overflow выставляется `Status=1`,
  CPU отвергает такой выход и не депозитит в ledger.
- Softening > 0 обязателен; деления на r нет.
