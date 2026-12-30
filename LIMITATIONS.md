# LIMITATIONS — исследовательское зеркало (30.12.2026)

## Состояние production

- Снимок `eb28d861` (convergence, 30.12 15:07) — **исследовательский**, откат/стабилизация
  Codex в процессе. Не стабильный production. Незакоммиченные правки отката не захвачены.
- Пик `1ef838b7` (29.12) сохранён в checkpoint-ветке; его метрики исторические.
- Метрики 137/137 UE, SPH 512/512, 61 направление относятся к пику, не к eb28d861.

## Что НЕ проверено в этой сессии

- UE runtime текущего HEAD: NOT_RUN (compact worktree без Content; Codex активен;
  параллельная сборка UE запрещена). UE-результаты аудированы по первичным логам пика.
- GPU: не запускался; GPU-верификация не заявляется.
- Полная динамика/стриминг/frame-budget/SIM-LOAD деградация: UE_REQUIRED.
- Повторный прогон SPH 512/512 на eb28d861: NOT_RUN (H05/H06).

## Отсутствующие реализации (не создавать самостоятельно)

- ANALYTIC-ADVANCE, SCHEDULER как отдельные системы/модули — не обнаружены в исходниках.
  База для исследования: TimeRatePairClock, SimLoadGovernor, FixedAccumulator,
  StTerrainCompetingHorizonsTests (H04).
- CLOUD-LAB-CAMPAIGN-1/2, OPUS-INDEPENDENT-RD-1 как doc-пакеты — не найдены локально;
  вероятно в ветках Haiku/отчётах владельца (RESEARCH-REGISTRY.json).
- OPUS-ARCHITECTURE-CONVERGENCE-RD-1 — remote-ветка 1a13a6e (ссылаться по SHA).

## Границы standalone

- Harness извлекает чистые production-функции verbatim; UE-обвязка (UObject/Chaos/
  FArchive/tick) не заглушается — такие аспекты BLOCKED_DEPENDENCY/NOT_RUN.
- Static-анализ производительности (H01) ≠ реальное UE-профилирование.
- Автономные бенчмарки (H05) ≠ FPS Unreal.

## Происхождение

- PROVENANCE.csv: source_ref для каждого файла (09ca678c / 1ef838b7 / eb28d861 / research SHA).
- SOURCE-BASELINE.json: production_commit eb28d861, peak 1ef838b7, stable base 09ca678c.
- Исходники разных SHA не смешиваются без маркировки.
