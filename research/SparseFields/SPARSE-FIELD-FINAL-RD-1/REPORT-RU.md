# REPORT-RU — SPARSE-FIELD-FINAL-RD-1

Дата: 2026-12-26. База master: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
Ветка: `terralab/sparse-field-final-rd-1`, sparse-worktree
`C:/Users/Hasee/Desktop/projekt/Game-SparseFieldFinalRD1`.
Пакет: `Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/`. Производственный
`Game/Source/Game` **не изменялся**. Это финальный пакет цикла; единый handoff:
`FINAL-RD-INTEGRATION-HANDOFF.md`, готовый prompt для Codex:
`CODEX-INTEGRATION-PROMPT.txt`.

## 1. Что уже было (аудит, без дублирования)

- **Production на master**: `RuneRoomSparseVoxel` (чанки 16³ для разрушения
  комнаты, бюджет 32+32 МиБ), SIM-LOAD (`SimLoadGovernor` лестница/гистерезис/
  p95/census, `SimLoadShard` lab-hook), `ZoneState/ZoneDisk` (SchemaVersion,
  FNV footer, quarantine, copper-only AM-02), `WaterSphCore/Neighbors/Coarsen`
  (production stepping OFF, SPH-PRESSURE-SI-1 BLOCKED, known-red REST 3),
  `ThermalPropagationSubsystem`/`MaterialStateComponent` (энтальпия/контакт),
  `RuneFieldChaos` (точечный force callback, не сетка), `FieldResolution`
  (coverage math, нулевые non-test вызовы), 8 независимых временных доменов,
  `RunePhysicsStepTime::FLedger` (exact partition, без production callers).
- **RD-ONLY, не в master**: ARS-02 `f7a0f533` (frozen, visual-only),
  WMS-01C-R2 `d46865db` (интеграция BLOCKED), WGS `4da50c0d` (Python-only),
  SAR `20b3162`, SPF `f57118e`, MatterInteraction RD-1 `becf3ed7` (offline
  27.06x активных чанков), WorldSimulation RD-1 `f774594c` (4 шага vs 604800),
  Structural Matter RD-1 `f9d4885e`/RD-2 `cd4ef790`/Reference `61db3d35`/
  Remediation `0313e4eb` (G_f spread 12.8–50% FAIL, affine 14.7% fail,
  crack growth BLOCKED), Water RD-3 `b51c5ea7`, SPH adaptive `1d30178d`.
- **Предыдущие пакеты цикла (проверены)**: `SIMULATION-OPTIMIZATION-RD-2`
  (`ab4f3497`) — C1+C2/C3 ADOPT_WITH_CONDITIONS, parity19/19, mutants14/14,
  dense negative 0.93/0.97; `ADAPTIVE-TIME-CROSS-SYSTEM-RD-1`
  (`1ea59078e705505bae039c16026f05a441c04bf0`) — multirate, exact remainder,
  sleep/wake, bounded queue, snapshot; E3 energy FAIL, E2 adaptive FAIL, E10
  churn fallback, E9 SURROGATE_NOT_SMS, mutants18/18. Их статусы не повышены.

## 2. Что реально улучшено в этом пакете (offline, `SYNTHETIC_REFERENCE`)

- **C1 Sparse tiled 2-D field** (`tools/sparse2d.hpp`): компактные B×B блоки,
  occupancy, прямая обработка halo/границ без копии, block level sleep/coarse,
  pending conservative flux, плотный SoA/AoS baseline. E1–E4/E8/E12:
  sparse-vs-dense error **0**, conservation max `1.85e-14`, flux pair residual
  `0`. При заполнении 4/64 блоков: **3.50 vs 16.07 B/cell (−78%)** и
  **2.97×** быстрее dense (1.009 vs2.977 мс); полная заливка наоборот **0.197×**
  (dense быстрее) — измеренный crossover 6.25%…25% fill; memory cap rejects8/
  active4; dense fallback after 2 ticks overhead **3.25%** (12.000 vs11.622 мс)
  против no-fallback 52.97 мс. AoS/SoA: SoA 2.502 vs AoS 2.748 мс (малая
  разница), bytes/cell16 оба — оставлен SoA.
- **C2 Adaptive 2:1 refinement** (`tools/adaptive1d.hpp`): conservative
  restriction/prolongation, nonuniform FV diffusion; E5 constant error **0**,
  conservation `3.46e-16`, positivity1.0003, 46 refine/6 coarsen; E11 300
  циклов: refine46/coarsen14, conservation0, L2 `4.44e-3`, positivity1.125;
  нелинейное усреднение closure diagnostic `0.1166` (не усреднять без
  проверки). **Отрицательный результат:** adaptive медленнее fixed fine
  (0.723 vs0.174 мс E5; 1.366 мс E11) из-за vector refine/coarsen overhead.
