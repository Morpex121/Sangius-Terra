# CODEX-MASTER-TASK · горизонтальная интеграция TerraLab (после OPUS-ARCHITECTURE-CONVERGENCE-RD-1)

Задача: **ширина интеграции, не глубина солверов**. Один и тот же контракт величин для всех
подсистем, зрелые компоненты подключать, незрелые — наблюдателями, не блокировать волну.

## 0. Вход (сделать первым)
1. Склонировать ветку `terralab/architecture-convergence-rd-1` (после публикации; см. `PUBLICATION-REPORT.md`).
2. Прочитать `CODEX-START-HERE.md` → `REQUIRED-FIXES.md` → `CONSERVATION-CONTRACT.md` → `INTEGRATION-ORDER.md`.
3. Сверить актуальный production (`manifests/SOURCE-BASELINE.json`, `manifests/INTEGRATION-STATUS.json`)
   с SHA из `CODEX-START-HERE.md`. Если разошлись — зафиксировать расхождение в отчёте, не
   перезаписывать чужие изменения.

## 1. Wave 0 — фундамент
- [ ] ветка для интеграции создана от актуального production, master/cloud-lab не тронуты;
- [ ] контрольная сборка и базовые тесты зелёные ДО изменений;
- [ ] записан SHA baseline.

## 2. Wave 1 — исправления и владение
- [ ] FIX-1: применить `FIXES/uct.hpp` (UCT-X1). Критерий: `uct_tests` 60/60, `uct_adapters_test` 17/17,
      `uct_fix_tests` 8/8. Инвариант: `apply_exchange` работает для тел без `composition`.
- [ ] FIX-2: `FIXES/thermo_cycle.hpp` (THERMO-X1). Критерий: 45/45; нулевая масса отвергается.
- [ ] FIX-3: `FIXES/em_core.hpp` (EM-X1). Критерий: 41/41; жёсткий контур (R=1, L=1e-6, dt=5e-5) конечен.
- [ ] адаптеры UCT (AM/SMS/WMS/SPH) в production; `validate(state)` на приёме.
- [ ] FIX-4: масштаб допусков для малых тел; FIX-5: правило потери заряда при SPH.
- [ ] единые единицы СИ + проверка размерности на границе.

## 3. Wave 2 — подсистемы (по одной, с регрессией)
- [ ] THERMO как подсистема (тепло/фаза/поршень).
- [ ] EM L0 (цепи) как подсистема; L1/L2 — наблюдателями до стабилизации.
- [ ] разрушение через UCT `split`/`fracture_planar` (заряд не удваивается — D-001).
- [ ] гравитация (NUM) — не трогать.
- [ ] жидкости/газы — наблюдатель; химия/горение — RESEARCH_ONLY (не подключать).

## 4. Wave 3 — время и адаптивность
- [ ] ANALYTIC-ADVANCE операторы в TIME/ADAPT (`aa::advance`, `dt_advanced ≤ dt_world`).
- [ ] один `dt_frame` на мир; локальные шаги только внутри.
- [ ] `eps_dot`/`tau` как поля подсистемы (I-1 из `ORIGINAL-IDEAS.md`).
- [ ] событийная граница обмена (GAP-1); `error_accum` (I-2).
- [ ] COMPOSITION-RD-1 + `PROTOTYPES/scene_ops.hpp` → сценарии B/D/E.

## 5. Wave 4 — мир
- [ ] WGS/материалы в цикл тепла/фазы; ARS/SPARSE/LOD; руны через CROSS/Exchange;
      региональная симуляция (ZONE/SIM) без дефекта slowmode; игровые последствия из физики.

## 6. Wave 5 — альфа
- [ ] сквозной сценарий S0+S4 (`TERRALAB-CROSS-SYSTEM-SCENARIOS.md`): цикл + save/load.
- [ ] UE automation тесты; CPU/GPU профилирование на целевом ноутбуке; критерии приёмки.

## Критерии готовности волны
- все тесты пакета зелёные; `closure` мира < 1e-9·E_source; нет регрессий production-тестов;
- для каждой подсистемы: классификация (ACCEPT_FOR_INTEGRATION / ACCEPT_EXPERIMENTAL /
  NEEDS_SMALL_FIX / NEEDS_FURTHER_RESEARCH / REJECT / BLOCKED_EXTERNAL) и уровень доказательства
  (CODE_REVIEW / PASS_STANDALONE / PASS_COMPOSITION / PASS_INDEPENDENT_REPRODUCTION /
  UE_NOT_RUN / GPU_NOT_RUN).

## Запрещено
- Менять master, cloud-lab, terralab/cross-system-validation-rd-1, production-ветки.
- Заявлять UE/GPU PASS без запуска.
- Подгонять невязку (`U += residual`) и ослаблять критерии.
- Копировать исследовательские файлы вслепую без сверки с production.
- Вводить глобальную систему ради красоты.

## Откат
Каждый патч — отдельный файл с `.patch`; откат = вернуть оригинал. Пакеты пассивны.

## Ссылки
`CONSERVATION-CONTRACT.md`, `TIME-AND-CAUSALITY-CONTRACT.md`, `COMPOSITION-AUDIT.md`,
`ARCHITECTURE-CONVERGENCE.md`, `ORIGINAL-IDEAS.md`, `REQUIRED-FIXES.md`, `INTEGRATION-ORDER.md`,
`INTEGRATION-STATUS.csv`, `TERRALAB-CROSS-SYSTEM-SCENARIOS.md`, `LIMITATIONS.md`.
