# TerraLab · ARS / SIM-LOAD · 30.12.2026

[Итоги](project/Documentation/ARS-SIMLOAD/OWNER-SUMMARY-RU.md) · [Интерактивный отчёт](project/Documentation/ARS-SIMLOAD/index.html) · [Все направления](project/Documentation/ARS-SIMLOAD/INTEGRATION-STATUS.csv) · [Дальнейшие задачи](project/Documentation/ARS-SIMLOAD/NEXT.md)

Компактное зеркало исходников с локальной версии 6ed6a8da. Отчёты взяты из 679de37b. Основа зеркала 6d8c69f1. Для интерактивного просмотра скачайте index.html и откройте локально.

У 50 из 61 направления подтверждена операция в общей сцене. 138/138 выбранных тестов Unreal и 5/5 запусков мира прошли на Windows. В профиле 12 прогонов. Новые оптимизации выключены по умолчанию. H-C и F06 не допущены. Ручная проверка и отдельный клиент не запускались.

Код находится в project/Source. Для восстановления структуры проекта project/Source соответствует Game/Source, tools/ue-reference/central соответствует tools/central. Приложены только исходники, инженерные материалы и результаты. Ресурсы игры и движок отсутствуют. Текущие свидетельства находятся в manifests/CONTROL.json и project/Documentation/ARS-SIMLOAD. Прежние планы, очереди исследований, старые карты и матрицы сохранены как исторический контекст.

---

## Предыдущая редакция

# ROLLBACK-STATUS — 2026-12-30

## Контекст

Codex выполняет **откат и стабилизацию локального production** в worktree
`Game-R3A` (ветка `codex/terralab-central-convergence-1`). Qwen не вмешивается:
не переключает его ветку, не меняет рабочие файлы, не запускает параллельную
сборку UE, не выполняет восстановление production. Всё чтение — через git-объекты.

## SHA-карта

| Роль | SHA | Ветка / дата |
|---|---|---|
| Стабильная production-база | `09ca678c` | codex/r3-alpha1-integration, 29.12 |
| Пик интеграции до отката | `1ef838b7` | convergence, 29.12 20:28 (scenarios A–G, 137/137, SPH 512/512) |
| Текущий доступный HEAD | `eb28d861` | convergence, 30.12 15:07 (auto-стабилизация) |
| Зеркало пика (cloud-lab) | `127a633` | origin/cloud-lab |
| Checkpoint-ветка | `terralab/integration-checkpoint-2026-12-30` | пик 1ef838b7 |
| Refresh-ветка (исслед. снимок) | `terralab/cloud-lab-refresh-2026-12-30` | текущий eb28d861 |

## Что меняется после пика (1ef838b7 → eb28d861)

10 auto-коммитов 30.12 (10:46–15:07), дельта **27 файлов** (+795/−65 по Source):
- SPH/вода: WaterSphCore.cpp, WaterSphWorld.cpp, WaterSphCoreTests.cpp,
  WaterSphWorldTests.cpp (+76), RuneBuoyancyComponent.cpp (+53),
  RuneWaterSplashPresenter.cpp, RuneCatalogRadiation.cpp, SliceDust.cpp.
- Озеро/terrain: StTerrainLakeContact.cpp, StTerrainLakeThermal.cpp,
  StTerrainLakeVolume.cpp/.h, StTerrainCompetingHorizonsTests.cpp (new).
- Мир/сохранения: TerraWorldFrameTests.cpp (+355), TerraSystemLinks.cpp/.h,
  TerraSystemsSave.h, TerraVisualResidency.cpp, TerraLabRoute.cpp.
- Физика: EMNetworkSubsystem.cpp/.h, PhysicalUnits.h, ThermalRadiation.h.
- Convergence: SteamDrive.h.
- tools/central: convergence.cpp, Play-World-Drive-Water.cmd, forest-r3a.ps1,
  r3a_systems.txt.

Характер: стабилизация воды/озера/мира + расширение тестов (shared world,
competing horizons, production fix). Это работа Codex по откату/стабилизации;
точные намерения (что откатывается vs стабилизируется) определяются Codex.
В reflog reset'ов нет — откат идёт через правки/автокоммиты, не через сброс ветки.

## Что НЕ захвачено

- Незакоммиченные правки отката в рабочем дереве Game-R3A (Codex active).
- Результаты UE-прогонов текущего HEAD (137/137 и SPH 512/512 относятся к пику
  1ef838b7, **не** приписываются eb28d861 без повторного прогона).
- GPU-верификация (не запускалась).

## Разделение происхождения

- Checkpoint-ветка = инженерный снимок пика `1ef838b7` (исторические метрики valid).
- Refresh-ветка = снимок текущего `eb28d861` (исследовательский, **не стабильный
  production**; метрики пика помечены как исторические, текущие — NOT_RUN).
- Исходники разных SHA не смешиваются без маркировки: PROVENANCE.csv хранит
  source_ref для каждого файла; SOURCE-BASELINE.json фиксирует production_commit.

## Статусы систем (см. INTEGRATION-STATUS.json / SYSTEM-MAP.md)

VERIFIED_SHARED_WORLD / VERIFIED_STANDALONE — только для пика 1ef838b7 по
первичным отчётам. Для текущего eb28d861 без повторного прогона: CONNECTED_NEEDS_VALIDATION
или NOT_RUN. Откатываемые компоненты: ROLLED_BACK (по факту Codex).
