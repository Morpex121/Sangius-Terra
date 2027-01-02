# REPORT — TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-03A (ревью 02B, агент A)

**Роль: read-only ревью снимка 02B (B, `e2ae3742…`). Мои ветки/дефолты не менялись. Push не выполнялся.**
**Вердикт: 02B НЕ ГОТОВ к принятию как «атомарный/durable receipt» — 2×P0, 3×P1, 5×P2.**
Реальные достижения B подтверждены (18/18 canon, 18/18 legacy воспроизведены), но заявленные
свойства идемпотентности/атомарности/step-инвариантности **не выполняются** в сценариях, которые
драйвер B не проверяет.

Среда: g++ (Debian 14.2.0-19) 14.2.0, `-O2 -std=c++20 -ffp-contract=off -fno-fast-math`, 2 vCPU,
1982 MiB, без UE/GPU/Windows/root. Время окна: старт 12:44, упаковка 13:00 (+05).

## 0. Переупаковка 02A (сделано первым действием)
`TL-IMP2-02A-RECOVERED.zip` — SHA256 `66fe28282857c72ab2fef063df5c5f1e4172bf3a2dd30101c9502404674d92e3`,
CRC32 `4c7cfaf2`, 16 613 320 Б, **27/27 SHA256SUMS OK**.
Причина расхождения `391cc348…` vs `9a2e0c7f…`: первая упаковка этапа 02A содержала в REPORT.md
устаревшие числа прогона 120k (`0.34 µs / +3.5 MiB`, взятые из 20k), затем они были исправлены на
измеренные (`1.912 µs / 233 мс / +4.2 MiB`), SHA256SUMS перегенерирован и архив пересобран → это и есть
объявленный `9a2e0c7f…`. Все остальные файлы (SOURCE-CHANGES, CODE, PATCHES, LOGS, BASELINE.json,
CHANGES.tsv, CONTRACTS, TESTS, LIMITATIONS, OWNER-DECISIONS, CHECKPOINT) между сборками идентичны;
различались только REPORT.md и SHA256SUMS. Source не менялся, добавлен `RECOVERED-NOTE.md`,
SHA256SUMS перегенерирован по всем payload кроме себя. Эксперименты не повторялись.

## 1. Что я реально проверил
- Аутентичность снимка: SHA256 приложенных `MaterialConductivityContract.h` / `MaterialHeatDebitContract.h`
  = `5fdb0c19…` / `9a86a577…` — **совпали** с `new_sha256` из CHANGES.tsv B.
- Воспроизвёл драйвер B (verbatim) — **18/18 canon, 18/18 legacy**, rc=0 (`LOGS/repro_b_*.log`).
- Написал 24 adversarial-пробы против тех же заголовков (`PROBES/probe_review_02b.cpp`) — 24/24.
- 6 проб misc, 3 пробы receipt→effect, TSan-прогон, минимальный репродьюсер P0.
- Реальные call-sites в зеркале (read-only, `git show 0c4a83f4:…`): номера строк подтверждены.

## 2. Findings

### P0-1 — Receipt коммитится ДО физического эффекта; краш между ними теряет эффект навсегда
- **Где:** `MaterialHeatDebitContract.h:485` (`L.Commit(...)` внутри `CommitPairAtomic`),
  `:370` (`L.Commit(...)` внутри `CommitAtomic`); call-site `MaterialReactions.cpp`
  `ApplyContactReactionImpl` (в снимке: `if (Commit.Status != Committed) return;` → потом
  `ApplyCommittedEnergy`). Модель call-site — `PROBES/probe_receipt_effect.cpp`.
- **Repro:** `RESULTS/repro_p0` / `LOGS/minimal_repro_p0.log`:
  `commit1 status=0 newA=500 newB=700` → (процесс умирает до записи в тело) → `replay status=2 (Duplicate)
  appliedA=0.0 appliedB=0.0`. Тело навсегда остаётся с U=100, событие применено 0 раз, но ledger
  содержит запись «Committed».
