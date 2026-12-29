# Карта систем TerraLab

Исходники на 20f4586c0914ce989368a8789da148ffd2b0c405. Ссылки от Game/Source/Game. Статус всех строк REFERENCE_ONLY, исполнение описано отдельно в REPORT.md. Последний столбец DESIGN_ONLY.

| Система | Код | AS-IS | Единицы | TO-BE |
|---|---|---|---|---|
|AM|`World/TerraSystemLinks.cpp:44` · `SumNeumaier`|Редукция массы продуктов реза|FP64 кг|Оценка ошибки интегратора и выбор SIMD по области|
|SPF|`Levels/ZoneBodyPersistence.cpp:292` · `MatterNativeStateFromEnthalpy`|Фаза на момент реза из профиля материала при согласии температур|Дж/кг, К|Единая модель фаз и состава газов|
|SMS|`Playable/PlayableYardJoint.cpp:24` · `SmsComponentsFull`|Компоненты связности трёх деталей по связям Chaos|индексы|Измеримая прочность швов и разрушение с независимостью от сетки|
|ARS|`World/TerraSystemLinks.cpp:218` · `CompleteBuild`|Отображение односоставных минералов без новой коллизии|см|Многосекционные тела и жизненный цикл аренды|
|SAR|`World/TerraSystemLinks.cpp:328` · `Shadow.SubmitSample`|Теневая телеметрия|мс, МиБ|Отдельное решение по управлению ресурсами|
|SIM-LOAD|`World/TerraSystemLinks.cpp:182` · `Load>=2`|Бюджет создания представлений|уровень|Честная очередь отложенных задач|
|WMS|`World/TerraSystemLinks.cpp:132` · `ProjectFrame`|Проекция TT5 в общую ревизию|ID, ревизия|Провайдер структур и многоматериальных тел|
|WGS|`Terrain/StTerrainLabTargets.cpp:217` · `Plan=&WmsDry`|Фиксированный план для меди|ID плана|Независимая от порядка генерация регионов|
|World Simulation|`World/TerraSystemLinks.cpp:68` · `Journal.Append`|События craft.cut пересобираются при записи и чтении|ID, с|Агенты, производство и возврат региона|
|Character Physics|`Playable/PlayableWoodGrip.cpp:160` · `OffcenterImpulseLedger`|Расчёт линейной работы захвата в центре масс|Дж, Н·с|Контакт с персонажем, вращение и ответный импульс|
|Crafting|`Levels/ZoneBodyPersistence.cpp:296` · `Cuts.Add`|История успешных резов TT3–TT5|кг, Дж, К|DAG обработки и соединений|
|EM|`Physics/EMNetworkSubsystem.cpp:508` · `BodyA->ApplyHeatEnergy`|Джоулев нагрев пары|Дж|Замкнутый баланс с источником и сохранение сети|
|Gravity|`Runes/GravityWellActor.cpp:150` · `Well->SpawnMu`|Исходная сила до масштабирования|м³/с²|Локальные часы и пространственные границы|
|Sparse|`World/TerraSystemLinks.cpp:298` · `Fields.Register`|Агрегация по ячейкам 2 м|Дж, заряд по API|Согласованный поток через halo и dirty frontier|
|Coupling|`World/TerraSystemLinks.cpp:246` · `Clock.Step`|Домен обмена world|с|Междоменный commit с повторной доставкой|
|Water|`Terrain/StTerrainLakeThermal.cpp:288` · `Core.ParticleCount()!=0`|Запрет снимка активных частиц|количество|Передача массы, тепла и импульса между разрешениями|
|Adaptive Time|`World/TerraSystemLinks.cpp:240` · `Split.StageBoundary`|Граница выборки через 0,5 с|с|Отдельные устойчивые шаги решателей|
|Scene|`Playable/PlayableLabDirector.cpp:650` · `Well.BaseMu`|Восстановление активных полей|см, с|Согласование с удалённой симуляцией|
|Persistence|`World/TerraWorldFrame.cpp:132` · `ZoneDisk::Replace`|Замена целой ревизии|байты|Откат всей живой сцены при семантической ошибке|
