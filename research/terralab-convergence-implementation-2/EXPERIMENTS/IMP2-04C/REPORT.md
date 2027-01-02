# REPORT — IMP2-04C (окно 90–110)

**Итог: P0 FIXED, P1-1/P1-2/P1-3/P1-4 FIXED/PARTIAL по списку; P2-1 уже был исправлен в 02C; P2-2/P2-3 остаются PARTIAL/BLOCKED (owner).
UE/GPU/Chaos/Windows runtime NOT_RUN. Production defaults не менялись (ResidentBound=0, BacklogCap=0).**

## 0. Ветка и коммиты
- pinned base `0c4a83f4…`; prior commit 02C `69dc3b044b6b0570a9553ff0b521b3125cf5e1dd` (header `5e1c167c…`);
  **new final commit `90ca8b95a7724813835c436000a534d5fa701a8c`** (header `b388590b7b9706abc5e22b4ade360821135882b9d92b93e0f66b260c7758de98`);
  ветка `terralab/convergence-impl-2-runtime`, worktree `sandbox/terra-impl2-C`; изменён один файл
  `project/Source/Game/World/TerraWakeCascade.h` (+69/-31).
- Предложенный B заголовок (`544aaa37…`) — это 02C + ровно 3 хунка P0 (merge bits, reset cursor, rewalk). Интегрирован
  минимально, затем добавлены P1-фиксы. B-заголовок **не применялся как production fix**: copy/rewalk — осознанный
  компромисс (лишние repeat enqueues), зафиксировано в LIMITATIONS/OWNER-DECISIONS.

## 1. Статусы дефектов B (03B) — FIXED/PARTIAL/BLOCKED
| id | статус | было (02C, repro B) | стало (90ca8b9) | repro / повтор |
|---|---|---|---|---|
| **P0-1** stale ResumeBits/cursor теряет wake bit на re-admission | **FIXED** | minimal V4 bound2: `masks=3,3,2,3`; 5000: `diffs=32/5000, lost=74, zero_refusal=11` | `masks=3,3,3,3`; **`diffs=0/5000, lost_bit_instances=0, zero_refusal=0`** | `CODE/b_repro.cpp` (те же сиды 31337), `LOGS/run_b_repro_OLD_02C.log` → `LOGS/run_b_repro.log` |
| **P1-1** DeferredEdges вакуумный (bServed не присваивается) | **FIXED** | `max_deferred=0` (bound16 fanout200) | **`max_deferred=183`** (bound16), `195` (bound4), `199873` (200k) — считается по `bResume/ResumeCursor`, O(V), без аллокаций | `LOGS/run_b_repro.log`, `run_ext_04c.log`, `run_scale_200k.log` |
| **P1-2** CountLostOrInconsistent ложный positive | **FIXED** | `after_serve=0 after_readmit=2` | **`after_serve=0 after_readmit=0`**; инвариант битовый (`Pending[I]&Seen[I]`), `Distinct==Live` | `LOGS/run_b_repro.log` |
| **P1-3** раздельные age ticks/seq, включая resume debt | **FIXED (debt aged) / PARTIAL (mixed alias)** | resume-работа без возраста и без долга | `ResumeTick/ResumeSeq` (O(V), фиксированы Resize); `OldestPendingAgeTicks/Seq` сканируют и resume-вершины; E5: `deferred_after1=8 resume_debt=1 ticks 0→5`; **legacy `OldestPendingAge()` оставлен как mixed alias** для старых тестов | `run_b_repro.log` P1-3, `run_ext_04c.log` E5 |
| **P1-4** cap services vs enqueues | **PARTIAL** | `max_services=1, max_enqueue=1831` | services ≤ BudgetCap, замер `MaxAcceptedPerDrain` (честно): при bound64 `max_accepted_per_drain=64`, 200k bound64 → `127` (два прохода: 64+64). Cap enqueues не вводился — менял бы fairness/budget без теста | `run_b_repro.log` P1-4, `run_ext_04c`, `run_scale_200k` |
| **P2-1** метка C11 перевёрнута | **FIXED (ранее, 02C)** | `index_refused=0` при отказе | в 02C уже `int(!Ok)` → `index_refused=1, partial_visitors=0` | `driver_02c` C11, `LOGS/run_driver_02c.log` |
| **P2-2** SliceRouter.cpp:113 игнорирует возврат, нет retry | **BLOCKED** | подтверждено; безопасно только при default OFF | **не менял** (cross-owner; заявлять retry выполненным без теста нельзя). Production default OFF сохранён | ADAPTERS_MODEL_ONLY / OWNER-DECISIONS |
| **P2-3** bounded меняет число сервисов на вершину | **PARTIAL (документировано)** | drained_diff=259/2000 | `drained_diff=893/5000, repeats_diff=698/5000` на 5000 сидах B (re-walk даёт repeat enqueues; биты не теряются) | `run_b_repro.log`; формулировка «each bit crosses each vertex once» — в CONTRACTS |

