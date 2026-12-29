# INTEGRATION-QUEUE · CLOUD-LAB-CAMPAIGN-1

Базы: production `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6` · cloud-lab `4a08187aba495364349edd74880856642bd64a55`.
Каждый пакет `packages/CL-NNN/` содержит эталон `SOURCE/solve.py`, тесты, граничные случаи (`TESTS/edges.json`),
`INTEGRATION.md` (точка сопоставления в production, изменение, ожидаемая стоимость) и `MANIFEST.json`.

## Очередь (приоритет → номер)

| Пакет | Приор. | Тема | Зависит от | Точка production |
|---|---|---|---|---|
| CL-001 | P0 | Остаток REST после 600 шагов | - | Runes/WaterSphCoreTests |
| CL-005 | P0 | Единственный владелец массы | - | World/TerraSystemLinks |
| CL-006 | P0 | Миграция World-v2 и проекций WMS | - | World/TerraWorldFrame |
| CL-002 | P1 | Лёд и повторное оттаивание | CL-005 | Terrain/StTerrainLakeVolume |
| CL-003 | P1 | Замыкание импульса SPH | CL-001 | Runes/WaterSphWorld |
| CL-004 | P1 | Работа давления на свободной границе | - | Runes/WaterSphCore |
| CL-007 | P1 | Заряд мелкой фракции | CL-005 | Levels/ZoneBodyPersistence |
| CL-010 | P1 | Горячая опора SMS | - | SMS/SmsSection3D |
| CL-011 | P1 | Пар между источниками | CL-026 | World/TerraSteam |
| CL-012 | P1 | Стоимость новой поверхности | CL-004 | Levels/SliceMotion |
| CL-018 | P1 | Восстановление нагрева EM | - | Physics/EMNetworkSubsystem |
| CL-022 | P1 | Удалённая смена и доставка | - | World/TerraRegions |
| CL-008 | P2 | Разреженные ячейки на границе LOD | CL-014 | World/TerraSystemLinks |
| CL-014 | P2 | Инвалидация CSR при смене фазы | - | Runes/WaterSphNeighbors |
| CL-015 | P2 | Активация SAR без потери защищённых тел | - | World/TerraSystemLinks |
| CL-016 | P2 | Долг времени при переходе в FAR | - | Runes/RunePhysicsWorldSubsystem |
| CL-019 | P2 | Плавучесть при смене представления | - | Runes/RuneBuoyancyComponent |
| CL-020 | P2 | Переносимость шести упавших пакетов | - | tests/standalone/run_standalone |
| CL-009 | P3 | Обратная реакция магнитного источника | - | Physics/EMNetworkSubsystem |
| CL-013 | P3 | Прерывание цепочки рун | - | Magic/CanonicalSpells |
| CL-017 | P3 | Пробелы свойств в каталоге | - | Data/MaterialData |
| CL-025 | P4 | Условия допуска F06 | - | CharacterPhysics/MatterSeparationSoftMaterial |
| CL-026 | P4 | Обратная связь газовой фазы | - | World/TerraSteam |

## Критерии завершения интеграции (для Codex)

1. Изменение в указанной C++ точке повторяет семантику `SOURCE/solve.py` (эталон central/1).
2. Существующие Automation-тесты UE проходят; критерии приёмки не ослаблены.
3. Добавлены проверки граничных случаев из `TESTS/edges.json` (или эквивалент в C++-тестах).
4. Приложен отчёт: что изменилось, результаты прогона, стоимость.
5. Для CL-001: `Game.Water.SphSleepFullPath` ожидает [0,512]; отдельно — прогон бассейна [-60..60, 0..80],
   который показывает residual 44 (см. LIMITATIONS → OPUS-HANDOFF).

## Порядок быстрых побед (P0, можно закрывать в один день)

- CL-005 (граф владения массой) → CL-006 (выбор ревизии World-v2) → CL-002 → CL-007.
- CL-001 — уже с patch-файлом, но пометить как PARTIAL до ответа Opus по геометронезависимой модели.
