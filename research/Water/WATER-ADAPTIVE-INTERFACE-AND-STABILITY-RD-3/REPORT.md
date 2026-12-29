# WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — итоговый отчёт (RU)

**Вердикт: `PARTIAL`.** `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED_SCOPED`
(Python proxy; не native/GPU), `NATIVE_SOURCE_UNVERIFIED`, `BUILD_NOT_RUN`,
`GPU_NOT_MEASURED`, `UE_NOT_RUN`, `PRODUCTION_NOT_INTEGRATED`,
`INDEPENDENT_REVIEW_PENDING`. Production-код, RD-1 `40eb6a52`, RD-2 `021b0929`,
read-only ветки не изменялись; компиляции/UE/GPU/merge не было.

**База:** RD-2 `021b09293a4fc14e98d69517fb16bba51f3cb20c` (ancestry до
`7abb51be6d543091abc9835c6a63f0f2b225ccae` проверена).
**Worktree/branch:** `C:/Users/Hasee/Desktop/projekt/Game-WaterAdaptiveRD3`,
`terralab/water-adaptive-interface-and-stability-rd-3`.
**Пакет:** `Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/`.
**Canonical digest raw (timings excluded):** `f128986184f6e225280799e0033f505680861fc39a71cf2bcb9fd4d6735e96b0`.

---

## 1. Воспроизведение RD-2 (Gate A/J)

RD-2 runner запущен в temp-копии (RD-2 worktree не тронут): canonical digest совпал
точно (`5e33ad32…`, different keys `[]`). Сверка формул lab/C++/HLSL с SPlisHSPlasH
SHA `043c3730` (file:line в BASELINE_REPRODUCTION.md): kernel support h=dx/support 2dx,
V=dx³, factor/delta/pressure/aij/dt scaling/Jacobi snapshot/stopping criteria/self-term
совпадают; осознанные расхождения — boundary volume V_b=h³ (regular-lattice
specialization вместо Akinci pseudo-volume), warmstart только как variant, R3 C++
`AijPj` пересчитывает gradW (performance), HLSL float-reduction блочная.

## 2. Что вызывает нестабильность поверхности? (Gate C)

1. **Дефицит соседей поверхности**: cubic h=dx, DFSPH запрещает только over-density
   (p≥0), поэтому поверхностная плотность 860.8 (V0 S1, −13.9%), 468 (free drop,
   −53%), 606.6 (free patch, −39%) — физический дефицит поддержки, не «потерянная
   масса». V0 vmax 0.1364 м/с (1 с) и 0.097 (2 с): колебания не затухают без
   достаточной вязкости; XSPH снимает дефицит (max err 0.03%) но vmax 0.0884 всё
   ещё >0.01 и вносит диссипацию. V1 boundary factor 2 **ухудшил** (vmax 1.0027,
   escapes 6) — отклонён.
2. **Закрытый объём** работает (maxρ err 0.0% / 0.48% под гравитацией); C7 moving
   piston PASS (mass/finite/escapes); C6 inclined vessel pressure slope FAIL
   (2.01–2.07 vs 0.5). Длительный покой не достигнут (S1 цель FAIL → PARTIAL).
3. Принудительный `rho_max_guard=0.5` в H7 показывает rollback/retry: 3 retries →
   явный `RHO_GUARD` (не NaN).

## 3. Что означает потеря 70.41% KE? (Gate D)

- D2 closed-box 4×4×4 ω=2: ideal mass-weighted **equality** projection снимает только
  **5.07%** KE; observed −70.41% за 120 подшагов; single-step −14.57% (2.9× идеала);
  dt→dt/4 меняет single-step на ~1.0%, значит главный источник — повторяющийся
  односторонний p≥0/Jacobi-проектор у стенок, не time discretization и не вязкость
  (viscosity=0). W_pressure=ΔKE — тождество (6.5e-19), не независимый oracle;
  W_pressure_indep = Σm v_mid·Δv совпадает (6.5e-19); angular residual 2.4e-19.
- D1 single-step vs ideal oracle: критерий ≤0.01 **FAIL** на всех полях (radial obs
  3.5e-6 vs ideal 3.46e-4 = 1.0% снятия; translation 1.74e-6 vs 3.24e-6; random
  6.23e-6 vs 1.21e-5) — DFSPH останавливается по среднему residual с tolerance
  0.01%, а не по точной проекции. SLSQP для unilateral QP часто не сходится —
  помечено как unreliable, не используется как oracle.
- **Контракт AM/SPF:** поля ledger (KE/PressureWork/PressureWorkIndep/WallWork/
  XsphDeltaKE/ViscousDissipated/UnresolvedEnergy/BoundaryImpulse/Torque); loss не
  переводить автоматически в тепло: physical viscosity → SPF; projection/numerical
  loss → отдельный отчёт/канал по решению владельца; double-count запрещён.

## 4. Можно ли физически смешивать разрешения? (Gate E)

