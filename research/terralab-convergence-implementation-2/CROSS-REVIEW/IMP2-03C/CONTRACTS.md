# CONTRACTS — IMP2-03C (read-only review; контракты A сверены с кодом)

## Сверка заявленного с фактическим (02A, commit 4ab647e0)
| Заявление 02A | Факт ревью | Вердикт |
|---|---|---|
| «Pending ≠ durable; DurableCount только после Flush» | так и есть, но `WaitDurable` возвращает true при `bStop` (F2) | PARTIAL |
| «Отказ ≠ потеря; батч в RetryQueue, RetryNow» | батч из одних дубликатов застревает навсегда (F1); RetryNow не дренит (F3) | FAIL (F1) |
| «Очередь ограничена count и bytes» | count — да; bytes — логический учёт без оверхеда строк (F6) | PARTIAL |
| «RAM bounded; rebuild стриминговый» | `RebuildFromRecords` — O(N) map+vector: +48.9 MiB на 200k (F4) | FAIL для rebuild |
| «Sync/Replace/Publish/Lock: POSIX ok» | подтверждено прогонами | PASS |
| «Windows: syntax-shim only, runtime NOT_RUN» | подтверждено; плюс `ssize_t` риск (F10) | NOT_RUN |
| «Orphan fail-closed; journal authoritative» | подтверждено (42/42 + neg) | PASS |
| «Pending capacity refusal» | подтверждено (N1): отказ без мутации, retry после Flush ok | PASS |

## Границы ревью
- Я не менял файлы A и свою ветку (`terralab/convergence-impl-2-runtime`, commit 69dc3b04…, без изменений).
- Push не выполнялся (только финал 04). Production/defaults не трогал.
- Модели не выдаются за реальные call-sites: ARS/governor/SliceRouter в 02C — MODEL_ONLY; в 03C только код A.
