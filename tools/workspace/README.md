# tools/workspace — рабочее пространство агента

Быстрый старт облачного агента: README.md (корень) и AGENTS.md.
Полный quickstart со стартовым промптом Haiku — в пакете CLOUD-LAB-SYNC-1
(CLOUD-AGENT-QUICKSTART.md, локально у владельца; после публикации — запросить
у оркестратора).

Рекомендуемый цикл:
1. `git checkout -b cl/CL-NNN` (локальная ветка задачи).
2. Работа в разрешённых путях задачи.
3. `python tests/standalone/run_standalone.py --only <пакет>`.
4. Комплект результата в `tasks/review/CL-NNN/` (PROTOCOL.md).
5. `git format-patch cloud-lab..cl/CL-NNN` → передать интегратору.

Совместимость с AGENT-WORKSPACE-RD-2 (Haiku): поля TASK-ID, статусы,
evidence-формат совпадают; масштабный CLI не дублируется.
