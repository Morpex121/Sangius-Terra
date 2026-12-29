# Карта систем

Учитываются отдельные возможности исполнения. 57 веток пересекаются с ними и не прибавляются к числу работающих систем. Сведения о ветках, исходных коммитах, зависимостях и минимальных шагах находятся в [реестре](manifests/INTEGRATION-STATUS.json). Успех проверки означает только названную операцию. Для непроверенных точек приведён файл и ориентир в коде. Отсутствие подтверждённого артефакта отмечено null.

### ACTIVE_VERIFIED · 29

- **FRAME** · Общий мир, секции и резервная ревизия — Game.Central.WholeWorld / stage 4 · PASS
- **ZONE** · Реестр тел и срок жизни — Game.World.ZoneBodyStateRoundTrip · PASS
- **CAT** · Каталог свойств и состав — Game.Central.WholeWorld / stage 1 · PASS
- **AM** · Масса и удельная энтальпия — Game.Central.WholeWorld / stage 2 · PASS
- **SPF** · Перенос выбранных правил AM, баланс частей — Game.Central.WholeWorld / stage 2 · PASS
- **WGS** · План ресурсов и материализация — Game.Central.WholeWorld / stage 1 · PASS
- **WMS** · Проекции TT3–TT5 и каталога — Game.Central.StoredCopperProjection · PASS
- **ARS** · Видимость и выбор ближайших представлений — Game.ARS.Spatial.BoundedLocalQueryAndTeleport · PASS
- **SIM** · SIM-LOAD, сон и лимиты — Game.SimLoad.GovCapsMassConserved · PASS
- **TIME** · Фиксированный шаг и локальные часы — Game.Runes.Physics.StepTime.ExactPartition · PASS
- **CROSS** · Обмен работой и источниками — Game.Central.WholeWorld / stage 3 · PASS
- **NUM** · Численное ядро гравитации и звука — Game.AM.Numerics.GravityFieldAndPair · PASS
- **RIGID** · Механика Chaos, разрез и скорость частей — Game.Central.WholeWorld / stage 2 · PASS
- **FRACTURE** · Разрушение, пыль, наследование — Game.Central.WholeWorld / stage 2 · PASS
- **GRAV** · Гравитационный источник — Game.Central.WholeWorld / stage 2 · PASS
- **CSR** · Повторное использование соседей — Game.Water.SphNeighbor.FinalRdParity · PASS
- **ICE** · Переход лёд–вода и возврат массы — Game.Water.SphLedgerThawLatticeStep · PASS
- **GAS** · Плитки пара и давление — Game.Central.WholeWorld / stage 3 · PASS
- **PLAYER** · Перемещение и перенос груза — Game.Characters.WorldFirstMotion · PASS
- **GRIP** · Захват и оплаченная работа — Game.Central.GripMaterial · PASS
- **FOREST** · Деревья TT0–TT2 и лес — Game.Central.WholeWorld / stage 2 · PASS
- **YARD** · Настил, крепления и восстановление древесины — Game.Central.WholeWorld / stage 2 · PASS
- **CRAFT** · Граф сборки и переработки — Game.World.TerraCraftGraph · PASS
- **WORK** · Производство, фасовка и плавка — Game.Central.WholeWorld / stage 3 · PASS
- **HAUL** · Логистика сырья и доставка — Game.Central.WholeWorld / stage 3 · PASS
- **REGION** · Регионы и удалённый ход — Game.Central.WholeWorld / stage 3 · PASS
- **AGENT** · Агент и распределение смены — Game.Central.WholeWorld / stage 2 · PASS
- **ECON** · Запасы, потребление и производство — Game.Central.WholeWorld / stage 3 · PASS
- **LAB** · Директор и журнал — Game.Central.WholeWorld / stage 1 · PASS

### OBSERVER_ONLY · 6

- **SAR** · Оценка нагрузки для governor — STATIC_REVIEW · NOT_RUN
- **ADAPT** · Разделение интервала и остатка — STATIC_REVIEW · NOT_RUN
- **SPARSE** · Ячейки массы, энтальпии и заряда — STATIC_REVIEW · NOT_RUN
- **PREC** · Адаптивная точность заряда ячейки — STATIC_REVIEW · NOT_RUN
- **SPHOBS** · Сравнение копий при TerraObserveSPH — STATIC_REVIEW · NOT_RUN
- **F11** · Предложение контактного импульса — STATIC_REVIEW · NOT_RUN

### CONNECTED_UNVERIFIED · 14

- **LOD** · Ближний, средний и дальний шаг — STATIC_REVIEW · NOT_RUN
- **SMS** · Устойчивость опор и напряжения — STATIC_REVIEW · NOT_RUN
- **SIMD** · Пакетный корень расстояний FP64 — STATIC_REVIEW · NOT_RUN
- **FLOAT** · Выталкивающая сила и сопротивление — STATIC_REVIEW · NOT_RUN
- **HUMID** · Влажность влияет на проводимость — STATIC_REVIEW · NOT_RUN
- **HEAT** · Контактное тепло и фазовый переход — STATIC_REVIEW · NOT_RUN
- **CHEM** · Реакции материалов — STATIC_REVIEW · NOT_RUN
- **FIRE** · Горение и перенос ветром — STATIC_REVIEW · NOT_RUN
- **EM** · Сеть зарядов и джоулев нагрев — STATIC_REVIEW · NOT_RUN
- **B** · Магнитное поле и сила Лоренца — STATIC_REVIEW · NOT_RUN
- **RUNES** · Применение рун и полей — STATIC_REVIEW · NOT_RUN
- **VIS** · Niagara для пыли и брызг — STATIC_REVIEW · NOT_RUN
- **FIELD** · Поле и расчёт работы — STATIC_REVIEW · NOT_RUN
- **ALLOY** · Смешение фракций — STATIC_REVIEW · NOT_RUN

### BLOCKED · 2

- **SPH** · Динамическая вода при TerraLiveWater — Game.Water.SphSleepFullPath · FAIL
- **F06** · Биомеханика мягкого вещества — STATIC_REVIEW · NOT_RUN

### NOT_CONNECTED · 7

- **CAST** · Запросы применения заклинаний — STATIC_REVIEW · NOT_RUN
- **CREATURE** · Поведение существ и экология — STATIC_REVIEW · NOT_RUN
- **NPC** · Базовый NPC — STATIC_REVIEW · NOT_RUN
- **COMBAT** · Бой и эффекты состояния — STATIC_REVIEW · NOT_RUN
- **STORY** · Сценарные взаимодействия — STATIC_REVIEW · NOT_RUN
- **STELLAR** · Звёздная физика — STATIC_REVIEW · NOT_RUN
- **ROOM** · Транзакции комнаты рун — STATIC_REVIEW · NOT_RUN
