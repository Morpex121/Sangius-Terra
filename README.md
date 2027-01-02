# TerraLab · 877a84ad

Технический срез 877a84ad77f8194a78be740f8e2af65b0dfa2d9d. GameEditor 79/79 выбранных проверок. Два запуска L_TerraLab с рендером D3D12 по 720 кадров. В варианте B включён экспериментальный TerraDebtBudget. Сводка и отпечатки исходных журналов в manifests/CONTROL.json, замеры в evidence/877a84ad. Свежая упаковка и длительный прогон не проводились. Сборка affc69d9 и результат 198/198 относятся к предыдущей версии.

## База знаний 1

Начните с [краткой инструкции](tools/TerraKnowledge/AGENT-QUICKSTART.txt), [сводки владельцу](tools/TerraKnowledge/OWNER-SUMMARY-RU.md) и [процесса трёх Haiku](tools/TerraKnowledge/THREE-HAIKU-WORKFLOW.md). Для чистого клона доступны [инструменты](tools/TerraKnowledge/README.md), [очищенный индекс](tools/TerraKnowledge/technical-index.jsonl), [охват](tools/TerraKnowledge/COVERAGE-REPORT.md), [замеры](tools/TerraKnowledge/PERFORMANCE-REPORT.md), [сценарии](tools/TerraKnowledge/SCENARIO-REPORT.md), [пробелы](tools/TerraKnowledge/MISSING-SOURCES.md) и [противоречия](tools/TerraKnowledge/KNOWLEDGE-CONFLICTS.md). Сборка SQLite выполняется локально.

    cd tools/TerraKnowledge
    python build_index.py
    python validate.py --strict
    python -m unittest discover -s tests -v
    python build_context.py --task TASK-C --target SMALL --out C.zip
    python examples/three_agents.py knowledge.sqlite

## Историческая справка · affc69d9

# Sangius Terra · TerraLab Alpha05

**[Haiku, начни здесь](HAIKU-START-HERE.md)** · [Ближайшие работы](NEXT.md) · [Карта систем](SYSTEM-MAP.md) · [Результаты](STATUS.md)

Ветка **cloud-lab**. Техническое зеркало исходников от `affc69d9109ec48e981a814aef873252a2013695`. Это идентификатор локального игрового кода. У коммита зеркала свой SHA. Предыдущее зеркало `5eee6cd6170f382361dca848bdd4eba876964a51` содержало этапы 01–04 DeepSeek.

## Что доступно

| Задача | Где искать |
|---|---|
| Сопоставить новый пакет с существующим кодом | [Карта 61 направления](SYSTEM-MAP.md) и [связи](manifests/INTERACTION-MATRIX.csv) |
| Проверить, что изменилось | [22 файла](evidence/alpha05/changes.csv) и [статусы до и после](evidence/alpha05/before-after.csv) |
| Читать реализацию | [C++](project/Source/Game), [конфигурация](project/Config), [данные](project/Documentation/data) |
| Воспроизвести результаты локально | [Передача интегратору](CODEX-HANDOFF.md), [проверки](manifests/CONTROL.json) |
| Учесть оставшиеся риски | [Ограничения](LIMITATIONS.md), [61 система и 20 замечаний](INTEGRATION-STATUS.csv) |
| Подготовить три независимых результата | [Шаблон пакета](research-queue/ALPHA05/INTAKE.md) |

Только инженерные материалы. Для работы в облаке достаточно этой ветки. Игровые ресурсы, движок, плагины поставщиков, исполняемые файлы, сохранения и личные журналы отсутствуют. Локальная версия Win64 запускалась с полным набором ресурсов.

```sh
git clone --depth 1 --single-branch --branch cloud-lab https://github.com/Morpex121/Sangius-Terra.git
cd Sangius-Terra
python3 -B tools/validation/verify_snapshot.py
```

Контрольные суммы проверяйте до создания новых файлов. Старые очереди CL и H01–H08 сохранены для сопоставления. Состояние Alpha05 определяют файлы в корне и `manifests/CONTROL.json`.
