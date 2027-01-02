# OWNER-DECISIONS — IMP2-03A (ревью 02B)

## Новые вопросы, поднятые ревью (требуют решения владельца)
| id | вопрос | факт ревью | статус |
|---|---|---|---|
| RV-01 | Порядок receipt ↔ физический эффект (P0-1) | receipt в ledger коммитится ДО записи в `FMaterialProfile`; краш между ними → эффект потерян, retry=Duplicate | OPEN — предложено: эффект до receipt либо двухфазный статус |
| RV-02 | Кто владеет cross-restart ключом FTxnKey (P0-2) | ledger — function-local static; после restart/сейва дубликат не распознаётся | OPEN — A durable journal или явное ограничение «in-process only» |
| RV-03 | Включение FTxnKey в реальные call-sites (P1-2) | untagged: RuneFieldSI.h:17, MaterialContactReactions.cpp:327, RunePhysicsWorldSubsystem.cpp:615 — без защиты от дублей | OPEN — cross-owner A/B/C |
| RV-04 | Потокобезопасность ledger/ProcessRecord (P1-3) | TSan: 5 data race warnings; 4 потока теряют записи (256/1600) | OPEN — мьютекс/atomic или single-thread контракт |
| RV-05 | Тест `step_size_consistent_decision` (P1-1) | сравнивает −1000 vs −10 (разные запросы), не инвариант шага; один запрос −1000: 1 шаг Refused, 100×−10 → U=0 | OPEN — переименовать/переписать тест; свойство отсутствует |
| RV-06 | Conflict при том же ключе и другом payload (P1-2/P2-5) | `Duplicate` вместо `Conflict`; Duplicate не реконсилит тело (1000 vs 1100) | OPEN |
| RV-07 | Переполнение scope-таблицы и ревизия без записи (P2-1) | `EnsureScope` алиасит последний scope; `Commit` инкрементит ревизию до проверки таблицы, bool игнорируется | OPEN — fail-closed |
| RV-08 | Телеметрия отказов (P2-2) | `RefusedEvents` и `RefusedPairEvents` двойные; сторона B не пишется при отказе обеих; `RefusedRequestJ` дублирует `RefusedRequestAJ` | OPEN — один канонический счётчик |
| RV-09 | Валидность миграции R-05 (P2-3) | принимает отрицательный baseline и несогласованный stored; `CanonRoundTripStable` — тавтология; `AnalyzeMigration` без fail-closed на NaN | OPEN |
| RV-10 | Комментарий NaN magical (P2-4) | legacy magical НЕ пробрасывает NaN (Clamp(NaN)→1 → 0.5*base); electrical legacy пробрасывает | OPEN — исправить комментарий, D-6 остаётся |

## Прежние решения (без изменений)
D-2 OPEN (модель conductivity/migration), D-6 OPEN (NaN policy), R-07 ownership OPEN (refused heat),
R-09 canonical OPEN (magical contract), new-02 OPEN (FTxnKey adoption), new-03 OPEN (ledger saturation),
new-04 OPEN (baseline EC source). Ничего не активировано; дефолты Legacy.