## 2. Что изменено в заголовке (минимально)
1. `ExpandVertex`: при `bResume[V]` уже 1 — `ResumeBits[V]|=Bits`, cursor не сбрасывается (merge); при завершении сбрасываются `bResume/ResumeBits/ResumeCursor`.
2. `Drain` (bounded): `WalkBits = bResume[I] ? Bits|ResumeBits[I] : Bits`, `ResumeCursor[I]=0`, `ExpandVertex(I,WalkBits,Cur)` (rewalk без потери).
3. `DeferredEdges()` — по `bResume/ResumeCursor` (O(V)); добавлен `ResumeDebtCount()`.
4. `ResumeTick/ResumeSeq` (фиксированные массивы Resize), учитываются в `OldestPendingAgeTicks/Seq` и `MemoryReport.FixedArrayBytes`.
5. `CountLostOrInconsistent()`: битовая проверка `Pending&Seen`, `Distinct==Live`, `SeenTargets<=Live`.
6. `Drain`: счётчик `MaxAcceptedHit` → `MaxAcceptedPerDrain()` (enqueue-работа честно), в обоих путях.
7. `OldestPendingAge()` заменён на mixed alias `max(ticks,seq)` — поведение для старых тестов сохранено.

## 3. Регрессии и метрики (raw в `LOGS/`)
- `driver_02c`: **34/34 PASS** rc=0; `bounded_frontier_01c`: **35/35**; `driver_imp02c`: **41/41**; `regress_04c`: **5/5**; `ext_04c`: **11/11**.
- `b_repro` (B-сиды): differential **0/5000**; P1-1 195; P1-2 0/0; P1-3 ticks 7 → resume debt; P1-4 services 1 / accepted 64.
- `scale_200k` (fanout 200k, bound 64): `all=1 missing=0 bad=0 max_res=64 max_def=199873 drained=200001 max_services=64 max_accepted_per_drain=127 steps=3126`.
- `ext_04c`: E1 fanout200 bound4 (def 195, all, 0 bad); E2 deep chain 2000 bound2 bits=3 (drained 2001); E3 wide 5000 bound8 bits=7; E4 cycle/dup/counters (req=7 acc=5 rep=2 drained=4, bits=3,3,3,3, identity ok); E5 resume debt aged; E6 admitted/refused/pending раздельно (acc=2 ref=1 pend=2); E7 MODEL_ONLY remote/visual независимы.
- Bits проверялись, не только count: min-репро и E2/E3/E4 сверяют `Mask(i)` полностью.
- 1M НЕ запускался (время окна: 200k + 5000 сидов + deep/wide; зафиксировано LIMITATIONS).

## 4. Сборка и проверки патчей
- `PATCHES/IMP2-04C-cumulative-from-pinned-base.patch` (`0c4a83f4..HEAD`): `apply --check` OK на чистом клоне → header `b388590b…`.
- `PATCHES/IMP2-04C-delta-from-imp1-69dc3b04.patch`: `apply --check` OK на клоне в `69dc3b04` → header `b388590b…`.
- `PATCHES/IMP2-04C-runtime.bundle`: `git bundle verify` OK (требует `0c4a83f4`).
- `SOURCE-CHANGES/World/TerraWakeCascade.h` = точный файл.

## 5. Push — честно
`origin` в worktree = `sandbox/alpha05-mirror` (локальный mirror, **НЕ GitHub**). `git push origin terralab/convergence-impl-2-runtime`
выполнен (rc=0, новая ветка в mirror). **Это локальный push, не GitHub**. Force/merge не выполнялись, токены не
запрашивались. Bundle и патчи сохранены на случай недоступности remote.
