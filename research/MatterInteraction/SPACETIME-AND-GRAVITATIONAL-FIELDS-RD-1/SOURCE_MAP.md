# SOURCE_MAP — GATE A (локальные символы) и GATE B (внешние источники)

## 1. Локальные символы (read-only baseline)

См. подробности в `CURRENT_SYSTEM_AUDIT.md` и `ROOT_CAUSE_MATRIX.json`.

| Область | Файл / символ | Что реально есть |
|---|---|---|
| Рунные дельты | `Runes/RuneEffects.h` (`Jera_TimeRateDelta=0.25`, `Dagaz=0.2`, `Chronos=0.5`, `Kairos=-0.25`, `Akasha=0.3`, `TheOne=0.05`), `Runes/RuneEffects.cpp`, `Runes/RuneEffectSolver.cpp:135-191`, `Data/RuneEffectScalarParity.h` | Скаляры `TimeRate`, `Gravity.Z`, `SpaceDistortion` |
| Комбинации | `Runes/RuneMatrix.cpp:429-546` | Пары Gebo добавляют `Gravity.Z`; пары/тройки не трогать (LOG-40) |
| Каст | `Runes/RuneCasterComponent.cpp:551-600` | `AGravityWellActor::SpawnWell` для Gebo/TheOne/Cosmos |
| Поле-аттрактор | `Runes/GravityWellActor.cpp:123-397` | μ/r² + floor 12 м/с², AddImpulse, приливный стресс, нагрев, cosmic token |
| Равномерная дельта | `Runes/RunePhysicsComponent.cpp:416-449` `ApplyGravityStatus` | `RuneFieldChaos::FController` uniform, 3 с, cap 30 м/с², не персонаж |
| Локальный time rate | `Runes/RunePhysicsComponent.cpp:776-778,835`; `RunePhysicsTypes.h:56-80` | `TimeRateClamp[0,2]`, `TimeRatePairClock=min`, `TimeRateSafeDivide` guard 1e-4; `CustomTimeDilation` |
| Пары процессов | `MaterialContactReactions.cpp:18-27,183-187`; `ThermalPropagationSubsystem.cpp:530`; `RuneCatalogRadiation.cpp:73,101-102`; `StTerrainLakeContact.cpp:21-22`; `GravityWellActor.cpp:377,386` | Множитель `min(rA,rB)` на шаг |
| Stellar | `Physics/StellarPhysics.cpp:13-107` | Фазы, `GravityAmplification`, `OutTimeRateDelta=-0.9*dt` в BlackHole, `CaptureWithinRadius` |
| Время-дни | `World/GameTimeSubsystem.cpp:1-48` | double `GameTimeSeconds`, таймер 1 с, дни 86400 с |
| Global dilation | `World/TerraSaveVisual.cpp:35` | `SetGlobalTimeDilation(0.025)` debug/visual |
| Паркур | `Runes/RuneParkour.cpp`; `RunePhysicsTypes.h:101-107`; `Characters/PlayerCharacter.cpp:406-510` | `Dash`, `ExplosionJump`, `ParkourAddLaunch`, `AetherTeleport` |
| Blink | `Runes/RunePhysicsComponent.cpp:330-339` `ApplySpace` | `SetActorLocation` sweep |
| ARS spatial | `ARS/ArsSpatialPolicy.h:40,91` | `TeleportThresholdCm=20000`, `Teleports` counter (policy, не портал) |
| WMS | `WMS/WmsCopperRuntime.h`, `wms_storage.*`, `wms_policy.h` | copper-only snapshot; нет clock/field полей |
| Persistence | `World/ZoneStateSubsystem.*`, `ZoneSaveGame.*`, `ZoneDisk.cpp`, `ZoneBodyEvents.cpp` | zone slots, WMS records, default ApplyToWorld telemetry-only; поля/часы не сохраняются |
| Единицы | `Physics/PhysicalUnits.h`; `RunePhysicsTypes.h:30-50` | SI внутри, cm на границе UE |
| Тесты | `Runes/GravityWellFieldTests.cpp`, `GravityWellMassTests.cpp`, `GravityWellPhaseTests.cpp`, `RunePhysicsTimeRatePairClockTest.cpp`, `RuneStellarRuntimeTest.cpp`, `RunePhysicsRuntimeTest.cpp`, `Levels/PlayRoomCosmicTests.cpp`, `PlayRoomSchool4Tests.cpp`, `World/GameTimeTests.cpp`, `Characters/DashScalingTests.cpp` | не запускались; TEST-ONLY |