- **C3 Elliptic SPD solver** (`tools/elliptic.hpp`): matrix-free 5-point,
  Jacobi, CG, geometric MG V-cycle, MGPCG; manufactured solution order
  **1.974**, residual ≤1e-10, solution error проверена отдельно (`3.40e-4` на
  N=63); contrast `1e-3..1e3` Dirichlet residual `5.08e-11`, error `3.07e-13`;
  pure Neumann variable-k residual `8.04e-11`, error `9.61e-10`, nullspace
  metric ~0; incompatible RHS и не-SPD оператор отвергнуты; false-residual
  mutation поймана. **MGPCG** 8 vs15 итераций (−47%), но 1.67 vs0.94 мс (нет
  выигрыша по времени на N=63); MG standalone 2.28 мс; weighted Jacobi
  5735 итераций/117 мс (N=31). CG — надёжный reference; MG — условный DEFER.
- **C4/C5 Joint fields/phase/snapshot/time**: E8 sparse phase+chemical ledger:
  conservation `1.54e-14`, min species `5.67e-12`, peak liquid `0.456 кг`,
  external200000 Дж, error vs dense0. Snapshot (`sparse_snapshot.hpp`) включает
  tick, time remainder, pending flux, event tail, version/generation/checksum;
  E9 replay hash exact, wake=1, event=1, 4548 Б (0.009 мс), missing pending/
  event tail/remainder и stale generation отклонены (статусы 5/6/7/3);
  E12 offline combined: conservation `1.85e-14`, positivity `5.04e-13`, error vs
  dense0, 25 events, snapshot33916 Б, budget `92160/300000` updates — **offline
  surrogate, не UE/TerraLab runtime**.

## 3. Отрицательные результаты (сохранены)

- Sparse tiled на полной/плотной заливке медленнее dense (0.197× при 64/64;
  crossover 6.25–25% fill); нужна dense fallback-политика, не универсальный
  sparse-движок.
- Adaptive 1-D refine/coarsen медленнее fixed fine; скорость не adoption.
- MG/MGPCG: меньше итераций, но не быстрее CG на малом N; standalone MG
  медленнее; универсального multigrid-ускорения нет.
- E3 wave energy FAIL, E2 adaptive small-N FAIL, E10 churn no-fallback, E8
  aging overhead из RD-1 сохранены; не переносить их как успех.
- E12 sparse-прототип медленнее dense (21.0 vs6.64 мс) при точном совпадении
  состояния; это стоимость метаданых прототипа, не production FPS.
- SMS continuum: физика G_f/affine/crack growth остаётся BLOCKED/FAIL; E8/E12
  не являются SMS-доказательством.

## 4. Таблица кандидатов и вердиктов

| Кандидат | Provenance | Production target | Вердикт |
|---|---|---|---|
| Exact remainder (`TemporalClock`/`FLedger`) | RD-1 `1ea59078`; RD-Final bridge | `RunePhysicsWorldSubsystem.cpp`, `RunePhysicsComponent.cpp`, `RuneWindSubsystem.cpp`, `StTerrainLabGameMode.cpp`; `RunePhysicsStepTime.h` | **ADOPT_WITH_CONDITIONS** (минимальный шаг 1; production не изменён) |
| SPH C1+C2 CSR/half-pairs | RD-2 `ab4f3497` | `WaterSphNeighbors.h`, `WaterSphCore.*` | **ADOPT_WITH_CONDITIONS** (flag default OFF, owner/Codex) |
| SPH C3 Verlet | RD-2 `ab4f3497` | same | **ADOPT_WITH_CONDITIONS** (cap ~1M/~8MB + dense/thrash fallback) |
| Bounded queue/coalescing/generation/snapshot/event-tail | RD-1 + RD-Final | pattern for future ZoneDisk/WMS seam; no current queue target | **ADOPT_WITH_CONDITIONS** pattern; production **DEFER** |
| Fixed integer multirate / sleep-wake with fallback | RD-1 | no production SPH stepping/field target | **ADOPT_WITH_CONDITIONS/DEFER** (only passed regimes; no E3/E2/E10 failing modes) |
| Sparse tiled fields | RD-Final | no production general field target (`RuneRoomSparseVoxel` ≠ field grid) | **ADOPT_WITH_CONDITIONS/DEFER** |
| Adaptive 2:1 refinement | RD-Final | no production AMR target; slower prototype | **DEFER** |
| Elliptic CG/Jacobi/MG/MGPCG | RD-Final | no production elliptic target | **ADOPT_WITH_CONDITIONS** CG reference / **DEFER** production MG |
| SIM-LOAD/SimLoadShard/ZoneDisk/Thermal/WaterSph existing | base `edf378e7` | existing master | **ALREADY_IMPLEMENTED** (не дублировать) |
| RefreshContacts stamp-dedup / SimLoadGovernor p95 scratch / MatterInteraction CVG | prior DEFER | existing/absent | **DEFER** (нет нового UE-профиля) |
| SMS continuum / GPU-RHI / new central manager | prior/absent | — | **REJECT/DEFER/NOT_RUN** (physics FAIL, GPU NOT_RUN, manager не нужен) |

