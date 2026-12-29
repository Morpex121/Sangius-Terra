# Реестр систем Genesis · этап 14

[Общий план](ALPHA-CORE.md) · [Состояние](ALPHA-STATE.json)

Первичная сверка исходников и отчётов. Наличие файла подтверждает реализацию или прототип. Доступность в Alpha13 устанавливается отдельно по вызову из игры и результату. Названия без расширения относятся к Game/Source/Game либо к внешнему репозиторию в соответствующей строке.

## До фиксации ядра

| Система | Источник и граница интеграции | Ближайшее действие |
|---|---|---|
| Terrain, WGS | StTerrainWorld, StTerrainZones, StTerrainScatter, StTerrainLod, ветка 4da50c0d | Сопоставить ID объекта генератора и игрового чанка при возврате. |
| WMS, World, Playable | ZoneStateSubsystem, ZoneSaveGame, StTerrainForestSave, PlayableLabJournalSave, d46865db | Развести постоянное состояние, журнал и стенд TT5. Установить путь восстановления каждой части дерева и настила. |
| SPF | SangiusPhysicsFramework, SPF-StateFix, StatefulFacade, ThermalSnapshot, MatterSeparation | Сверить используемый адаптер с исправлениями 9245bcf. Проверить применимость прежних замечаний к состоянию и ревизии. |
| Физическая сцена и Chaos | RunePhysicsSceneSubsystem, RunePhysicsWorldSubsystem, RunePhysicsComponent, RuneCaptureJournalSubsystem, RuneAggregateLedger | Определить владельца тела при захвате, освобождении, разделении и выгрузке. Разобрать провал под грунт в Gebo. |
| Геометрия и разрушение | SliceRouter, SliceGeometry, RuneHybridSliceCut, RuneRoomSparseVoxel, FractureGC | Проследить действующий путь реза и отдельный путь ударного разрушения. Исключить повторное создание частей. |
| Каталог и AM | Data, MaterialRegistrySubsystem, MaterialStateComponent, MaterialProfile, MaterialTransform | Удержать связь материала, массы, энергии и формы при смене представления. |
| Время и бюджеты | GameTimeSubsystem, SimLoadGovernor, SimLoadShard, RuneActiveBodyBudget | Определить, кто назначает шаг и лимит активных тел. Сверить с SAR до подключения управления. |
| ARS | ArsStaticVisualBackend, ArsMutableVisualBackend, ArsContracts | Найти игровой вызов для дальнего вида и снятия представления уничтоженного объекта. |
| SAR | SangiusAdaptiveRuntime main 20b3162, sar/cross-system-foundation-1 ac42fc7, sar/integration-ready-1 2da7c21 | Сверить фактическую версию адаптера. Последняя указанная ветка передана в режиме наблюдения. Активное управление рассматривать отдельно на 18. |
| WPS, MCS, MEMORY/MB | Для WPS не подтверждены путь и назначение. MCS и MEMORY/MB упомянуты в отчёте R3. | Установить по манифестам точные названия, репозитории и границы. Не приписывать им функции соседних систем. |

Для этапа 15 обязательны единый ID и владелец тела, сохранение, повторное воздействие и отсутствие дублирования. Остальные системы получают определённые точки подключения. Уточнение названия само по себе не блокирует игровой маршрут.

## Расширение общего ядра

| Этап | Что переиспользовать | Игровой результат или вопрос |
|---|---|---|
| 16. Тепло, реакции и горение | ThermalPropagationSubsystem, ThermalExpansionContact, MaterialContactReactions, Physics/MaterialReactions, SPF SpatialThermal | Передача тепла соседу и пожар с сохранением изменений. Исключить двойное начисление энергии. |
| 16. Электричество и магнетизм | EMNetworkSubsystem и внешние SPF Circuits, RLC, Induction, EddyCurrent, MagneticMaterials, Electromechanical | Определить доступные игровые воздействия на проводник. Внешние решатели подключать только при выявленном пробеле. |
| 17. SMS, опоры и соединения | SupportLossStand, PlayableYardJoint, исследования 0313e4eb и 51b708d0 | Отличить физическое крепление от расчёта прочности. Связать потерю опоры с сохранением конструкции. |
| 17. Крафт и сплавы | Каталог материалов, MaterialTransform, отчёт R2 | Найти путь от смешивания до нового предмета. Сборку из нескольких материалов и зачарование через UI учитывать отдельно. |
| 18. Производительность | ARS, SAR, SimLoad, бюджеты тел, StTerrainLod | Сравнить одну сцену до и после. Сохранить последствия действий вдали. |
| 19. Вода, AM/SPH и плавучесть | RuneShallowWaterSubsystem, WaterSphCore, RuneBuoyancyComponent, StTerrainWaterBridge, RuneWaterSplashPresenter, de40b0c4 | Проследить переход между объёмом, активной водой и льдом без двойного учёта. Отдельно проверить доступность шага SPH в игре. |
| 19–20. Ветер и окружение | RuneWindSubsystem, EnvironmentModifier | Найти потребителей ветра и проверить воздействие на свободное тело. |
| 20. Магия и поля | Casting/CastDispatcher, Magic/CastPipeline, RuneCasterComponent, RuneEffectSolver, FieldResolution, исследования 0d35d803 и 2c3a6fe7 | Отследить путь от выбранной цепочки до реакции материала. Сохранить Tab и пять слотов. |
| 20. Космические эффекты | StellarPhysics, GravityWellActor, RuneCosmicPresentationComponent | Отделить временное поле от ритуала с поглощением, коллапсом и сверхновой. |
| 21. Исследование и движение | RuneLocomotionBindings, RuneParkour, Characters, Terrain | Проверить переход между зонами, препятствия и возвращение к изменённому объекту. |
| 22. Существа и бой | CreatureBehaviorComponent, CreatureDropComponent, EnemyCharacter, SwordComponent, StatusEffectComponent, NPCCastRequest | Провести одну встречу с реакцией на поле, удар и изменение окружения. |
| 22. Развитие, NPC и повествование | MagicProgression, BasicNPC, AuthoredInteractions, SilentOneEvent | Найти доступные события и связать первое взаимодействие с изменением состояния героя. |
| 23. Представление и интерфейс | ChainBuilderWidget, RuneHudSubsystem, MaterialVisualResolver, RuneSchoolVfx, Tree1B 2b099ffb | Проверить читаемость выбора рун и видимость последствий в кадре. |

Контекст ограничений содержат [аудит R2](../TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/REPORT.md) и [отчёт R3](../TERRALAB-R3-PHYSICS-ACTIVATION-1/REPORT.md). Их выводы относятся к своим версиям. Обновлять строки по мере проверки, указывая точку вызова, статус и доказательство.
