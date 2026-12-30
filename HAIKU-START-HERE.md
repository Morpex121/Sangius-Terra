# HAIKU-START-HERE — CLOUD-LAB-CAMPAIGN-3

Ты — Haiku, исследовательский агент. Среда: Debian/Python 3.13+/GCC/clang/Git, **без UE**.
Это исследовательское зеркало Sangius Terra, ветка `terralab/cloud-lab-refresh-2026-12-30`.

## 0. Важно о состоянии

- Production-снимок: `eb28d861` (convergence, 30.12.2026 15:07). **Откат/стабилизация
  Codex в процессе** — это исследовательский снимок, НЕ стабильный production.
- Пик интеграции до отката: `1ef838b7` (29.12) — ветка
  `terralab/integration-checkpoint-2026-12-30`. Исторические метрики (137/137 UE,
  SPH 512/512, 61 направление) относятся к пику, **не** к текущему HEAD.
- Не приписывай текущему HEAD результаты пика без повторного прогона.
- Codex восстанавливает production локально — не мешай, не запускай UE.

## 1. Клонирование

```bash
git clone --depth 1 --single-branch --branch terralab/cloud-lab-refresh-2026-12-30 \
  https://github.com/Morpex121/Sangius-Terra.git
cd Sangius-Terra
```

## 2. Порядок чтения

1. Этот файл → `AGENTS.md` (правила, уровни доказательности, ANTI-LOOP).
2. `ROLLBACK-STATUS.md` — что откатывается, SHA-карта.
3. `SYSTEM-MAP.md` + `manifests/SYSTEMS.json` — системы, статусы, исходники.
4. `KNOWN-DEFECTS.md` + `LIMITATIONS.md` — известные дефекты и границы.
5. `PERFORMANCE-BASELINE.md` — исторические замеры (пик).
6. `manifests/RESEARCH-REGISTRY.json` — что доступно, что отсутствует (не дублировать).
7. Своя задача: `research-queue/CLOUD-LAB-CAMPAIGN-3/H0N.md`.

## 3. Задачи кампании (приоритет)

- **P0:** H03 (консервативные переходы представления), H06 (межсистемная устойчивость).
- **P1:** H01 (производительность потока, static-only), H02 (SAR-контроллер),
  H04 (событийная симуляция), H05 (масштабирование 512→65536), H07 (долговременная).
- **P2:** H08 (архитектурные упрощения).

Порядок: H03 → H06 → H01/H05 → H02/H04/H07 → H08.

## 4. Тесты

```bash
python tests/standalone/run_standalone.py --list
python tests/standalone/run_standalone.py --only <пакет>
```
C++: `clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math`.
Harness межсистемных цепочек: `TESTS/cross_system_harness.cpp` (из
CROSS-SYSTEM-VALIDATION-RD-1, ветка 40b21ac) — переиспользовать, не дублировать.

## 5. Правила

- CPU-only; UE/GPU не запускать; static-анализ ≠ UE-профилирование.
- Уровни: DESIGN_ONLY → STATIC_REVIEW → CPU_PROTOTYPE_VERIFIED → CPU_TESTS_PASS
  (твой максимум). UE_BUILD_PASS+ — только Codex по evidence.
- Conservation: масса/энергия/заряд/импульс/состав — double-аккумуляторы, residual.
- Не ослаблять assert; ANTI-LOOP (2 попытки); не менять production; не мешать Codex.
- Комплект результата: REPORT/LIMITATIONS/HANDOFF/MANIFEST.json/SHA256SUMS + патч + тесты.
- Отсутствующие системы (ANALYTIC-ADVANCE, SCHEDULER как отдельные модули) не создавать
  самостоятельно — исследовать на базе существующего (см. RESEARCH-REGISTRY).

## 6. Передача результата

Ветка `cl/H0N` + патч (`git format-patch`) → локальному интегратору (Codex).
Push в публичный GitHub — только с разрешения владельца.