## 5. Единый handoff и порядок Codex

`FINAL-RD-INTEGRATION-HANDOFF.md` содержит provenance SHA, target-файлы/символы,
зависимости, конфликты, статус ревью, физические контракты, тесты, feature
flags, rollback, стоимость/доказательства и ограничения. Порядок интеграции
0–7: (0) preflight HEAD/диск/UE baseline/review; (1) exact remainder в
аккумуляторах с `FLedger`, сохраняя `DroppedSteps`/backlog/reset-политику;
(2) SPH C1+C2 parity+flag, C3 только cap/fallback, stepping не включать;
(3) bounded queue/generation/snapshot/event-tail/pending при реальном target,
совместимость WMS/ZoneDisk; (4) условные multirate/sleep-wake после UE-профиля;
(5) sparse/adaptive/solver только при прошедших Gate D/E и реальной точке
интеграции; (6) Matter/World и прочие ранее принятые контракты по зависимостям,
SMS continuum не внедрять до устранения физических блокеров; (7) совместная UE
валидация TerraLab (Win64, RHI 6 ГБ, save/load/replay, длительный прогон,
деградация) — **NOT_RUN**. `CODEX-INTEGRATION-PROMPT.txt` содержит конкретные
задачи, запреты и acceptance gates; внедрять всё одним коммитом не требуется.
Список «НЕ внедрять» и открытые блокеры — в handoff и `OPEN-BLOCKERS.json`.

## 6. Артефакты, команды, размеры, статусы

Артефакты: `REPORT-RU.md`, `REPORT.md`, `ALGORITHM-MATRIX.md`,
`REFERENCE-MAP.md`, `BASELINE.md`, `ACCEPTANCE.md`, `PHYSICAL-CONTRACTS.md`,
`MUTATION-RESULTS.md`, `OPEN-BLOCKERS.json`, `INTEGRATION-HANDOFF.md`,
`FINAL-RD-INTEGRATION-HANDOFF.md`, `CODEX-INTEGRATION-PROMPT.txt`,
`BENCHMARKS.json/csv`, `manifest.json`, `tools/`, `tests/test_package.py`.

Команды: см. `BASELINE.md`/`REPRODUCE.md` (clang++ 23.1.1 flags; `sparse_bench.exe`
→ 58 results + meta; `sparse_mutations.exe` → 20 mutants/18 controls;
`analyze_bench.py`; `make_mutation_doc.py`; `make_manifest.py`;
`tests/test_package.py` → RESULT: PASS). SHA пакетного commit — в `git log -1`
ветки `terralab/sparse-field-final-rd-1` и финальном ответе; база
`edf378e7...`. `git status` до/после коммита: чисто (пакет закоммичен одним
атомарным коммитом); diff production `Game/Source`: 0 файлов. Размеры
пакета/worktree — в `manifest.json` и финальном ответе (бюджет 20 МБ
соблюдён).

**Статусы:** CPU RD — **PASS_WITH_CONDITIONS_AND_RECORDED_NEGATIVES** (58
results; 20/20 mutants; 18/18 controls; S1–S12 PASS с оговорками по времени/
прототипу); UE integration — **NOT_RUN**; GPU/RHI — **NOT_RUN**; production
readiness — **PARTIAL** (только handoff, production не изменён); independent
review — **BLOCKED_REVIEW**. Не проверено: UE/RHI/GPU/VRAM профиль, реальные
production targets для sparse/adaptive/solver, полная event-tail история
snapshot, SMS физика, ARS/WMS/WGS/SAR/SPF runtime.
