# GATE C — независимые офлайн эксперименты (Python CPU)

Статус Gate C: **PASS (offline CPU only)**. UE/UBT/GPU/RHI не запускались; lease не запрашивался.
Критерии — из замороженного `SPEC.json` (change_log пуст, критерии не подгонялись).

## Как воспроизвести

```powershell
cd C:\Users\Hasee\Desktop\projekt\Game-WorldSimulation-RD1\Game\docs\WORLD-SIMULATION-RD-1
python scripts/run_all
python scripts/make_manifest.py
python scripts/verify_manifest.py
```

- `scripts/run_all`: unittest discovery (33 теста) + `python -m worldsim.benchmark --outdir evidence/raw` + `evidence/raw/reproducibility.json`.
- Выход: `tests_exit=0`, `benchmark_exit=0`, `exit_code=0`.
- Два независимых прогона `run_all`: digest `reproducibility.json` совпал бит-в-бит —
  `e09bfd0a61cc95b92ae47831322fcc5abe3869b129f7040335dc90dededfbf41`;
  wall time 118.360 s и 128.733 s (бюджет ≤180 s выполнен).
- Среда: Windows 10 19045, Python 3.14.7, i5-10200H (4/8), 31.8 GB RAM; снимок — `evidence/raw/env.json`.
- Все сырые данные — `evidence/raw/*.json`, логи — `evidence/tests.log`, `evidence/run-all.log`, `evidence/raw/benchmark.log`.

## Что проверено (33 теста, все OK)

| Модуль | Тесты | Ключевой измеренный результат | Evidence |
|---|---|---|---|
| worldgen | 4 | 4 seed → 4 хэша; 3 перестановки порядка чанков дают тот же `state_hash`; 4 разрешения дают бит-в-бит одинаковую высоту в общих точках; seed=1337: 848 чанков, 8 поселений, 40 событий истории | `evidence/raw/worldgen.json` |
| events | 7 | snapshot@seq2+tail == full replay (`2a09b5f8…`); дубликат append `duplicate_noop`; повторный apply no-op; конфликт ключа/out-of-order/подмена payload отвергнуты; миграция v1→v2 сохраняет ID и числа, идемпотентна, неизвестная версия fail-closed; порядок загрузки не влияет на hash | `evidence/raw/events.json` |
| region | 4 | x0=-50 м, v=20 м/с, x(10)=150 м; пересечение x=0 ровно 1 раз в t=2.5 с; 6 точек save/load (0.1…5.0 с) дают тот же финальный hash; выгрузка/загрузка региона не дублирует объект; cargo=50 кг сохранён | `evidence/raw/region.json` |
| store | 3 | 6 точек сбоя × 5 испытаний = 30/30 восстановили последнее подтверждённое поколение; повреждённый последний без резерва → `StoreCorrupt`; повреждённый последний с prev-manifest → откат к A; хранилище только в OS temp `worldsim-rd-store-*` | `evidence/raw/store.json` |
| economy | 5 | single-tank event vs аналитика: ошибка 0 (≤1e-9) на 4 случаях; цепь: event-driven 4 шага, ledger residual 0; full tick ошибки 6.58e-3 (3600с), 1.10e-3 (600с), 1.10e-4 (60с), 1.83e-5 (10с), 1.83e-6 (1с) — все ниже порогов и строго убывают; causal trace: root `grain_field`, путь `[bread_ration_sink,bakery,mill,grain_field]`, дефицит 32400 кг, конверсия 43200 кг зерна, начало 207360 с; 20 mixed active↔remote расписаний: clock error 0, residual 1.59e-16, state error 1.16e-5 (≤1e-3) | `evidence/raw/economy.json` |
| agents | 4 | event-driven 40 агентов: 5556 действий, 167400 раб-с, 46 приёмов пищи, max AP/сутки=24, max решений/кадр=32, ledger еды residual 0; full tick dt=60/10/1: ошибка 0,0,0 при порогах 0.10/0.03/0.01; N=100/400/1600: шаги 13875/55503/222058, отношение к full_tick(N=1600,dt=10) 0.0161 ≤0.05; p50 event-driven N=1600 2.00 s | `evidence/raw/agents.json` |
| society | 5 | 32 seed × 3650 суток × 2 империи; ledger residual ≤ 8.3e-15; Life: 8 collapse / 22 stagnant / 2 thrive; Death: 20 collapse / 10 stagnant / 2 thrive (нет жёстко заданного победителя); при `policy_feedback=False` social weight ×2.5 не меняет physical hash, но меняет оценки; cost probe: 14600 итераций для pop 1e5 и 1e8, p50 0.163 с vs 0.181 с (≤5×) | `evidence/raw/society.json` |
| mutations | 1 (11 субпроцессов) | 11/11 мутантов уронили целевые инвариант-тесты (10 обязательных + causal-root) | `evidence/raw/mutations.json` |

