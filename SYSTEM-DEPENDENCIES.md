# Направления обмена

План WGS и зона дают объекты с ID. SIM-LOAD ограничивает допуск ближних тел. RunePhysicsWorldSubsystem выполняет шаги. SceneBatch и LakeBatch связывают игровую сцену и воду. Материалы, сеть, поля и рабочие операции используют общее состояние. При записи Frame собирает секции, сверяет семейства и проекции, затем публикует ревизию. При неполном восстановлении запись и симуляция защищены. Визуальные представления не владеют массой.

| Потребитель | Использует | Ориентир в исходниках | Ограничение |
|---|---|---|---|
| FRAME | ZONE | [Commit](project/Source/Game/World/TerraWorldFrame.cpp) | Миграция будущих схем не доказана |
| ZONE | CAT | [RestoreZone](project/Source/Game/World/ZoneStateSubsystem.cpp) | Требуется полное покрытие источников |
| CAT |  | [FindDataById](project/Source/Game/Levels/MaterialLabFixture.cpp) | Покрытие свойств зависит от строки |
| AM | CAT | [ApplyVolumetricHeatEnergy](project/Source/Game/Materials/MaterialStateComponent.cpp) | Нет единого решателя всех фаз |
| SPF | AM | [CommitCut](project/Source/Game/Levels/ZoneBodyPersistence.cpp) | Внешний SPF Core не работает как общий решатель |
| WGS | CAT, ZONE | [Bind](project/Source/Game/World/TerraSystemLinks.cpp) | Ограниченные профили Metal и Mixed |
| WMS | WGS, ZONE | [ProjectCatalogFrame](project/Source/Game/WMS/WmsCopperRuntime.cpp) | Нет общего вытеснения всех тел |
| ARS | WGS, SIM | [FTerraSystemLinks](project/Source/Game/World/TerraVisualResidency.cpp) | Защищённые объекты при перегрузке |
| SAR | SIM | [AcceptedShadowOnly](project/Source/Game/World/TerraSystemLinks.cpp) | Решение физического бюджета только теневое |
| SIM | ZONE | [USimLoadGovernorSubsystem](project/Source/Game/World/SimLoadGovernor.cpp) | Нет профиля целевой нагрузки |
| LOD | SIM, TIME | [TickFarStep](project/Source/Game/Runes/RunePhysicsWorldSubsystem.cpp) | Сравнить суммарный долг |
| TIME | ZONE | [FrameGate](project/Source/Game/Runes/RunePhysicsWorldSubsystem.cpp) | Общий адаптивный шаг не доказан |
| ADAPT | TIME | [StageBoundary](project/Source/Game/World/TerraSystemLinks.cpp) | Не переносить на все решатели |
| CROSS | AM, TIME | [MoldCycle](project/Source/Game/World/TerraCasting.cpp) | Не все каналы имеют взаимные записи |
| SPARSE | AM, ARS | [Sample](project/Source/Game/World/TerraSystemLinks.cpp) | Нет консервативного переноса по уровням |
| PREC | SPARSE | [AdaptiveScalarAdd](project/Source/Game/World/TerraSystemLinks.cpp) | Только сводка |
| NUM | AM | [CentralFieldAccelF64](project/Source/Game/AM/AMNumericalCore.cpp) | Не все интеграторы переведены |
| RIGID | AM, ZONE | [BalanceMotion](project/Source/Game/Levels/SliceMotion.cpp) | Работа создания поверхности открыта |
| FRACTURE | RIGID | [CommitCut](project/Source/Game/Levels/ZoneBodyPersistence.cpp) | Нужны повторные разрезы в независимых ветвях |
| SMS | RIGID, HEAT | [UpdateYardJoints](project/Source/Game/Playable/PlayableYardJoint.cpp) | Общая пластичность и FEM не допущены |
| GRAV | TIME, NUM | [CaptureWell](project/Source/Game/Runes/GravityWellActor.cpp) | Проверено восстановление источника, не все траектории |
| SPH | TIME, AM | [Step](project/Source/Game/Runes/WaterSphCore.cpp) | Остаток REST после 600 кадров |
| SPHOBS | SPH | [ComputeDensityPressure](project/Source/Game/World/TerraSystemLinks.cpp) | Не пишет состояние |
| CSR | SPH | [WaterSph](project/Source/Game/Runes/WaterSphNeighbors.h) | Нужна смена фазы |
| SIMD | SPH | [VectorSqrt](project/Source/Game/Runes/WaterSphCore.cpp) | Нет подтверждения на полной нагрузке |
| ICE | AM, TIME | [PrepareWaterStep](project/Source/Game/Terrain/StTerrainLakeVolume.cpp) | Полный сон отдельного куба не прошёл |
| FLOAT | ICE, RIGID | [Buoyancy](project/Source/Game/Runes/RuneBuoyancyComponent.cpp) | Приближённое погружение |
| GAS | HEAT, TIME | [AdvanceVaporFields](project/Source/Game/World/TerraSystemLinks.cpp) | Нет межисточникового переноса |
| HUMID | GAS, EM | [LocalHumidity](project/Source/Game/Physics/EMNetworkSubsystem.cpp) | Нужен эталон проводимости |
| HEAT | AM, TIME | [ThermalPropagation](project/Source/Game/Materials/ThermalPropagationSubsystem.cpp) | Проверить эквивалентность непрерывному шагу |
| CHEM | HEAT | [MaterialContactReactions](project/Source/Game/Materials/MaterialContactReactions.cpp) | Нет полного покрытия каталога |
| FIRE | CHEM, GAS | [StepFireSpreadAssist](project/Source/Game/Runes/RuneWindSubsystem.cpp) | Закрытый кислородный баланс не доказан |
| EM | AM, TIME | [RestoreNodeCharge](project/Source/Game/Physics/EMNetworkSubsystem.cpp) | Нет сравнения всех переходов с непрерывным расчётом |
| B | EM | [SampleMagneticTesla](project/Source/Game/Physics/EMNetworkSubsystem.cpp) | Нужен независимый векторный эталон |
| PLAYER | RIGID | [CharacterOwner](project/Source/Game/Characters/TerraCharacterMovement.cpp) | Нет полного аудита реакции груза |
| F11 | PLAYER | [ObserveCargoContact](project/Source/Game/Playable/PlayableLabDirector.cpp) | Измерение без второго импульса |
| F06 | RIGID | — | Нет допуска по четырём критериям |
| GRIP | PLAYER | [Grip](project/Source/Game/Playable/PlayableWoodGrip.cpp) | Материал захвата проверен на фикстуре |
| RUNES | TIME, AM | [RuneCaster](project/Source/Game/Runes/RuneCasterComponent.cpp) | Порядок при отмене цепи |
| FOREST | WGS, FRAME | [Forest](project/Source/Game/Terrain/StTerrainForestSave.cpp) | Проверить старые снимки без записей |
| YARD | FRAME, SMS | [LoadYard](project/Source/Game/Playable/PlayableYardJoint.cpp) | Смена каталога при сохранённой сборке |
| CRAFT | AM, SMS | [Craft](project/Source/Game/World/TerraCraftGraph.cpp) | Ограниченные операции |
| WORK | CRAFT, CROSS | [AdvanceWorkshop](project/Source/Game/World/TerraWorkshop.cpp) | Нет универсального планирования |
| HAUL | WORK, PLAYER | [SyncCarrier](project/Source/Game/World/TerraCargo.cpp) | Конкурентные владельцы партии |
| REGION | TIME, WGS | [TrackRegions](project/Source/Game/World/TerraRegions.cpp) | Нет эквивалентности всех детальных траекторий |
| AGENT | REGION | [AdvanceWorkshop](project/Source/Game/World/TerraWorkshop.cpp) | Ограниченный агентный сценарий |
| ECON | REGION, AGENT | [FTerraSystemLinks](project/Source/Game/World/TerraRegions.cpp) | Нет полной рыночной экономики |
| VIS | ARS, SAR | [SetSplashPressure](project/Source/Game/World/TerraSystemLinks.cpp) | Отрисовка и стоимость GPU не измерены |
| LAB | FRAME | [AdvanceWorldBatch](project/Source/Game/Playable/PlayableLabDirector.cpp) | Нет проверки автономного релиза |
| FIELD | TIME | [Field](project/Source/Game/Runes/FieldResolution.cpp) | Нет общего обмена всеми парами |
| ALLOY | WORK | [FTerraSystemLinks](project/Source/Game/World/TerraBlend.cpp) | Проверить неоднородный состав |
| CAST | RUNES | — | Связь с общим сохранением не установлена |
| CREATURE | REGION | — | Нет подтверждённого маршрута TerraLab |
| NPC | AGENT | — | Нет общего владельца поведения |
| COMBAT | PLAYER | — | Сохранение не показано |
| STORY | LAB | — | Не подтверждено общим прогоном |
| STELLAR | GRAV | — | Нет отдельного доказанного подключения в лаборатории |
| ROOM | RUNES | — | Отдельная среда исполнения |
