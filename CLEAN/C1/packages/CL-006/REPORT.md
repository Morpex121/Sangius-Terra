# REPORT · CL-006 — Миграция World-v2 и проекций WMS

## Что сделано

Реализован переносимый CPU-солвер `SOURCE/solve.py` (Python 3, стандартная библиотека, детерминирован,
без UE и сети), покрывающий контракт central/1:

> Предложить выбор последней целой ревизии. Кортежи [ревизия, версия, валидность]. Для целой будущей версии вернуть BLOCKED без записи, иначе номер.

## База

- production SHA: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
- cloud-lab SHA: `4a08187aba495364349edd74880856642bd64a55`
- контракт: central/1 (см. CONTRACT.md)

## Проверки

- эталонный пример `SOURCE/case.json`: **PASS** → `"BLOCKED"`
- граничные/негативные сценарии: **7/7**
- unittest-набор `TESTS/test_cl006.py`: **PASS**
- воспроизводимые эксперименты `EXPERIMENTS/run_all.py`: **PASS**
- время одного вызова solve: **0.92 мкс** (среднее по 200 итерациям, 1 поток)

## Инварианты, проверенные тестами

- никогда не возвращается ревизия с версией > max_schema
- среди допустимых выбирается максимальная ревизия
- невалидные слоты игнорируются

## Математические предпосылки

- candidates = { (rev, ver) : valid == true }
- latest = argmax rev по candidates
- если latest.ver > max_schema → 'BLOCKED' (без записи)
- если candidates пуст → 'BLOCKED'

## Граничные условия

- Fonts/порядок слотов не важен: используется максимум ревизии.
- Нечисловые / нефинансовые (non-finite) значения, булевы значения вместо чисел, отсутствующие поля → отказ (exit code 2).



## Команды воспроизведения

```bash
cd packages/CL-006
python3 -B EXPERIMENTS/run_all.py     # пишет RESULTS/
python3 -B TESTS/test_cl006.py      # unittest
echo '{"max_schema": 3, "slots": [[8, 3, true], [9, 4, true]]}' | python3 -B SOURCE/solve.py
```
