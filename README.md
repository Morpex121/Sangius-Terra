# Sangius Terra · TerraLab

Инженерное зеркало cloud-lab от 29 декабря 2026 года. Состояние **PARTIAL**. Production 09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6. Локальная ветка codex/r3-alpha1-integration. В зеркале собраны инженерные исходники, контракты, каталог, физические модели и автономные примеры. Для запуска игры требуется локальный проект UE 5.8.

| Контроль | Результат |
|---|---|
| GameEditor Win64 | Собран |
| Автоматизация | 106 из 107, отказ полного сна SPH |
| Общий мир | 4 этапа, с исправлениями и продолжением из ревизии 1 |
| CPU-пакеты research | 19 из 25, шесть отказов |
| Следующая задача | [CL-001](tasks/pending/CL-001/TASK.md) |

## Начало работы

    git clone --depth 1 --single-branch --branch cloud-lab https://github.com/Morpex121/Sangius-Terra.git
    cd Sangius-Terra
    python -B tools/validation/verify_snapshot.py

Прочитайте [правила](AGENTS.md), [быстрый старт](CLOUD-AGENT-QUICKSTART.md) и [очередь](tasks/TASK-BACKLOG.md). Передача результата описана в [CODEX-HANDOFF.md](CODEX-HANDOFF.md).

## Навигация

- [Состояние и отказы](STATUS.md) · [следующие действия](NEXT.md) · [контроль по тестам](manifests/CONTROL.json)
- [Карта](SYSTEM-MAP.md) · [граф связей](SYSTEM-DEPENDENCIES.md) · [реестр](manifests/INTEGRATION-STATUS.json)
- [Физический атлас](PHYSICS-ATLAS.md) · [каталог](project/Documentation/data/materials.csv) · [канон](CANON.md)
- [Инвентарь исследований](manifests/RESEARCH-INVENTORY.csv) · [переносимость](manifests/PORTABILITY-MATRIX.csv) · [публикация](PUBLICATION-REVIEW.md)
