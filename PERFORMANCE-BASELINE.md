# PERFORMANCE-BASELINE — исторические замеры (пик 1ef838b7, 29.12.2026)

**Внимание:** все показатели ниже — результаты конкретного состояния `1ef838b7`
(пик интеграции до отката). Текущий HEAD `eb28d861` (30.12, стабилизация Codex)
**не измерен** в этой сессии (UE NOT_RUN). Не приписывать эти числа текущему HEAD.

## Игровой поток / GPU (замеры пика)

- Game Thread: **46.6–52.4 мс**.
- GPU: **3.61–3.78 мс**.
- Источник: центральный отчёт convergence (измеренные transfer costs, scenarios A–G).

## Функциональное покрытие (пик)

- 61 функциональное направление.
- 39 VERIFIED_SHARED_WORLD.
- 12 VERIFIED_STANDALONE.
- 6 CONNECTED_NEEDS_VALIDATION.
- 3 OBSERVER.
- 1 BLOCKED.

## UE automation / SPH (пик)

- UE automation: **137/137**.
- SPH: **512/512** частиц переходят в покой в проверенном сценарии.
- Предыдущее состояние 09ca678c: 106/107 (FAIL Game.Water.SphSleepFullPath);
  LakeSleepReturnsMass/SphLedgerThawLatticeStep исправлены к пику.

## Что измерить заново (Haiku/Codex)

- H01: static-аудит игрового потока (не UE-профилирование); реальный профиль — Codex.
- H05: CPU-бенчмарки SPH 512/4096/16384/65536 (standalone, не FPS UE).
- H06: повторить SPH sleep + межсистемные цепочки на eb28d861.
- Codex: UE automation + frame budget текущего HEAD после стабилизации.

## Методология

- Замеры пика — из первичных отчётов convergence (Game/docs STATUS/NEXT на 1ef838b7).
- Текущие standalone-результаты: RESULTS/ (experiments.json CROSS-SYSTEM-VALIDATION-RD-1).
- Разделять VERIFIED_SHARED_WORLD (UE, пик) и VERIFIED_STANDALONE (CPU) и NOT_RUN (текущий UE).
