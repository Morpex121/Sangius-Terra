# Производственный путь и исследовательские входы

Центральный worktree Game-CentralIntegration, ветка codex/central-integration-1. База 578471ffc8e43b09009abe34567784aabd1f068e. 21 генерируемая запись DccMcpUnreal перечислена в evidence/foreign.txt. UAT создал Game/Build/Windows/FileOpenOrder/EditorOpenOrder.log. Ни эти каталоги, ни staged output в коммиты не включены. История не переписывалась.

Проверены через git show. В исследовательские деревья не писали.

| Пакет Game/docs | Ревизия | Использование |
|---|---|---|
| STRUCTURAL-MATTER-RD-1 | f9d4885e6f6010cd467822e34b68e040c920bd8d | CODEX-HANDOFF и OPEN-BLOCKERS, BLOCKED_REVIEW |
| STRUCTURAL-MATTER-RD-2 | cd4ef79000e6faf0c218873d0d374866a318cf06 | CODEX-HANDOFF, CONTRACT-DELTA и OPEN-BLOCKERS, BLOCKED_REVIEW |
| STRUCTURAL-MATTER-RD-3 | f7d37603b4b6b1da410713d56fe5e28fb7a15d79 → 51b708d01fa02fc25f1c6ddbb5b1da6b23342b49 | CODEX-HANDOFF, CONTRACT-DELTA, OPEN-BLOCKERS, src/structural_rd/SmsCore.hpp, REVIEW_PENDING |
| SMS-RD1-RD2-REMEDIATION-1 | d2152ab1e5d8f96d81b10a813093fb4c658c7301 → 0313e4ebf0d18251c3908dcce2105a9e6d46e231 | CODEX-HANDOFF, OPEN-BLOCKERS, RD3-IMPACT, REVIEW_PENDING |

У RD3 остаётся FAIL гейта B. Его AT2, PD, WMS provider и оценки GPU не переносились. MSVC принял отдельное объявление EnergyLedger, но static_solve не определён для вызова через заголовок. См. evidence/probe.cpp и linkprobe.log. Альтернатива — собственная модель tools/central/sms/support.hpp. O(n) явно хранится по одной записи на опору. Операции detach по индексу O(1), пересчёт реакций O(n). Область применимости ограничена вертикальной степенью свободы, горизонтальной жёсткой балкой, направляющей и идеальным пластическим ударом.

Игровая сцена L_TerraLab с собственным StTerrainLabGameMode. GameDefaultMap переведён с отсутствующей Lvl_IntroRoom. Глобальный fallback GameModeBase заменил отсутствующий BP_FirstPersonGameMode. Перепроверить прочие карты без override, если вернуть шаблон в проект. EditorStartupMap не меняли. Game.Build.cs добавляет CSV в UFS. Необязательные шаблоны BP и Manny загружаются лишь при наличии. Реализация стенда в Game/Source/Game/Central/SupportLossStand.* отдельно от игрового solver. Управление только в тестовой конфигурации с -TerraSupportLab на точной карте, команда TL.Support Show, F7/F8 снять левую/правую опору, F9 сброс, TL.Support Close убрать стенд. Объект не сохраняется. Капсула не сталкивается с его представлением. В поставленный пакет 4e60db04 стенд не входит.
