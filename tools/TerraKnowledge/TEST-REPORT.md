# TEST-REPORT —KB2 (IMP2 ingestion)

## Выполненные проверки

- `python -m unittest discover -s tests -v`: **39/39 OK** (32 теста KB1 + 7 новых `tests/test_imp2.py`).
- `python validate.py --db knowledge.sqlite --strict`: schema 2, FTS5, stale=0, conflicts=7, integrity_check=ok, foreign_key_check пуст.
- `python scenario_suite.py --db knowledge.sqlite --out scenarios.json`: **19/19** сценариев (15 KB1 + 4 IMP2), mandatory_missing=0, split_scenarios=6, max_prep=0.932 s.
- `python scenario_suite.py --db <portable.sqlite>`: **19/19** сценариев, split_scenarios=5, max_prep=0.841 s.
- `python examples/three_agents.py <db>`: 3 независимых агента, 3 пары конфликтов, repeat_imports=3 duplicate, source_unchanged=true.
- `python examples/five_agents.py <db>`: 5 агентов, claims=10, conflict_pairs=10, repeat_imports=5 duplicate, source_unchanged=true.
- `python tools/TerraKnowledge/imp2_import.py --archive <original.zip>`: SHA256/CRC verified, 414 entries, 14 nested, 63 duplicate groups, 2 UNVERIFIED quarantined, 389 staged mirror files, 180 facts, 58 edges, 7 conflicts.
- `verify_snapshot.py`: PASS 6621 checksums, 6618 provenance rows, 120 records, 23 task fixtures. Чистый клон коммита 2f604247: verify_snapshot PASS, 39/39 тестов OK, build_index 6470 документов, portable 1167 источников, 19/19 сценариев, three_agents OK.

## Покрытие требований этапа G новыми тестами

| Требование | Тест / проверка | Результат |
|---|---|---|
| Повторный импорт | test_imp2.test_02 (repeat unchanged=7), test_imp2.test_07 duplicate | PASS |
| Пересекающиеся пакеты/конфликты | test_imp2.test_03 (conflict claims/categories), test_imp2.test_07 shared conflict + existing test_05/15 | PASS |
| Устаревшие версии/устаревание | test_imp2.test_04 stale-source hide/recover; KB1 test_06/test_08/test_31/test_32 | PASS |
| Конфликтующие результаты | 7 conflicts в БД + claims + KNOWLEDGE-CONFLICTS.md + test_03/test_07 | PASS |
| Отсутствующий первичный источник | test_imp2.test_04 (context raises unknown/stale; recovery); KB1 test_24 | PASS |
| Повреждённый архив | test_imp2.test_06 SHA mismatch/unsafe path/corrupt zip; verify_archive CRC | PASS |
| Прерванный импорт/атомарность | test_imp2.test_05 broken JSON leaves previous facts; KB1 test_17/test_23 | PASS |
| Параллельная работа 3 агентов | KB1 test_30 + examples/three_agents.py executed on KB2 DB | PASS |
| Объединение независимых результатов | test_imp2.test_07 three packages sequential merge + idempotent repeat | PASS |
| Поиск новых знаний | test_imp2.test_02 find task/candidate/frontier/symbol/text/FTS | PASS |
| Доступность старых знаний | test_imp2.test_02 legacy contract + KB1 32 tests + validate strict | PASS |
| Невозможность ложного повышения статуса | test_imp2.test_01/test_03 + importer STATUS_ENUM guard (no ENGINE/UE/GPU) | PASS |

## Ограничения тестирования

Реальные UE/GPU/Windows runtime/Chaos проверки не выполнялись и здесь не заявляются. Тесты KB проверяют данные, пакеты контекста, импорт и отсутствие ложной эскалации статусов.