**Нет** по проверенным вариантам: V0 naive 312.55 м/с², V1 symmetric 611.6 м/с²,
V2 graded transition 191.19 м/с² (улучшение 3.2×, но всё ещё в 195× выше
аналитического нуля 0.981), θ max err 39.34% (fine 0.8116, transition 0.7892,
coarse 0.6546); M2 V1 0.5201 м/с / pressure 1.388 FAIL, M2 V2 разлёт (vmax 6.29,
z_max 8.32) FAIL; M3 shear max accel 624/917 м/с², KE растёт. Split/merge ledger:
mass/momentum/enthalpy/species/volume conserved, unresolved KE 0.04 Дж/merge×5 =
0.2 Дж учтён явно; микросостояние/градиенты не восстанавливаются.
**Предпочтительно:** однородные по h патчи DFSPH + переходы представлений через
TransferLedger (REST↔patch↔coarse/heightfield); это безопасная runtime-архитектура,
но mixed-resolution blocker остаётся открытым (нужен density/volume-map coupling).

## 5. Как осуществить консервативные переходы? (Gate F)

`TransferLedger` (Python + `src/cpp/WaterTransferLedger.h`): поля region owner/stableId/
generation/epoch/mass/momentum/enthalpy/species/phase/volume/externalWork/
unresolvedEnergy; snapshot→plan→validate→commit/rollback. F1: mass_err 0.0,
momentum 1.1e-16, enthalpy 0.0, species 6.9e-18, volume 0.0; duplicate DUPLICATE_EVENT,
stale STALE_EPOCH, overdraw OVERDRAW_MASS, injected failure rollback (DTO identical),
owner transition generation+1; F2 interface flux 100 шагов, mass conserved, positive;
F3 deterministic digest equal, DTO roundtrip; F4 shallow oracle 6/6 (basin normal
вверх: shallow true; deep/zero-g/inverted/tilted/invalid false); F5 budgeted
continuation: 10/10 events processed, backlog max 1, no loss, mass conserved,
event-driven (не distance-to-player).
SPF/SAR/WMS: MatterThermalCore (e781300f) WATER_PROFILE_OPEN; t_melt 273.0/273.15
открыт; SAR_SCHEMA_MATCH=false; WMS только медь; TransferLedger DTO — не production
provider.

## 6. Где реальное узкое место вычислений? Что доказано/предложено? (Gate G)

- **Доказано work counts (CPU):** neighbor completeness 100% на 7 датасетах, overflow
  explicit refusal; Verlet skin 1 rebuild vs 10 при 100% полноте; warmstart −18.33%
  итераций давления (7556 vs 9252), но vmax diff 1.606% > 1% → trade-off/FAIL;
  active residual set без выигрыша (9254) и vmax diff 10.8% → отклонён; sparse
  surface tiles 90.6%/69.2% точек при идентичном объёме (rel diff 0.0); F5 event
  budget без потерь.
- **Python wall time** для CSR/hash хуже numpy brute (циклы Python) — это proxy, не
  вывод об алгоритме; узлы: pair traversal/итерации Jacobi (iter_p mean 38–56 на
  колонне), neighbor rebuild, повторные pressure solves; в HLSL план — CSR cell-range/
  gather, блочная редукция residual без float atomics, ping-pong, bounded iterations.
- **Proposed / NOT_MEASURED:** GPU occupancy/bandwidth/frame time, AVX2/AMNumericalCore
  reuse, active-chunk halo, GPU surface narrow-band, GPU-driven indirect dispatch.

## 7. Память / dispatch / worst-case

`MEMORY_BUDGET.json`: SoA ~100–140 Б/частица + CSR 4+4k Б + Verlet + surface 8/64 МБ;
N=262144 k=32 ~35 МБ CSR, k=64 ~68 МБ; N=1M k=64 ~273 МБ. Бюджеты воды 256 MB / 512 MB /
1 GB с headroom на 6 GB RTX 3060 Laptop. Dispatches на substep ~15+4(NV+NP); worst-case
max iter_p 50 (cold), iter_v 79/… в RD-2 S1; retry исчерпывается явным статусом.
GPU/UE — все NOT_MEASURED.

## 8. Реакция на произвольные ускорения (Gate H)

H1 свободное падение 5/5 PASS: dv_err 0.0, dx_err ≤2.85e-14 (дискретный oracle).
H3 неоднородное поле: dv_err 0.0; CFL spike увеличивает substeps (28 vs 26; H7 11,
dt_min 8.68e-4) PASS. H4 временное поле: rel_err 0.0 PASS. H5 импульс: ΔP точный,
momentum residual с boundary 5.5e-19 PASS. H6 ускоряющийся сосуд: fluid vx 0.5918 vs
box 0.6000 (98.6%) PARTIAL. H2/C6 наклонная гидростатика: vmax/pressure slope FAIL
сохранён. H7 guard/retry PASS, no NaN. H8 все 8 негативных контролей rejected PASS.

## 9. Экспериментальный C++/HLSL (Gate I)

- `src/cpp/WaterDfsphR3.{h,cpp}` — эволюция RD-2 кандидата: variant switches
  (boundary factor, XSPH, warmstart, active set, Verlet skin, force CFL, retries),
  per-particle acceleration field (validated before mutation), moving boundary
  velocity, boundary impulse/torque, PressureWorkIndep, rho guard/retry, deterministic
  CSR grid, rho guard; 0 компиляции (`NATIVE_SOURCE_UNVERIFIED`, `BUILD_NOT_RUN`).