## Сравнение моделей (экономика, горизонт 7 суток)

| Модель | Шагов | Ошибка отн. oracle | p50, s | p95, s | Peak tracemalloc |
|---|---|---|---|---|---|
| event-driven | 4 | 0 | 0.000244 | 0.000252 | 6025 B |
| full tick 3600 s | 168 | 6.58e-3 | 0.000802 | 0.000837 | — |
| full tick 600 s | 1008 | 1.10e-3 | 0.00446 | 0.00594 | — |
| full tick 60 s | 10080 | 1.10e-4 | 0.0792 | 0.0809 | 4947 B |
| full tick 10 s | 60480 | 1.83e-5 | 0.429 | 0.473 | — |
| full tick 1 s | 604800 | 1.83e-6 | 3.98 | 4.25 | 4965 B |
| aggregated 1 h | 168 | 6.58e-3 | 0.000924 | 0.000946 | — |
| aggregated 6 h | 28 | 3.95e-2 | 0.000221 | 0.000230 | — |
| aggregated 1 сут | 7 | 0.158 | 0.000125 | 0.000137 | — |

Вывод: event-driven точен и на 5 порядков дешевле fine full tick по числу шагов (4 против 604800; p50 0.24 мс против 3.98 с); coarse aggregated дешевле full tick, но ошибка растёт с шагом (6.6e-3 при 1 ч, 0.158 при сутках) — агрегат допустим только с явной оценкой ошибки/запасом.

## Сравнение агентов

- Event-driven: 5556 решений, p50 0.035 с (40 агентов) / 2.00 с (1600 агентов), max решений/кадр 32.
- Full tick: p50 0.085 с (60 с), 0.399 с (10 с), 5.33 с (1 с) для 40 агентов; 3 456 000 проверок при dt=1 с; ошибка по действиям/рабочим секундам = 0 на всех шагах (длительности действий кратны шагам).
- Экономия event-driven при N=1600: 222058 решений = 1.61% проверок full_tick(N=1600,dt=10), порог ≤5%.

## Негативные и мутационные проверки

Мутанты (каждый запущен в отдельном процессе через `WORLDSIM_FAULT`):
`worldgen_global_rng`, `event_no_dedupe`, `event_skip_hash_chain`, `migration_drop_id`, `region_cross_duplicate`, `transition_double_tick`, `economy_create_mass`, `agents_ignore_budget`, `store_nonatomic_no_checksum`, `society_inject_grain`, `economy_mutate_causal_root` — 11/11 уронили целевой тест. Это доказывает, что инварианты проверяются, а не «отсутствие падения».

## Ограничения и честные границы

- Всё измерено на Python 3.14 CPU; это **не** замер UE 5.8/RHI/RTX 3060 и не разрешение на production-код.
- Времена Python не переносятся напрямую в UE-бюджет 33.3 мс (SIM-LOAD); они сравнивают модели между собой на одной машине.
- Кросс-языковая бит-в-бит детерминированность float (Python vs C++/UE) не проверялась; `UNKNOWN`.
- Параметры society (yield/fuel/шоки) — калибровочные гипотезы модели, не канон и не данные `materials.csv`; вывод «нет жёстко заданного победителя» ограничен ансамблем 32 seed и выбранной параметризацией.
- Внешние closed-source игры не моделировались по внутреннему коду; использованы только принципы из Gate A.