## 2. Внешние источники (GATE B) — честный статус проверки

Метод: HTTP-запросы к GitHub API 2026-12-24 (реальные ответы зафиксированы ниже). Глубина:
- `METADATA_VERIFIED`: получены HEAD SHA и/или SPDX лицензии репозитория через API.
- `DOC_ONLY`: алгоритм известен по документации/публикациям, но строки исходников не проверялись.
- `UNVERIFIED`: репозиторий/коммит/лицензия не подтверждены.
Код ни одного внешнего репозитория не копировался и не импортировался.

| Источник | Официальный репозиторий | HEAD commit (API) | Лицензия (API/metadata) | Реальные алгоритмы по документации | Ограничения / применимость | Статус |
|---|---|---|---|---|---|---|
| REBOUND | `github.com/dtamayo/rebound` | `53c2ec6df5c45542baf55546280577d129c8cb02` | GPL-3.0 | WHFast symplectic, IAS15, direct N-body, Tree/HH | GPL не совместим автоматически; не импортировать без решения владельца; идея Verlet/симплектики реализована независимо | METADATA_VERIFIED / алгоритм DOC_ONLY |
| GADGET-4 | официальный репозиторий не подтверждён (GitHub search нашёл только сторонние зеркала `premvijay/gadget4`, `cppccosmo/gadget-4-cppc`) | UNKNOWN | UNKNOWN | TreePM (SPH+TreePM gravity) по публикации Springel | официальный SHA/LICENSE не подтверждены; только идея tree/mesh | UNVERIFIED |
| Einstein Toolkit | `github.com/EinsteinToolkit/toolkit` вернул 404; официальный хостинг (Bitbucket/GitLab) не запрашивался | UNKNOWN | UNKNOWN | GR BSSN/ADM, Carpet AMR по документации | отдельный GR-стек; полная ОТО не требуется для альфы; не копировать | UNVERIFIED |
| GRChombo | `github.com/GRChombo/GRChombo` | `37e659523830418b210acea1661dac0e00bb1b75` | BSD-3-Clause (API) | экстремальная GR на AMR (Kokkos/Chombo) по документации | тяжеловесный GR; не применим к игровому CPU-ядру; идея AMR/приливного тензора | METADATA_VERIFIED / DOC_ONLY |
| SpECTRE | `github.com/sxs-collaboration/spectre` | `c05896b79b8795cd4eeeeb40d22778e046f8b838` | API: NOASSERTION ("Other") — смешанные/нестандартные файлы | спектральные методы GR/гидро | лицензия конкретных файлов не проверена → не импортировать; научный код | METADATA_VERIFIED / LICENSE FILE-LEVEL UNVERIFIED |
| AMReX | `github.com/AMReX-Codes/amrex` | `3a2daf3f766529db01b4da40edd31f7196070026` | API: NOASSERTION ("Other"); проект использует BSD-подобную с исключением — файл LICENSE не проверялся | block-structured AMR, GPU/multigrid, particle-mesh | блокированный AMR; полезен как дизайн multigrid/PM; код не копировать до проверки LICENSE | METADATA_VERIFIED / LICENSE FILE-LEVEL UNVERIFIED |
| Project Chrono | `github.com/projectchrono/chrono` | `7d1f3b56655bead20ecb038419b612a7103e0c8b` | BSD-3-Clause (API) | multibody dynamics, collision, HHT/Newmark, constraints | игровая multibody-библиотека; лицензия совместима, но код не импортировался (независимая модель) | METADATA_VERIFIED / DOC_ONLY |

Примечание: сетевые запросы выполнялись без установки пакетов; точные команды — HTTP GET к
`api.github.com/repos/<owner>/<repo>/commits?per_page=1` и `/license`; ответы содержали
`spdx_id`/`sha`, как указано в таблице. Глубинная построчная сверка исходников в бюджет сессии
не входила и не заявляется.

## 3. Что не найдено / UNKNOWN

- SAR пакет и Cross-System Coupling — UNKNOWN (не найдены в worktree list; не изменялись).
- WMS timestamps / WGS regions в production-коде базы — WMS без clock-полей; WGS вне Source/Game.
- Порог физического горизонта/ОТО-метрики — отсутствует по дизайну (FICTIONAL proxy).
