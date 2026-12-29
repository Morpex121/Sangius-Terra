# REPORT · CL-020 — Переносимость шести упавших пакетов

## Что сделано

Реализован переносимый CPU-солвер `SOURCE/solve.py` (Python 3, стандартная библиотека, детерминирован,
без UE и сети), покрывающий контракт central/1:

> Построить адаптер к tests/standalone/run_standalone.py. Вернуть статусы по каждой проверке. Для отсутствующего внешнего окружения BLOCKED, расхождения с манифестом FAIL, полного совпадения PASS. Не переписывать исходные тесты.

## База

- production SHA: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
- cloud-lab SHA: `4a08187aba495364349edd74880856642bd64a55`
- контракт: central/1 (см. CONTRACT.md)

## Проверки

- эталонный пример `SOURCE/case.json`: **PASS** → `["BLOCKED", "BLOCKED", "FAIL", "PASS", "BLOCKED"]`
- граничные/негативные сценарии: **6/6**
- unittest-набор `TESTS/test_cl020.py`: **PASS**
- воспроизводимые эксперименты `EXPERIMENTS/run_all.py`: **PASS**
- время одного вызова solve: **0.65 мкс** (среднее по 200 итерациям, 1 поток)

## Инварианты, проверенные тестами

- статус ∈ {PASS, FAIL, BLOCKED}
- порядок статусов соответствует порядку проверок
- отсутствие окружения никогда не превращается в FAIL

## Математические предпосылки

- missing_* → BLOCKED (нет внешнего окружения: git, exe, csv)
- *mismatch* / *fail* → FAIL (расхождение с манифестом)
- verified / pass → PASS
- неизвестная проверка → BLOCKED

## Граничные условия

- Исходные тесты не переписываются; адаптер только отображает их исходы в статусы.
- Нечисловые / нефинансовые (non-finite) значения, булевы значения вместо чисел, отсутствующие поля → отказ (exit code 2).



## Команды воспроизведения

```bash
cd packages/CL-020
python3 -B EXPERIMENTS/run_all.py     # пишет RESULTS/
python3 -B TESTS/test_cl020.py      # unittest
echo '{"checks": ["missing_git", "missing_exe", "hash_mismatch", "verified", "missing_csv"]}' | python3 -B SOURCE/solve.py
```