- **Почему это важно:** контракт IMP2 требует «persisted receipt before publication» — но у B
  receipt (in-memory ledger) и физический эффект (запись в `FMaterialProfile`) **не атомарны**:
  commit в ledger идёт первым, запись в тело — после. При падении между ними повтор блокируется как
  Duplicate. Плюс `ApplyContactReactionImpl` не сбрасывает `ContactReactionProgress` при Duplicate →
  прогресс остаётся 1.0, событие больше не переиграть (`probe_receipt_effect` #2).
- **Severity:** P0 (потеря принятого физического эффекта; ложное «durable»).
- **Предложение владельцу:** перенести ledger-запись ПОСЛЕ применения эффекта, либо ввести
  двухфазный статус (Reserved→Applied) с откатом; вызывающий код должен применять эффект до
  фиксации receipt (или A предоставляет durable-receipt API, а B вызывает его после записи).

### P0-2 — Идемпотентность не переживает restart: ledger — function-local static
- **Где:** `MaterialHeatDebitContract.h:309-313` (`static FAtomicLedger Ledger;`), `:113-116`
  (`static FRefusalRecord Rec;`).
- **Repro:** `PROBES/probe_review_02b.cpp` P-A: `first=Committed second=Committed secondNew=1200`
  после `ResetAtomicLedger()` (модель рестарта процесса) — тот же ключ применяется ВТОРОЙ раз.
  P-3 в `probe_receipt_effect`: `U_after_first=500 → U_after_restart_replay=900`.
- **Почему:** ledger живёт только в памяти процесса; после рестарта/восстановления из сейва
  дубликат не распознаётся, а `ResetAtomicLedger()` в самом контракте делает сброс доступным
  (и вызывается в тестах). Заявление «retry with the same key commits once» верно только в
  пределах одного процесса без сброса.
- **Severity:** P0 для свойства «idempotent across restart» (B сам его заявляет в CONTRACTS §K4/K7).
- **Предложение:** либо явно ограничить гарантию «single-process, in-memory» (и убрать из
  формулировок «durable/idempotent»), либо привязать ledger к durable-хранилищу A (FTxnKey →
  A's journal), с восстановлением при старте. Владельцу: решить, кто владеет cross-restart ключом.

### P1-1 — `step_size_consistent_decision` — не инвариант шага (подтверждено)
- **Где:** драйвер B `driver_imp202b.cpp` (приложен) — `CommitPairAtomic(100,-1000,…)` vs
  `CommitPairAtomic(100,-10,…)`; контракт `MaterialHeatDebitContract.h:71-87` (`CanExchange`).
- **Repro:** P-C/P-D: один и тот же суммарный запрос −1000 J: одним шагом → `Refused` (U остаётся 100);
  100 шагами по −10 J → 10 коммитов, applied −100, U=0. То есть **решение зависит от размера шага**
  при равном суммарном запросе; тест B сравнивает два РАЗНЫХ запроса (−1000 и −10), а не один запрос
  на двух шагах.
- **Severity:** P1 (ложное имя/покрытие теста; риск принять «инвариант» за доказанный).
- **Предложение:** переименовать тест в `refusal_depends_on_request_magnitude` и добавить честный
  тест на шаг: один и тот же суммарный запрос, разное дробление; зафиксировать, что свойство
  отсутствует, либо ввести накопление/долг (зона C).

### P1-2 — Untagged callers: нет защиты от дублей и нет записи в ledger (реальные call-sites)
- **Где:** `MaterialProfile.cpp:367` (`AddHeatEnergy(dQ, mass_kg)` из `ApplyFieldDelta`),
  `MaterialProfile.cpp:363-368`; реальные вызовы: `Runes/RuneFieldSI.h:17` (→`ApplyFieldDelta`),
  `Materials/MaterialContactReactions.cpp:327`, `Runes/RunePhysicsWorldSubsystem.cpp:615`
  (→`ApplyContactReaction` без ключа); `MaterialProfile.h:110` `ApplyFieldDelta(...)` без ключа.
- **Repro:** P-G: два одинаковых untagged вызова → `Committed/Committed`, `EntryCount=0`,
  суммарно 200 J (оба применились). P-A/P-B: даже tagged-путь при разных payload даёт `Duplicate`
  (нет Conflict), и `Duplicate` не возвращает вызывающему признак расхождения.
- **Severity:** P1 (untagged путь — тот, что реально используется в продакшене).
- **Предложение:** владельцу — включить `FTxnKey` в реальные call-sites (cross-owner: RuneFieldSI,
  MaterialContactReactions, RunePhysicsWorldSubsystem) или явно задокументировать, что untagged
  путь не идемпотентен; ввести Conflict при том же ключе и другом payload.

### P1-3 — Ledger/refusal record не потокобезопасны (data race подтверждён TSan)
- **Где:** `MaterialHeatDebitContract.h:309-313`, `:113-116`, `:286-306` (`Commit`), `:278-285` (`Find`).
- **Repro:** `PROBES/probe_race_tsan.cpp` под `-fsanitize=thread`: **5 WARNING: ThreadSanitizer**
  (`LOGS/tsan_race.log`, первая — `Find` :280 ← `CommitAtomic` :328, гонка с записью в `Commit`).
  P-O: 4 потока × 400 тегированных коммитов → `sumCommitted=256 expected=1600 EntryCount=256
  LedgerFullEvents=1341` — счётчики и таблица теряют записи.
- **Severity:** P1 (контракт вызывается из игровых потоков; без мьютекса/atomic — UB).
- **Предложение:** мьютекс/atomic вокруг ledger и ProcessRecord (или thread_local), либо явно
  задокументировать «single-thread only» и проверять это assert'ом.

### P2-1 — `EnsureScope` при переполнении возвращает ПОСЛЕДНИЙ scope (алиасинг ревизий)
- **Где:** `MaterialHeatDebitContract.h:261-273` (`return Scopes[MaxScopes - 1];`).
- **Repro:** P-E: после 64 scope коммит в scope 64 инкрементирует ревизию scope 63
  (`scope63 rev 1→2`, `CurrentRevision(64)=0`, `R.Revision=2`). P-2: ревизия растёт даже когда
  запись не сохранена (`Commit` :289 инкрементирует `S.Revision` ДО проверки `EntryCount < MaxEntries`
  :292; возврат bool игнорируется на :370/:485).
- **Severity:** P2 (bounded-таблица; но тихо портит ревизию и ломает revision-guard).
- **Предложение:** при переполнении scope-таблицы возвращать отказ (fail-closed), не алиасить;
  инкремент ревизии делать только после успешной записи; проверять bool-возврат `Commit`.

### P2-2 — Счётчики отказов двойные и неполные
- **Где:** `:444-457` (`RecordRefusal(...)` + `++RefusedPairEvents` + `RefusedRequestAJ/BJ`).
- **Repro:** P-J/P-K: пара с отказом обеих сторон → `RefusedEvents=1`, `RefusedPairEvents=1`,
  `RefusedRequestAJ=1000`, `RefusedRequestBJ=0`, `RefusedSecondSideEvents=0` — сторона B не
  зафиксирована, а сумма двух счётчиков даёт 2 на один отказ; `RefusedRequestJ` (одиночный) и
  `RefusedRequestAJ` дублируют одни и те же джоули (`probe_misc`).
- **Severity:** P2 (телеметрия, не поведение).
- **Предложение:** один канонический счётчик отказа + отдельные per-side поля, документировать,
  что `RefusedEvents` включает парные.

### P2-3 — Миграция R-05 принимает невозможные входы; `CanonRoundTripStable` — тавтология
- **Где:** `MaterialConductivityContract.h:154-162` (`TryMigrateLegacyToCanon`), `:166-171`.
- **Repro:** P-L: `TryMigrateLegacyToCanon(55.1, 0.5, -5, true, out)` → true, `out=-5`;
  `(9999, 0.5, 58, true)` → true, `out=58` (никакой проверки согласованности stored/baseline).
  P-M: `CanonRoundTripStable(NaN,0.5)` / `(Inf,…)` / `(-100,…)` → **всегда true** (сравнивает
  вызов сам с собой). `AnalyzeMigration(NaN,…)` → `legacySigma=nan`, `deltaRel=nan` (нет fail-closed,
  в отличие от `EffectiveSigma`).
- **Severity:** P2 (helper помечен opt-in/analysis-only, но заявлен как гейт «no hidden jump»).
- **Предложение:** валидировать baseline ≥ 0 и согласованность (stored ≤ baseline), сделать
  roundtrip реальной проверкой (два разных пути/повторное чтение), добавить fail-closed в анализ.

### P2-4 — Комментарий про NaN в magical legacy неверен
- **Где:** `MaterialConductivityContract.h` (секция `MagicalConductivityContract`, комментарий
  «legacy … NaN propagates»).
- **Repro:** `probe_misc`: `EffectiveSigma(2, NaN, LegacyHalvedAtFullOx) = 1.0` (finite), потому что
  `ClampFMath(NaN)` → 1; в electrical legacy NaN действительно проходит (2 * (1-NaN)=NaN).
  То есть legacy magical НЕ пробрасывает NaN — он даёт половину base.
- **Severity:** P2 (документация/ожидание; поведение — legacy, не менять без D-6).
- **Предложение:** исправить комментарий; D-6 (NaN policy) остаётся открытым.

### P2-5 — `Duplicate` не восстанавливает состояние тела (stale caller state)
- **Где:** `MaterialReactions.cpp` `ApplyContactReactionImpl` (`if (Commit.Status != Committed) return;`).
- **Repro:** P-H: ledger хранит 1100, тело восстановлено из сейва на 1000; повтор того же ключа →
  `Duplicate` возвращает `NewEnergyJ=1100`, но `AppliedDeltaJ=0`, и вызывающий ничего не пишет →
  тело остаётся 1000, а ledger «знает» 1100. Расхождение ledger/тело.
- **Severity:** P2 (связано с P0-1/P0-2; отдельный симптом).
- **Предложение:** при Duplicate возвращать признак «уже применено» и/или энергию для
  реконсиляции, либо не считать ledger авторитетом по состоянию тела.

## 3. Что подтверждено как корректное (не оспариваю)
- R-05 числа: stored 55.1, legacy 27.55, canon 52.345, rel 0.9 — воспроизведено (`P-S`).
- Legacy-арифметика совпадает с Alpha05: 0/30 расхождений (`P-N`); clamp telemetry 900 J (`P-V`).
- Canon fail-closed на NaN/Inf/overflow для debit: `NaNBase/NaNHeat/InfHeat/overflow/-Inf` → Refused
  (`P-I`); legacy NaN пробрасывается как задокументировано.
- Отказ не потребляет ключ и не двигает ревизию: `P-P`, `P-R` (`revAfterRefusal=0`).
- Stale-revision отказ без мутации: `P-Q`.
- Entry table fail-closed на 256: `P-F` (committed 256 / refused 44).
- Magical legacy bit-identical 0/36, коэффициенты 2→1.5→1, независимость от electrical (0.75/0.5/0.95),
  canon fail-closed — воспроизведено.
- Coarse/fine 1000 vs 100×10 J, энергия/масса, remote state — воспроизведено (18/18).

## 4. Честно о границах ревью
- Снимок 02B приложен как plaintext-файлы + драйвер + логи; **git-ветки B в песочнице нет**
  (`terra-impl-B2` отсутствует), поэтому diff я проверял по приложенным файлам и их SHA256,
  а не через `git diff` ветки. `e2ae3742…`/`971cf1db…` как коммиты не верифицированы локально.
- `MaterialProfile.cpp` / `MaterialReactions.cpp` в снимке — это `MaterialProfile.h` и
  `MaterialReactions.cpp` из приложенных файлов; строки call-sites сверены с зеркалом `0c4a83f4`
  (`MaterialProfile.cpp:363,367`, `MaterialContactReactions.cpp:327`, `RuneFieldSI.h:17`,
  `RunePhysicsWorldSubsystem.cpp:615`).
- Драйвер B моделирует call-sites line-for-line (в песочнице нет UE-заголовков); контрактные
  заголовки — реальные, SHA совпал с CHANGES.tsv B.
- UE/UHT/Chaos/GPU/Windows/soak — **NOT_RUN**. 1M/10M — не запускались. Push — не выполнялся.
- Ветку B и свою production/дефолты не менял; зеркало `0c4a83f4`, porcelain=0.
