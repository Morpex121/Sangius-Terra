# CODEX-START-HERE · OPUS-ARCHITECTURE-CONVERGENCE-RD-1

Всё, что нужно Codex, чтобы начать горизонтальную интеграцию. Читать в этом порядке.

## Репозиторий и ветка
- URL: `https://github.com/Morpex121/Sangius-Terra.git`
- Целевая ветка: `terralab/architecture-convergence-rd-1` (исследовательская, отдельная; orphan)
- **Статус публикации**: НЕ опубликовано — в песочнице нет git-учётных данных (git push →
  `could not read Username`). Подготовлены локальный коммит, архив и инструкция;
  подробности и команда push — в `PUBLICATION-REPORT.md`.
- Локальный коммит пакета (ветка `terralab/architecture-convergence-rd-1`, orphan):
  `c4d43bd` (пакет) → `5697a6f` (+PUBLICATION-REPORT, MANIFEST, SHA256SUMS).
- Исходные SHA (проверены): `cloud-lab` = `4a08187aba495364349edd74880856642bd64a55`;
  `master` = `aaddc11eb19189881cfc6367ab24e951d0c107b9`;
  `terralab/cross-system-validation-rd-1` (Qwen) = `40b21ac0fad6216854e2d5ae95d6eb19e34b19f9`.
  master/cloud-lab/ветка Qwen НЕ изменялись.

## Команда клонирования (после публикации ветки)
```
git clone --depth 1 --branch terralab/architecture-convergence-rd-1 \
  https://github.com/Morpex121/Sangius-Terra.git opus-arch-rd1
cd opus-arch-rd1
sha256sum -c SHA256SUMS          # из каталога пакета
```

## Что в пакете
| путь | что |
|---|---|
| `OWNER-SUMMARY-RU.md` | краткий итог для владельца |
| `INDEPENDENT-AUDIT.md` | GATE A/D: воспроизведение + 3 новых дефекта + тавтологии |
| `CONSERVATION-CONTRACT.md` | GATE B: инварианты, минимальный production-интерфейс |
| `TIME-AND-CAUSALITY-CONTRACT.md` | GATE C: время, AA, адаптивность, GAP-ы |
| `COMPOSITION-AUDIT.md` | GATE E: реальные ли ядра, сценарии A–E, перф |
| `ARCHITECTURE-CONVERGENCE.md` | GATE F: карта систем, дубли, общий контракт |
| `ORIGINAL-IDEAS.md` | GATE G: идеи с оценкой и прототипами |
| `REQUIRED-FIXES.md` | 8 исправлений (3 с готовыми патчами) |
| `REJECTED-APPROACHES.md` | что НЕ берём и почему |
| `INTEGRATION-ORDER.md` | GATE H: волны 0–5 с критериями и откатом |
| `INTEGRATION-STATUS.csv` | классификация и уровень доказательства по каждому пакету |
| `TERRALAB-CROSS-SYSTEM-SCENARIOS.md` | GATE I: сценарии и минимальная альфа |
| `FIXES/` | готовые патчи: `uct.hpp`, `thermo_cycle.hpp`, `em_core.hpp` + `.patch` |
| `PROTOTYPES/` | `scene_ops.hpp` (B/D/E), `uct_audit.cpp`, `thermo_em_audit.cpp`, `composition_audit.cpp`, `time_audit.py` |
| `TESTS/` | `uct_fix_tests.cpp`, `scene_ops_tests.cpp` |
| `RESULTS/` | сырые JSON результатов |
| `CODEX-MASTER-TASK.md` | пошаговая задача для Codex |
| `CODEX-INTEGRATION-PACKAGE/` | компактный набор для переноса в production |
| `CLEAN/C2/` | копия CLOUD-LAB-CAMPAIGN-2 (исходники и тесты для пересборки) |
| `LIMITATIONS.md`, `MANIFEST.json`, `SHA256SUMS`, `PROGRESS.json`, `NEXT.md`, `SESSION-HANDOFF.md` | ограничения, манифест, хеши, прогресс |

## Порядок чтения (30 минут)
1. `OWNER-SUMMARY-RU.md` — что сделано и что мешает.
2. `REQUIRED-FIXES.md` — три блокирующих дефекта и патчи.
3. `CONSERVATION-CONTRACT.md` — инварианты, которые нельзя нарушать.
4. `INTEGRATION-ORDER.md` — что делать по волнам.
5. `CODEX-MASTER-TASK.md` — пошаговая задача.

## Порядок подключения (кратко)
1. Применить `FIXES/uct.hpp`, `FIXES/thermo_cycle.hpp`, `FIXES/em_core.hpp` (по одному, с регрессией).
2. Адаптеры UCT (AM/SMS/WMS/SPH) + `validate` на приёме.
3. THERMO и EM (L0) как подсистемы; L1/L2 — наблюдателями.
4. ANALYTIC-ADVANCE в TIME/ADAPT; `eps_dot`/`tau` в SAR/SIM-LOAD.
5. COMPOSITION-RD-1 → COMPOSITION-RD-2 (`scene_ops.hpp`) для сценариев B/D/E.
6. Мир, материалы, руны, региональная симуляция; затем альфа (S0 + S4).

## Приоритетные исправления (по порядку)
FIX-1 (UCT-X1) → FIX-2 (THERMO-X1) → FIX-3 (EM-X1) → FIX-4/5 → FIX-6 → FIX-7 → FIX-8.

## Отклонённые решения
См. `REJECTED-APPROACHES.md`: Maxwell solver, глобальный PhysicsManager, подгонка невязки,
«нагрев поршня = все сценарии», экстраполяция 1.8e6 кадров/с на FPS UE, SPH как основа вещества,
синтетический SCHEDULER как доказательство ускорения, переписывание оригиналов Haiku,
единый скаляр адаптивности.

## Критерии приёмки
- `thermo_tests` 45/45, `em_tests` 41/41, `uct_tests` 60/60, `uct_adapters_test` 17/17,
  `analytic_tests` 30/30, `composition_tests` 35/35 — на исправленных заголовках.
- `uct_fix_tests` 8/8, `scene_ops_tests` 27/27, `uct_audit` 42/42 (41/42 с патчем — дефект исчез),
  `thermo_em_audit` 27/27 на патчах, `composition_audit` 18/18, `time_audit.py` 13/13.
- `closure` мира < 1e-9·E_source; замыкание термо < 1e-9·Q_in.

## Откат
Все патчи — отдельные файлы в `FIXES/` с `.patch`. Откат = вернуть оригинал из `CLEAN/C2/...`.
Пакеты пассивны: не включать заголовок = не использовать.

## Ограничения
`LIMITATIONS.md`. UE_NOT_RUN, GPU_NOT_RUN.

## Ссылка на задачу
`CODEX-MASTER-TASK.md` (в этом же каталоге).
