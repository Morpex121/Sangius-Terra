# OPUS-INDEPENDENT-RD-1

Независимое исследование Adaptive Matter / Sangius Terra / TerraLab (сессия Opus, 2026-12-29).

Базы: production `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`,
cloud-lab `4a08187aba495364349edd74880856642bd64a55`,
ветка Qwen `terralab/cross-system-validation-rd-1` (40b21ac, клонирована во временный каталог, не входит в архив).

## Читать сначала

1. `OWNER-SUMMARY-RU.md` — итог.
2. `SPH-BOUNDARY-RESEARCH.md` — главный результат по CL-001.
3. `ORIGINAL-IDEAS.md` — идеи и их оценка.
4. `RESEARCH-PRIORITIES.md` — что делать дальше.

## Документы

| файл | что |
|---|---|
| OWNER-SUMMARY-RU.md | сводка для владельца |
| ARCHITECTURE-CRITIQUE.md | критика архитектуры |
| PHYSICAL-CONTRACTS-REVIEW.md | обзор физических контрактов |
| ORIGINAL-IDEAS.md | оригинальные идеи + скоринг по 6 критериям |
| RESEARCH-PRIORITIES.md | приоритеты |
| SPH-BOUNDARY-RESEARCH.md | граничные условия SPH (CL-001) |
| CONSERVATION-ARCHITECTURE.md | перенос экстенсивных величин (D-001) |
| THERMODYNAMIC-CYCLE.md | замкнутый цикл вода/пар/работа |
| ELECTROMAGNETIC-RESEARCH.md | минимальная модель поля |
| UNIFIED-ADAPTIVITY.md | единая адаптивность через время релаксации |
| LIMITATIONS.md | честные ограничения |
| HAIKU-IMPLEMENTATION-TASKS.md | задания Haiku |
| QWEN-VALIDATION-TASKS.md | задания Qwen |
| CODEX-INTEGRATION.md | задания Codex (UE) |

## Прототипы и тесты

```
PROTOTYPES/sph_boundary/   sph_boundary.cpp (варианты граничной модели), run_experiments.py
PROTOTYPES/conservation/   conservation.py (оператор переноса)
PROTOTYPES/thermo/         thermo_cycle.py (замкнутый цикл)
PROTOTYPES/em/             em_minimal.py (парные силы, леджер поля)
PROTOTYPES/adaptivity/     activity.py (планировщик по времени релаксации)
TESTS/test_opus.py         23 проверки, все PASS
RESULTS/summary.json       результаты проверок
RESULTS/sph_boundary.json  матрица моделей × геометрий
```

## Воспроизведение

```bash
cd <workspace>/OPUS-INDEPENDENT-RD-1
python3 -B TESTS/test_opus.py          # сам соберёт C++-порт при необходимости
python3 PROTOTYPES/conservation/conservation.py
python3 PROTOTYPES/thermo/thermo_cycle.py
python3 PROTOTYPES/em/em_minimal.py
python3 PROTOTYPES/adaptivity/activity.py
```

Требуется: Python 3 (stdlib), g++ (C++17). Без сети, без UE, без GPU.
