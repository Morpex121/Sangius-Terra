# CHECKPOINT —TerrLab Integration Peak (pre-rollback), 2026-12-30

Ветка: `terralab/integration-checkpoint-2026-12-30`. Назначение: компактное
инженерное зеркало состояния центральной интеграции **до отката**, сохранённое
независимо от текущей стабилизации production Codex.

## Зафиксированный SHA

- **Пик интеграции (до отката):** `1ef838b7f3d6ef8d5c07f0bad166cf97290baa70`
  (codex/terralab-central-convergence-1, 2026-12-29 20:28 +0500,
  «Exercise shared world scenarios A through G and record measured transfer costs»).
- Стабильная production-база: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`
  (codex/r3-alpha1-integration, «Integrate TerraLab world transactions…»).
- Предыдущая публикация cloud-lab: `4a08187` (база 09ca678c).
- Зеркало пика опубликовано как cloud-lab `127a633` («Mirror TerraLab central
  convergence, SI kernels, shared saves and measured controls»); данный checkpoint
  фиксирует тот же инженерный снимок + манифест контрольной точки.

## Именованные коммиты интеграции (09ca678c → 1ef838b7)

| SHA | Дата | Содержание |
|---|---|---|
| c1a1d78c | 29.12 | Connect TerraLab cast dispatch, player and stellar persistence, soil and workshop transactions |
| 4f3cfe62 | 29.12 | Guard conserved transfers across fracture, network heating and vapor cells |
| c9dcea1c | 29.12 | Integrate optional steam drive into station power, world clock and save with SI scales |
| 1ef838b7 | 29.12 | Exercise shared world scenarios A through G and record measured transfer costs |

## Исторические показатели ЭТОГО состояния (1ef838b7)

Источник: центральный отчёт convergence (Game/docs STATUS/NEXT на пике).
Это результаты конкретного коммита, **не** гарантированное состояние текущего HEAD.

- 61 функциональное направление.
- 39 проверены в общем мире (VERIFIED_SHARED_WORLD).
- 12 проверены отдельно (VERIFIED_STANDALONE).
- 6 подключены, требуют проверки (CONNECTED_NEEDS_VALIDATION).
- 3 наблюдателя (OBSERVER).
- 1 заблокировано (BLOCKED).
- UE automation: **137/137**.
- SPH: **512/512** частиц переходят в покой в проверенном сценарии.

## Новые системы/исходники пика (относительно 09ca678c)

- `AM/Convergence/`: ConservativeTransfer.cpp/.h + uct.hpp (**UCT-CORE** —
  Universal Conservative Transfer), thermo_cycle.hpp (**THERMO**),
  em_core.hpp (**ELECTROMAGNETIC-CORE**), SteamDrive.h (паровой привод станции).
- SI-ядра, общие сохранения (shared saves), измеренные контроли transfer costs.
- Shared world scenarios A–G (TerraWorldFrameTests).

## Сохранность

Production не изменён. Зеркало compact (без Content/Binaries/Intermediate/Saved/DDC).
Секреты/персональные данные исключены. Откат Codex в Game-R3A не затронут.
Текущее состояние после отката — см. ветку terralab/cloud-lab-refresh-2026-12-30
и ROLLBACK-STATUS.md.
