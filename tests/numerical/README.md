# tests/numerical — численные тесты задач (индекс)

Сюда добавляются численные тесты результатов задач CL-* (модели, оракулы,
балансы). Каждый файл: имя `CL-NNN_<topic>.py`, шапка с базовым SHA, пакетом-источником,
допуском и критерием. Запуск: `python tests/numerical/<file>.py` (exit 0 = pass).

Стартовые задачи: CL-002 (ledger cycle), CL-004 (pressure-energy), CL-007
(charge split), CL-010 (support thermal), CL-011 (steam cloud), CL-012
(slice energy), CL-017 (catalog coverage), CL-019 (buoyancy error).

Требования: детерминизм (seed), double-аккумуляторы для массы/энергии,
допуски из SPEC/CANON (не ослаблять), маркировка PROPOSED vs CANON-ANCHORED.