- `src/cpp/WaterTransferLedger.h` — plan/commit/rollback/dedup/stale/owner/ShallowApplicable.
- `src/cpp/WaterDfsphR3Tests.cpp` — fixtures/negative/mutation controls (NOT_RUN).
- `src/hlsl/WaterDfsphR3.hlsl` — cell keys/histogram/scan/scatter, CSR count/fill with
  overflow, density/factor, delta, pressure accel/aij, Jacobi density/divergence,
  block residual reduction (fixed-order shared reduction, no float atomics), apply
  pressure velocity (work/impulse/torque per particle), external accel buffer,
  Monaghan, XSPH, integrate, surface theta tile. `NATIVE_SOURCE_UNVERIFIED`,
  `GPU_NOT_MEASURED`; static checklist/races/barriers в GPU_EXECUTION_PLAN.md.
- PORT_MATRIX.json фиксирует gaps (AijPj recompute, dense C++ grid, boundary CSR в
  Verlet-пути, AMNumericalCore не подключён).

## 10. Gate J — воспроизводимость и мутации

9/9 мутаций пойманы: disable_boundary (rho err 3e-5→0.393), flip_pressure_sign
(ΔKE −3.5e-6→+?), break_pair_symmetry (momentum drift), skip_neighbor_rebuild
(missing pairs), lose_transfer_mass (mass 6.0→5.999999), duplicate_event (guarded
DUPLICATE vs mutated double-debit), loosen_convergence (err 0.099→0.382, iter 13→1),
unit_conversion_100 (ΔKE change), remove_nonfinite_guard (NON_FINITE_FIELD vs NaN).
Determinism digest stable (equal), runner exit status ≠ proof; manifest/JSON parse/
git diff --check/Qwen review PENDING.

## 11. Что готово / какие блокеры остались

Готово: воспроизводимый runner (REPRO/C/D/E/F/G/H/J), raw + environment + digest;
C++/HLSL R3 source (not compiled); TransferLedger contract+prototype; документы
STABILITY_ABLATION, ENERGY_AUDIT, MIXED_RESOLUTION, ADAPTIVE_INTERFACE_CONTRACT,
PERFORMANCE_REPORT, GPU_EXECUTION_PLAN, MEMORY_BUDGET, ACCELERATION_FIELDS,
PORT_MATRIX, OPEN_BLOCKERS, ACCEPTANCE_MATRIX, INTEGRATION_HANDOFF.

Блокеры (OPEN_BLOCKERS.json): B-RD3-01 S1 vmax PARTIAL; B-RD3-02 surface deficit/
cohesion; B-RD3-03 mixed-resolution FAIL; B-RD3-04 energy loss policy; B-RD3-05
tilted/accelerating hydrostatic pressure slope FAIL; B-RD3-06 uncompiled/no UE/GPU;
B-RD3-07 C8 floating body NOT_RUN; B-RD3-08 SPF WATER_PROFILE_OPEN/WMS/SAR mismatch;
B-RD3-09 warmstart trade-off; B-RD3-10 single-step oracle FAIL; B-RD3-11 active-chunk
halo/GPU surface NOT_RUN; B-RD3-12 C++ gaps; B-RD3-13 review pending + 14 RC CONFIRMED/
RC-08 PARTIALLY_FIXED.

## 12. Минимальный путь к TerraLab и долгосрочный путь

- **Минимальный (TerraLab R3):** однородные DFSPH-патчи (R3 candidate, default OFF)
  + REST-объём для покоя + TransferLedger (research prototype → production contract
  с CROSS-SYSTEM-COUPLING-NATIVE-1); surface theta sparse tiles; body coupling через
  boundary impulse/torque; не включать mixed-resolution в одном патче; не считать
  WMS DTO production provider.
- **Долгосрочный:** density/volume-map mixed-resolution (Bender2019) или иерархические
  представления (FLIP/APIC/MPM/heightfield) с консервативным ledger; GPU/HLSL
  реализация с замерами RTX 3060 Laptop; физическая вязкость/поверхностное натяжение
  с калибровкой; policy numerical loss → AM/SPF; полноценные ARS/SAR/WMS контракты.

## 13. Следующий конкретный шаг

1. Владелец: решение по B-RD3-04 (policy numerical loss) и 273.0/273.15; принять
   PARTIAL или назначить следующий гейт.
2. Codex: выделить compile/UE слот; скомпилировать WaterDfsphR3Tests изолированно,
   перенести S1–S5/H/J в UE automation (baseline reference + variants), проверить
   HLSL статически/на GPU; не активировать runtime.
3. CROSS-SYSTEM-COUPLING-NATIVE-1: зафиксировать TransferLedger поля/owner/epoch/
   unresolvedEnergy и coupling вода↔тело/тепло/поля; C8 после coupling.
4. Qwen: независимый аудит SHA/формул/oracle/FAILs/TransferLedger; REVIEW_PENDING.
