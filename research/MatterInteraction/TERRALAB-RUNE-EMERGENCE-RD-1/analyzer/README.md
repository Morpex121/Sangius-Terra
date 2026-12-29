# Analyzer — офлайн-комбинаторный анализ рун

TERRALAB-RUNE-EMERGENCE-RD-1. Чистый Python 3 (stdlib), без UE/UBT/GPU/сети.
База: коммит `b2f8c86889e02de101a673810c7593bc092ac0cb`.

## Что это

Детерминированный структурный порт `URuneMatrix::ApplyChainInternal` (4 фазы)
и `URuneEffectSolver::BuildEffectPackage` с константами из проверенных исходников.
Модель останавливается на `FRuneEffectPackage`; применение к телам (импульс,
энтальпия, статусы, fracture) НЕ симулируется — описано в ../FIELD-COMPOSITION.md
и ../INTEGRATION-MAP.md с file:line.

## Входные данные

- `../../data/runes.csv` — авторские соло-скаляры 44 рун (читается при загрузке).
- Парные/тройные константы закодированы в `rune_emergence.py` со ссылками на
  RuneMatrix.cpp / RuneEffects.h (RuneTuning). Покрытие всех 55 пар первых 10 рун
  проверяется assert'ом при импорте.

## Запуск

```
python rune_emergence.py --selftest     # 37 паритетных самопроверок, exit 0 при успехе
python rune_emergence.py --inventory    # results/rune_inventory.json (44 руны)
python rune_emergence.py --analyze      # полный анализ -> results/
```

Проверено на Python 3.14.7 (Windows). Требуется только stdlib.

## Выходы (results/)

| Файл | Содержание |
|---|---|
| selftest.json | failures=[] при 37/37 PASS |
| rune_inventory.json | 44 руны: ID, канон-имя, уровень, школа, каналы, спецсемантика, источники |
| pairs.json | 1936 упорядоченных пар: каналы, коммутативность, обратимость, вырожденность, клампы, избыток |
| pair_signature_classes.json | 136 классов сигнатур |
| triples_summary.json | 85184 тройки: сводка, 10 паттернов, примеры порядко-чувствительных групп |
| chains.json | 28 курируемых цепей до 15 рун |
| summary.json | агрегаты |

## Детерминизм и ограничения

- Seed отсутствует; анализ полностью детерминирован.
- Perthro зафиксирован фактором 1.0 (среднее [0.75,1.25]); в gameplay — FRand
  per cast, никогда не seeded. Результаты с Perthro помечены `stochastic: true`.
- Float32 не эмулируется (Python double); допуски 1e-6 (поле) / 1e-9 (пакет).
- Синтаксически допустимая комбинация ≠ физически работоспособная: модель не знает
  геометрии/массы/фазы/контактов/sim-LOD/бюджета тел.
- Количество комбинаций ≠ количество уникальных эффектов.
- Анализатор — НЕ оракул runtime-приёмки. UE-прогоны — только Codex после
  разрешения владельца.

## Самопроверки (паритет с исходниками)

37 проверок, включая: [Fehu,Isa] шок 80>50 fracture Stone; FehuIsaFehu шок 300;
асимметрия Fehu→Raidho vs Raidho→Fehu; velocity-feedback; Balance релаксация/фикс-точка;
сопротивление (шок ×0.5, heal не аттенюируется); влажность делит heat; капы 30 м/с /
30 м/с²; клампы LifeForce/T; TimeRate не клампится полем; MagicBackground удваивает
heat; Metal/Water fracture-границы; positive-part; **Gebo только вниз (левитации нет)**.

Неудачная проверка в истории: gebo_gravity_minus5 изначально ожидала −4.81
(неверный знак); разбор RuneEffects.cpp ApplyGebo подтвердил модель (−14.81),
ожидание исправлено. Сохранено в ../COMBINATION-ANALYSIS.md §2.
