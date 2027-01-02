# CONTRACTS — IMP2-03A (ревью 02B, агент A; изменений нет)

## Статус
**NO CHANGES.** Ни один файл production/дефолтов не менялся; ветка A
`terralab/convergence-impl-2-persistence` @ `4ab647e0dd83a0fea478cbe99e8b6bf56cbfad00` (не двигалась).
Зеркало `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`, porcelain=0. Ветка B — только чтение приложенных
файлов; в песочнице её worktree нет.

## Ownership (без изменений)
- **A**: durability/journal receipt (`WorldSimNative/WorldSimDedupIndex.*`, `WorldSimPersistWorker.*`,
  `WorldSimDedupPlatform.*`). **B**: физический commit/ledger (`Materials/*`, `Physics/MaterialReactions.*`).
  **C**: admission/debt/retry (`World/*`).
- Пересечений в этом окне нет: A только ревьюил приложенные файлы B.

## Проверяемые контрактные обязательства B (по его CONTRACTS.md) и факт
| Обязательство B | Проверено | Факт |
|---|---|---|
| «same key+same payload idempotent» | P-A, P-3 | только в пределах процесса; после restart применяется повторно (**P0-2**) |
| «same key+different payload conflict» | P-B | `Duplicate` вместо `Conflict`, payload не сравнивается (**P1-2**) |
| «persisted receipt before publication» | repro_p0 | receipt в ledger ДО записи эффекта; краш → эффект потерян, retry=Duplicate (**P0-1**) |
| «refusal → state unchanged, Applied=0» | 18/18 B + P-I | подтверждено |
| «refusal != lost, retry commits once» | P-P, P-R | подтверждено в процессе; после restart — нет |
| «step-size consistent decision» | P-C/P-D | не инвариант: тот же суммарный запрос, разное дробление → разный исход (**P1-1**) |
| «ledger bounded, fail-closed» | P-F, probe_rev | fail-closed на 256 да, но ревизия растёт без записи и scope алиасит (**P2-1**) |
| «untagged callers atomic, no guard» | P-G | подтверждено; untagged путь — реальный продакшн (**P1-2**) |
| thread safety | TSan | data race, 5 warnings (**P1-3**) |

## Что предложено владельцу (решения, не изменения)
1. Порядок receipt↔effect (P0-1): эффект до фиксации receipt, либо двухфазный статус.
2. Кто владеет cross-restart ключом FTxnKey (P0-2): A durable journal или B in-memory ledger.
3. Включение FTxnKey в реальные call-sites (RuneFieldSI.h:17, MaterialContactReactions.cpp:327,
   RunePhysicsWorldSubsystem.cpp:615) — cross-owner.
4. Потокобезопасность ledger (P1-3): мьютекс/atomic или явный single-thread контракт.
5. Исправить имя/содержание теста step_size (P1-1).
6. D-2, D-6, R-07 ownership, R-09 canonical, new-02/new-03/new-04 — остаются OPEN (без изменений).
