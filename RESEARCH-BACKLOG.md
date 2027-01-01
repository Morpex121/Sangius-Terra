# Alpha05 · affc69d9

[Текущая передача](HAIKU-START-HERE.md) · [Планы](NEXT.md) · [Статус](STATUS.md). Материалы ниже относятся к предыдущим ревизиям.

# RESEARCH-BACKLOG — CLOUD-LAB-CAMPAIGN-3 (30.12.2026)

База: eb28d861 (исследовательский снимок, откат в процессе). Пик 1ef838b7 — checkpoint.
Полные задачи: research-queue/CLOUD-LAB-CAMPAIGN-3/H01…H08.md. Старт: HAIKU-START-HERE.md.

| ID | Приоритет | Задача | Уровень | Зависимости |
|---|---|---|---|---|
| H03 | P0 | Адаптивное представление вещества (консервативные переходы) | CPU_TESTS_PASS | UCT-CORE, SPARSE-FIELD-RD-1 |
| H06 | P0 | Межсистемная устойчивость (стресс-цепочки) | CPU_TESTS_PASS | CROSS-SYSTEM-VALIDATION-RD-1 (40b21ac), D-001 |
| H01 | P1 | Производительность игрового потока (static-only) | STATIC_REVIEW | — |
| H02 | P1 | SAR как исполнительный механизм | CPU_TESTS_PASS | SAR, SimLoadGovernor |
| H04 | P1 | Событийная симуляция (аналитическое продвижение) | CPU_TESTS_PASS | TimeRatePairClock, competing horizons |
| H05 | P1 | Масштабирование физики 512→65536 | CPU_TESTS_PASS | WaterSphCore, SIMULATION-OPTIMIZATION-RD-2 |
| H07 | P1 | Долговременная симуляция (дрейф, save/restore) | CPU_TESTS_PASS | TerraSystemsSave, WMS, UCT |
| H08 | P2 | Архитектурные упрощения | STATIC_REVIEW | OPUS-ARCHITECTURE-CONVERGENCE-RD-1 (1a13a6e) |

## Очередность

H03 → H06 (база conservation) → H01/H05 (стоимость) → H02/H04/H07 → H08.

## Не дублировать

53 предыдущих RD-пакета (research/), CROSS-SYSTEM-VALIDATION-RD-1 (40b21ac),
OPUS-ARCHITECTURE-CONVERGENCE-RD-1 (1a13a6e). Использовать ссылки/SHA/патчи.
Отсутствующие системы (ANALYTIC-ADVANCE, SCHEDULER как модули) не создавать —
исследовать на базе существующего (RESEARCH-REGISTRY.json).

## Маршрутизация дефектов

Haiku: D-001 (FractureGC partition), переносимые модели D-004/D-005.
Opus: D-003 (источник B), архитектура замкнутых контуров, carry времени D-006.
Codex: D-002 (критерий теста), UE-runtime верификация текущего HEAD, SPH 512/512 повтор.
Qwen: независимая повторная верификация после исправлений.
