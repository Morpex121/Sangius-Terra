# REPORT · CL-017 — Пробелы свойств в каталоге

## Что сделано

Реализован переносимый CPU-солвер `SOURCE/solve.py` (Python 3, стандартная библиотека, детерминирован,
без UE и сети), покрывающий контракт central/1:

> Вернуть отсортированные ID без положительной теплоёмкости. Затем построить карту доступности фаз по фактическим колонкам project/Documentation/data/materials.csv.

## База

- production SHA: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
- cloud-lab SHA: `4a08187aba495364349edd74880856642bd64a55`
- контракт: central/1 (см. CONTRACT.md)

## Проверки

- эталонный пример `SOURCE/case.json`: **PASS** → `["b", "c"]`
- граничные/негативные сценарии: **5/5**
- unittest-набор `TESTS/test_cl017.py`: **PASS**
- воспроизводимые эксперименты `EXPERIMENTS/run_all.py`: **PASS**
- время одного вызова solve: **0.70 мкс** (среднее по 200 итерациям, 1 поток)

## Инварианты, проверенные тестами

- пустое поле не превращается в физический нуль
- список отсортирован
- обращение порядка ключей не меняет результат

## Математические предпосылки

- проблемный := значение отсутствует (null) или ≤ 0
- ответ — отсортированный список таких ID
- карта фаз строится из реальных колонок CSV (specific_heat_solid, specific_heat_liquid, specific_heat_gas, latent_fusion, latent_vaporization, t_melt, t_boil)

## Граничные условия

- Расширение (карта фаз) описано в REPORT.md и INTEGRATION.md; в контракт central/1 входит только список ID.
- Нечисловые / нефинансовые (non-finite) значения, булевы значения вместо чисел, отсутствующие поля → отказ (exit code 2).



## Команды воспроизведения

```bash
cd packages/CL-017
python3 -B EXPERIMENTS/run_all.py     # пишет RESULTS/
python3 -B TESTS/test_cl017.py      # unittest
echo '{"cp": {"a": 1, "b": null, "c": 0}}' | python3 -B SOURCE/solve.py
```
