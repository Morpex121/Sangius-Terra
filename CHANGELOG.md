# Alpha05 · affc69d9

[Текущая передача](HAIKU-START-HERE.md) · [Планы](NEXT.md) · [Статус](STATUS.md). Материалы ниже относятся к предыдущим ревизиям.

Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

Current evidence in manifests/CONTROL.json. Start with NEXT.md. Earlier counts, task assumptions and SHA references below are historical.

# Central integration · 2026-12-29

09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6 · World-v2, журнал материалов v3, восстановление древесины и осколков, результаты двух свежих контролей, 23 пакета SYNTX. См. STATUS.md.

# CHANGELOG — зеркало cloud-lab

## 2026-12-29 — публикация

- Ветка `cloud-lab` опубликована в Morpex121/Sangius-Terra (подтверждение
  владельца получено). Коммит 6fec040, push обычный (не force).
- Верификация: remote cloud-lab = 6fec040; remote master = aaddc11e
  (не изменён); shallow single-branch clone = 5450 файлов / ~84 МБ.

## 2026-12-29 — CLOUD-LAB-SYNC-1, первый снимок

- Создана независимая ветка `cloud-lab` (собственная компактная история, без
  наследования master ~9.7 ГБ).
- База: `075d1957` (codex/r3-alpha1-integration, 27.12.2026), master `edf378e7`.
- Включено: 767 файлов Source, 493 документа, 58 контрактов, 15 конфигов,
  SPF f57118ec + SAR 20b3162, 53 research-пакета из 57 веток terralab/*,
  7 C++-дельт research-веток, 74 CPU python-теста, C++-харнесы, backlog 24 задач.
- Supplements рабочего дерева (не закоммичены локально): TERRALAB-PACKAGE-STATUS.md,
  TERRALAB-INTEGRATION-QUEUE.md, AM-PHYSICS-ATLAS-1, DefaultGame.ini.
- Исключено: Content (~5.2 ГБ), Binaries/Intermediate/Saved/DDC, скриншоты
  (290.8 МБ), CAUSAL-TRACE.jsonl (123.6 МБ), логи, exe/dll/blend/glb,
  вендоренные плагины (DccMcpUnreal, Monolith), субмодули MCP.
- Бюджет: ~80.16 МБ рабочее дерево; project/ без External ~20.4 МБ.
- Манифесты: SOURCE-BASELINE, SYSTEMS, RESEARCH, TESTS, INTEGRATION-STATUS,
  PROVENANCE.csv, SHA256SUMS.
- Извлечение raw git-байтами (core.autocrlf=false): хеши манифестов пакетов
  совпадают с записанными; пер-файловая CRLF-нормализация по хешу манифеста
  (508 совпадений, 64 конверсии; common.hpp mixed endings — documented).
- Evidence-файлы self-test'ов включены (.ndjson/.log ≤1 МБ, корпуса
  Data/Reference ≤5 МБ); крупные трейсы и бинарники исключены.
- Push не выполнялся: ожидает подтверждения владельца.
