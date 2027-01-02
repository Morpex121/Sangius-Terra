# TerraLab · 877a84ad

Технический срез 877a84ad77f8194a78be740f8e2af65b0dfa2d9d. GameEditor 79/79 выбранных проверок. Два запуска L_TerraLab с рендером D3D12 по 720 кадров. В варианте B включён экспериментальный TerraDebtBudget. Сводка и отпечатки исходных журналов в manifests/CONTROL.json, замеры в evidence/877a84ad. Свежая упаковка и длительный прогон не проводились. Сборка affc69d9 и результат 198/198 относятся к предыдущей версии.

## База знаний 1

Начните с [краткой инструкции](tools/TerraKnowledge/AGENT-QUICKSTART.txt), [процесса трёх Haiku](tools/TerraKnowledge/THREE-HAIKU-WORKFLOW.md) и [сводки владельцу](tools/TerraKnowledge/OWNER-SUMMARY-RU.md). Для чистого клона доступны [инструменты](tools/TerraKnowledge/README.md), [очищенный индекс](tools/TerraKnowledge/technical-index.jsonl), [охват](tools/TerraKnowledge/COVERAGE-REPORT.md), [замеры](tools/TerraKnowledge/PERFORMANCE-REPORT.md), [сценарии](tools/TerraKnowledge/SCENARIO-REPORT.md), [пробелы](tools/TerraKnowledge/MISSING-SOURCES.md) и [противоречия](tools/TerraKnowledge/KNOWLEDGE-CONFLICTS.md). Сборка SQLite выполняется локально.

    cd tools/TerraKnowledge
    python build_index.py
    python validate.py --strict
    python -m unittest discover -s tests -v
    python build_context.py --task TASK-C --target SMALL --out C.zip
    python examples/three_agents.py knowledge.sqlite

## Историческая справка · affc69d9

# Облачная работа

Начните с [Haiku](HAIKU-START-HERE.md), затем проверьте [версии и ограничители](STATUS.md). Работу каждого пакета вести в своём каталоге. В чистом клоне перед правками выполните `python3 -B tools/validation/verify_snapshot.py`. Движок не требуется. Для выбранного переносимого пакета используйте его тест и зафиксируйте команду, результат, ограничения и точку подключения в C++.
