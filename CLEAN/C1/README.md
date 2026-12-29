# CLOUD-LAB-CAMPAIGN-1

Инженерные пакеты кампании 1 для центральной интеграции TerraLab / Adaptive Matter.

Базы: production `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`, cloud-lab `4a08187aba495364349edd74880856642bd64a55`.

## Состав
- `packages/CL-001` — SPH: CPU-порт WaterSph FCore + минимальная no-slip поправка стенки (C++17, patch-файл).
- `packages/CL-002` … `CL-026` — 22 переносимых CPU-эталона контракта central/1 (Python 3, без UE).
- `patches/` — готовый патч только CL-001 (остальные — в `INTEGRATION.md` пакетов; C++-diff без UE-сборки не верифицирован).
- `tools/build_packages.py` — генератор пакетов.
- Документы: `OWNER-SUMMARY-RU.md`, `INTEGRATION-QUEUE.md`, `OPUS-QUEUE.md`, `OPUS-HANDOFF.md`, `TASK-STATUS.csv`, `PROGRESS.json`, `NEXT.md`, `SESSION-HANDOFF.md`.

## Запуск любого пакета
```bash
cd packages/CL-NNN
python3 -B EXPERIMENTS/run_all.py
python3 -B TESTS/test_clNNN.py
```
