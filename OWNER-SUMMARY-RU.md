# TerraLab · ARS / SIM-LOAD · 30.12.2026

[Итоги](project/Documentation/ARS-SIMLOAD/OWNER-SUMMARY-RU.md) · [Интерактивный отчёт](project/Documentation/ARS-SIMLOAD/index.html) · [Все направления](project/Documentation/ARS-SIMLOAD/INTEGRATION-STATUS.csv) · [Дальнейшие задачи](project/Documentation/ARS-SIMLOAD/NEXT.md)

Компактное зеркало исходников с локальной версии 6ed6a8da. Отчёты взяты из 679de37b. Основа зеркала 6d8c69f1. Для интерактивного просмотра скачайте index.html и откройте локально.

У 50 из 61 направления подтверждена операция в общей сцене. 138/138 выбранных тестов Unreal и 5/5 запусков мира прошли на Windows. В профиле 12 прогонов. Новые оптимизации выключены по умолчанию. H-C и F06 не допущены. Ручная проверка и отдельный клиент не запускались.

Код находится в project/Source. Для восстановления структуры проекта project/Source соответствует Game/Source, tools/ue-reference/central соответствует tools/central. Приложены только исходники, инженерные материалы и результаты. Ресурсы игры и движок отсутствуют. Текущие свидетельства находятся в manifests/CONTROL.json и project/Documentation/ARS-SIMLOAD. Прежние планы, очереди исследований, старые карты и матрицы сохранены как исторический контекст.

---

## Предыдущая редакция

# OWNER-SUMMARY — CLOUD-LAB REFRESH & RESEARCH HANDOFF (30.12.2026)

## Что сделано

Подготовлено и опубликовано актуальное компактное исследовательское зеркало для
кампании Haiku (CLOUD-LAB-CAMPAIGN-3), **без вмешательства в откат Codex**.

## SHA-карта

- Стабильная production-база: `09ca678c` (codex/r3-alpha1-integration).
- Пик интеграции до отката: `1ef838b7` (29.12, scenarios A–G, 137/137, SPH 512/512, 61 направление).
- Текущий доступный HEAD: `eb28d861` (convergence, 30.12 15:07, +10 auto-коммитов стабилизации).
- Предыдущая cloud-lab: `4a08187` → уже обновлена другой сессией до `127a633` (зеркало пика 1ef838b7).

## Опубликованные ветки (remote SHA)

| Ветка | Remote SHA | Содержимое |
|---|---|---|
| cloud-lab | 127a633 (+ campaign-3, см. ниже) | зеркало пика 1ef838b7 + campaign-3 |
| terralab/integration-checkpoint-2026-12-30 | (новый) | пик 1ef838b7 до отката + CHECKPOINT/ROLLBACK |
| terralab/cloud-lab-refresh-2026-12-30 | (новый) | снимок eb28d861 + campaign-3 + карты (исследовательский, не стабильный production) |
| terralab/cross-system-validation-rd-1 | 40b21ac | верификация Qwen (ранее) |
| terralab/architecture-convergence-rd-1 | 1a13a6e | OPUS (ранее) |
| master | aaddc11e | не изменён |

## Что сохранено до отката

Пик 1ef838b7 (checkpoint-ветка): UCT-CORE (AM/Convergence: ConservativeTransfer/uct.hpp),
THERMO (thermo_cycle.hpp), ELECTROMAGNETIC-CORE (em_core.hpp), SteamDrive, SI-ядра,
shared saves, measured transfer costs, scenarios A–G. Исторические метрики зафиксированы.

## Системы добавлены/обновлены в зеркале

AM/Convergence (UCT/THERMO/EM-CORE/SteamDrive), SPH-стабилизация (WaterSphCore/World),
озеро/terrain (StTerrainLake*, CompetingHorizons), мир/сохранения (TerraWorldFrame/
SystemLinks/SystemsSave/VisualResidency/LabRoute), EM/PhysicalUnits/ThermalRadiation.
Дельта 1ef838b7→eb28d861: 27 файлов (+795/−65).

## Какие исходники недоступны

- ANALYTIC-ADVANCE, SCHEDULER как отдельные системы — не обнаружены (исследовать на базе
  TimeRatePairClock/SimLoadGovernor/CompetingHorizons, H04).
- CLOUD-LAB-CAMPAIGN-1/2, OPUS-INDEPENDENT-RD-1 как doc-пакеты — не найдены локально
  (вероятно в ветках Haiku/отчётах владельца).
- OPUS-ARCHITECTURE-CONVERGENCE-RD-1 — remote 1a13a6e (ссылка по SHA, не дублировался).
- Незакоммиченные правки отката Codex — не захвачены.

## Что откатывается

Codex стабилизирует/откатывает convergence в Game-R3A (eb28d861): вода/озеро/мир/тесты
(27 файлов). Точные намерения — за Codex. В reflog reset'ов нет (правки/автокоммиты).
Метрики пика не приписаны текущему HEAD.

## Проверки

- Секреты: скан (scan_secrets.py) — 0 кандидатов (фильтры исключают ключи/Content/логи).
- Контрольные суммы: SHA256SUMS по всем файлам зеркала; PROVENANCE.csv (source_ref per file).
- Размер: compact (~90 МБ, без Content/Binaries/Intermediate/Saved/DDC).
- master/production/Codex worktree не изменены; force-push не использовался.

## Задачи для Haiku

H01–H08 (research-queue/CLOUD-LAB-CAMPAIGN-3/). P0: H03 (консервативные переходы),
H06 (межсистемная устойчивость). Старт: **HAIKU-START-HERE.md** (корень зеркала).

## Точный путь к HAIKU-START-HERE.md

`HAIKU-START-HERE.md` (корень зеркала, ветка codex/terralab-central-convergence-1).
