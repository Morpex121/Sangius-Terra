# Central Convergence · 2026-12-29

Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

Состояние частичное. В подсчёт входят узкие операции. Активность конкретной подсистемы не подтверждает полноту её пакета. В текущем срезе 120 записей вместе с пересекающимися ветками. Права на запись состояния остаются у мира. Изолированный профиль станции включается через TerraSteamDrive. Игровые ассеты остаются в локальном проекте.

Фактические отказы автоматизации — Game.Water.SphSleepFullPath. Отдельная приёмка альфы открыта. См. [результаты](manifests/CONTROL.json), [передачи](manifests/INTERACTION-MATRIX.csv), [карта](SYSTEM-MAP.md), [очередь](NEXT.md), [происхождение](manifests/PROVENANCE.csv).

[Opus](https://github.com/Morpex121/Sangius-Terra/tree/1a13a6e515325abc29729c7071c2236c7b9e011e) и [Qwen](https://github.com/Morpex121/Sangius-Terra/tree/40b21ac0fad6216854e2d5ae95d6eb19e34b19f9). В принятом пакете Opus 697 из 698 контрольных сумм совпали. Различие в CODEX-START-HERE.md. Производственные адаптации находятся в project/Source/Game/AM/Convergence. Синтетический планировщик и сериализация сырых структур исключены.

Из корня зеркала можно запустить проверку переносов командой

    clang++ -std=c++20 -Iproject/Source/Game tests/standalone/central-harness/convergence.cpp project/Source/Game/AM/Convergence/ConservativeTransfer.cpp -o check
    ./check

Запускать сборку вне отслеживаемой поставки. Старые фикстуры CL сохраняют исходные SHA. Начинать с актуального SOURCE-BASELINE и проверять, какой дефект воспроизводится сегодня.

## Навигация


- [Состояние и отказы](STATUS.md) · [следующие действия](NEXT.md) · [контроль по тестам](manifests/CONTROL.json)
- [Карта](SYSTEM-MAP.md) · [граф связей](SYSTEM-DEPENDENCIES.md) · [реестр](manifests/INTEGRATION-STATUS.json)
- [Физический атлас](PHYSICS-ATLAS.md) · [каталог](project/Documentation/data/materials.csv) · [канон](CANON.md)
- [Инвентарь исследований](manifests/RESEARCH-INVENTORY.csv) · [переносимость](manifests/PORTABILITY-MATRIX.csv) · [публикация](PUBLICATION-REVIEW.md)
