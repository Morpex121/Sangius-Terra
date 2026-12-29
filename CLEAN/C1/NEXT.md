# NEXT.md — продолжение после CLOUD-LAB-CAMPAIGN-1

## Состояние
- 23 пакета в `<workspace>/CLOUD-LAB-CAMPAIGN-1/packages/` (CL-001 — с C++-портом и patch-файлом, CL-002..CL-026 — Python-эталоны central/1).
- Все 23 пакета: эталон сходится (sample_match=true), unittest-наборы PASS, edges PASS.
- `OPUS-HANDOFF.md` (O-1) ждёт решения по геометронезависимой модели no-slip.

## Следующие шаги (по приоритету)
1. Codex: интеграция P0 — CL-005 → CL-006 → CL-002 → CL-007, затем CL-001 (patch) с оговоркой PARTIAL.
2. Opus: O-1 (модель стенки SPH) — после ответа обновить CL-001 SPEC/патч и `RESULTS/scenarios.json`.
3. Codex: P1 — CL-003, CL-004, CL-010, CL-012, CL-018, CL-022, CL-011 (после O-3).
4. Расширения, не вошедшие в контракт: CL-017 (карта фаз из materials.csv), CL-009 (условие поля), CL-026 (вывод ограничений), O-2..O-5.
5. P2/P3/P4 — CL-008, CL-014, CL-015, CL-016, CL-019, CL-020, CL-013, CL-025.
6. После интеграции в UE: обновить Automation-статистику (было 106/107; общий мир 4/4; автономные 19/25) и отчёт.

## Команды
```bash
cd <workspace>/CLOUD-LAB-CAMPAIGN-1
python3 -B tools/build_packages.py            # пересобрать все пакеты (кроме CL-001)
for d in packages/CL-0*; do (cd $d && python3 -B EXPERIMENTS/run_all.py >/dev/null); done
```
