# Карта связей

Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

| ID | Назначение | Зависит от | Статус | Проверка |
|---|---|---|---|---|
| FRAME | Общий мир, секции и резервная ревизия | ZONE | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 4 |
| ZONE | Реестр тел и срок жизни | CAT | ACTIVE_VERIFIED | Game.World.ZoneBodyStateRoundTrip |
| CAT | Каталог свойств и состав |  | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| AM | Масса и удельная энтальпия | CAT | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| SPF | Перенос выбранных правил AM, баланс частей | AM | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| WGS | План ресурсов и материализация | CAT, ZONE | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| WMS | Проекции TT3–TT5 и каталога | WGS, ZONE | ACTIVE_VERIFIED | Game.Central.StoredCopperProjection |
| ARS | Видимость и выбор ближайших представлений | WGS, SIM | ACTIVE_VERIFIED | Game.ARS.Spatial.BoundedLocalQueryAndTeleport |
| SAR | Оценка нагрузки для governor | SIM | OBSERVER_ONLY | STATIC_REVIEW |
| SIM | SIM-LOAD, сон и лимиты | ZONE | ACTIVE_VERIFIED | Game.SimLoad.GovCapsMassConserved |
| LOD | Ближний, средний и дальний шаг | SIM, TIME | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| TIME | Фиксированный шаг и локальные часы | ZONE | ACTIVE_VERIFIED | Game.Runes.Physics.StepTime.ExactPartition |
| ADAPT | Разделение интервала и остатка | TIME | OBSERVER_ONLY | STATIC_REVIEW |
| CROSS | Обмен работой и источниками | AM, TIME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| SPARSE | Ячейки массы, энтальпии и заряда | AM, ARS | OBSERVER_ONLY | STATIC_REVIEW |
| PREC | Адаптивная точность заряда ячейки | SPARSE | OBSERVER_ONLY | STATIC_REVIEW |
| NUM | Численное ядро гравитации и звука | AM | ACTIVE_VERIFIED | Game.AM.Numerics.GravityFieldAndPair |
| RIGID | Механика Chaos, разрез и скорость частей | AM, ZONE | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| FRACTURE | Разрушение, пыль, наследование | RIGID | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| SMS | Устойчивость опор и напряжения | RIGID, HEAT | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| GRAV | Гравитационный источник | TIME, NUM | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| SPH | Динамическая вода при TerraLiveWater | TIME, AM | BLOCKED | Game.Water.SphSleepFullPath |
| SPHOBS | Сравнение копий при TerraObserveSPH | SPH | OBSERVER_ONLY | STATIC_REVIEW |
| CSR | Повторное использование соседей | SPH | ACTIVE_VERIFIED | Game.Water.SphNeighbor.FinalRdParity |
| SIMD | Пакетный корень расстояний FP64 | SPH | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| ICE | Переход лёд–вода и возврат массы | AM, TIME | ACTIVE_VERIFIED | Game.Water.SphLedgerThawLatticeStep |
| FLOAT | Выталкивающая сила и сопротивление | ICE, RIGID | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| GAS | Плитки пара и давление | HEAT, TIME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| HUMID | Влажность влияет на проводимость | GAS, EM | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| HEAT | Контактное тепло и фазовый переход | AM, TIME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| CHEM | Реакции материалов | HEAT | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| FIRE | Горение и перенос ветром | CHEM, GAS | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| EM | Сеть зарядов и джоулев нагрев | AM, TIME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| B | Магнитное поле и сила Лоренца | EM | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| PLAYER | Перемещение и перенос груза | RIGID | ACTIVE_VERIFIED | Game.Characters.WorldFirstMotion |
| F11 | Предложение контактного импульса | PLAYER | OBSERVER_ONLY | STATIC_REVIEW |
| F06 | Биомеханика мягкого вещества | RIGID | BLOCKED | STATIC_REVIEW |
| GRIP | Захват и оплаченная работа | PLAYER | ACTIVE_VERIFIED | Game.Central.GripMaterial |
| RUNES | Применение рун и полей | TIME, AM | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| FOREST | Деревья TT0–TT2 и лес | WGS, FRAME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| YARD | Настил, крепления и восстановление древесины | FRAME, SMS | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| CRAFT | Граф сборки и переработки | AM, SMS | ACTIVE_VERIFIED | Game.World.TerraCraftGraph |
| WORK | Производство, фасовка и плавка | CRAFT, CROSS | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| HAUL | Логистика сырья и доставка | WORK, PLAYER | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| REGION | Регионы и удалённый ход | TIME, WGS | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| AGENT | Агент и распределение смены | REGION | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| ECON | Запасы, потребление и производство | REGION, AGENT | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| VIS | Niagara для пыли и брызг | ARS, SAR | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| LAB | Директор и журнал | FRAME | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| FIELD | Поле и расчёт работы | TIME | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| ALLOY | Смешение фракций | WORK | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| CAST | Запросы применения заклинаний | RUNES | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| CREATURE | Поведение существ и экология | REGION | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| NPC | Базовый NPC | AGENT | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| COMBAT | Бой и эффекты состояния | PLAYER | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| STORY | Сценарные взаимодействия | LAB | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 1 |
| STELLAR | Звёздная физика | GRAV | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| ROOM | Транзакции комнаты рун | RUNES | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 3 |
| terralab/adaptive-time-cross-system-rd-1 | Split.StageBoundary разделяет время наблюдателя и остаток. Универсального адаптивного шага для всех решателей нет. | ADAPT | OBSERVER_ONLY | STATIC_REVIEW · partial adoption, see ADAPT |
| terralab/am-adaptive-numerical-precision-rd-1 | AdaptiveScalar из AM применяется к сводке заряда пространственной ячейки с бюджетом 1 нКл. Точность ЭМ-сети и записей мира не менялась. | PREC | OBSERVER_ONLY | STATIC_REVIEW · partial adoption, see PREC |
| terralab/am-arithmetic-throughput-rd-1 | Сравнения скорости арифметики не управляют выбором алгоритма. | NUM | CPU_PROTOTYPE | STATIC_REVIEW |
| terralab/am-d3d12-physics-compute-rd-1 | Прототип GPU и локальные HLSL сохранены отдельно. Запуск с D3D12 сам по себе включает графику, физику на GPU не подтверждает. | SIMD | NOT_CONNECTED | STATIC_REVIEW |
| terralab/am-numerical-core-native-1 | Массы, скорость звука, CentralFieldAccelF64 для воды вне ядра источника и TidalDifferentialAccelF64 для напряжения. Вся система на новый интегратор не переводилась. | NUM | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see NUM |
| terralab/am-sph-physical-candidate-1 | В WaterSphWorld используется FCandidateCore::SoundSpeed. Полный шаг кандидата не заменил действующий SPH. | SPH | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see SPH |
| terralab/am-vectorized-physics-kernels-rd-2 | В расчёт плотности активной воды перенесён OP_SQRT FP64 для четырёх расстояний через VectorSqrt UE. Остальные операции пакета не подключены. | SIMD | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see SIMD |
| terralab/ars-01-native | Контракты и стенд. Текущую визуализацию см. ARS-02. | ARS | SUPERSEDED | STATIC_REVIEW |
| terralab/ars-01-verify | Проверка ARS, игрового обработчика не добавляет. | ARS | DESIGN_ONLY | STATIC_REVIEW |
| terralab/ars-02-geometry-instancing-lod | Project создаёт ограниченные представления минералов и частей через mutable backend. Многосекционные меши добавлены после прогона. ArsSpatialPolicy управляет дополнительными мешами TT3–TT5 по дистанции, дальние тела используют исходное отображение. Общего LOD всего мира нет. | ARS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see ARS |
| terralab/ars-foundation-1 | Основание контрактов ARS. Собственного игрового цикла нет. | ARS | SUPERSEDED | STATIC_REVIEW |
| terralab/blender-rd-2 | Вариант подготовки визуала. В рабочем маршруте выбран вариант visual-quality. | VIS | NOT_CONNECTED | STATIC_REVIEW |
| terralab/central-wms-multibody-preflight-1 | Анализ перехода WMS к множеству тел. Переход на универсальный провайдер не завершён. | WMS | DESIGN_ONLY | STATIC_REVIEW |
| terralab/character-physics-native-1 | Учет работы при захвате и вращении, импульсов рывка и прыжка. Масса груза добавлена позже. Захват передаёт ответный линейный импульс персонажу через CharacterMovement. Вращение игрока и баланс тела не закрыты. | PLAYER | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see PLAYER |
| terralab/character-physics-rd-1 | Прототип персонажа. В игру перенесены отдельные функции Native. | PLAYER | SUPERSEDED | STATIC_REVIEW |
| terralab/cross-system-coupling-native-1 | Первая редакция обмена. Не считать ещё одним каналом передачи энергии. | CROSS | SUPERSEDED | STATIC_REVIEW |
| terralab/cross-system-coupling-native-2 | Промежуточная редакция договорённостей обмена. Отдельной симуляции нет. | CROSS | SUPERSEDED | STATIC_REVIEW |
| terralab/cross-system-coupling-native-3 | FClockScheduler и FEnergyLedger отслеживают время и потоки воды. Полной транзакции между всеми решателями нет. | CROSS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see CROSS |
| terralab/electromagnetic-matter-interaction-rd-1 | Игровая ЭМ-сеть передаёт заряд и нагревает тела. Заряд сохраняется при резе. Полный решатель ветки и баланс внешних источников не подтверждены. | EM | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see EM |
| terralab/field-matter-coupling-rd-2 | Отдельные воздействия полей на тела и воду реализованы игровым кодом. Универсального обратного обмена нет. | FIELD | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see FIELD |
| terralab/gameplay-references-rd-3 | Референсы механик. Не модуль исполнения. |  | DESIGN_ONLY | STATIC_REVIEW |
| terralab/master-independent-audit-1 | Исторический аудит. Не является подтверждением текущей сборки. |  | DESIGN_ONLY | STATIC_REVIEW |
| terralab/master-remediation-1 | Первая серия исправлений и контрольных материалов. Отдельной игровой системы нет. |  | DESIGN_ONLY | STATIC_REVIEW |
| terralab/master-remediation-2 | Повторный аудит. Исторический агрегат имел 27 отказов критериев. Свежего полного повторения нет. |  | DESIGN_ONLY | STATIC_REVIEW |
| terralab/matter-interaction-native-1 | MatterThermalCore и ActiveCoarse используются. GasCore переносит пар в локальном прогнозе на секунду по 125 ячейкам. Постоянного переноса массы газа в мире нет. Вклад источников распространения огня суммируется до изменения каждой цели, очередь источников циклическая. Полный ReactionCore и общий порядок всех реакций остаются открыты. | GAS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see GAS |
| terralab/matter-interaction-rd-1 | Исследования фаз и реакций. Игровое горение реализовано отдельно от демонстрационного газового реактора. | HEAT | SUPERSEDED | STATIC_REVIEW |
| terralab/matter-separation-and-biomechanics-rd-1 | F11 оценивает нормальный импульс персонажа по массе с грузом, инерции поворота груза относительно общего центра масс и скорости точки контакта. Дубли одного компонента за кадр отсекаются, Chaos сохраняет управление. Сухая сортировка на верстаке восстанавливает две исходные партии с непересекающимися плотностями. F02 ограничивает тягу упругого захвата на G, оценка растяжения выводится по M. Суставы не моделируются. F06 не прошёл четыре критерия исходной ветки. | F11 | OBSERVER_ONLY | STATIC_REVIEW · partial adoption, see F11 |
| terralab/physical-crafting-and-manufacturing-rd-1 | Рез, сборка опор и фасовка. После прогона перенесены правила графа, ручной сбор и обработка. Подключены сортировка по плотности и полное сухое смешивание двух партий с учётом состава, теплоёмкости, склада, груза и журнала WorldSim. Добавлено литьё цельной партии металла с внешним нагревом и охлаждением, временем, ограничениями материала, резервированием и возвращением к работе после загрузки. Усадка, течение расплава, пластическое формование, смешивание жидкостей и произвольная линия остаются открыты. | CRAFT | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see CRAFT |
| terralab/playable-experience-1 | Вход через L_TerraLab, директор, управление и HUD. Новая сборка Win64 этим не подтверждается. | LAB | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see LAB |
| terralab/rune-emergence-rd-1 | Игровые руны действуют через RuneCaster и физику. Применение исследовательской модели возникновения свойств не установлено. | RUNES | CPU_PROTOTYPE | STATIC_REVIEW |
| terralab/simulation-optimization-rd-2 | В Play-World-Water плотность передаёт строки соседей в расчёт сил для 32–4096 частиц. В обычном режиме осталось сравнение копий при низкой нагрузке. Ускорение не измерено. | CSR | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see CSR |
| terralab/sms-rd1-rd2-remediation-1 | Исправления исследовательских критериев. Полноценная механика конструкций ими не подтверждена. | SMS | DESIGN_ONLY | STATIC_REVIEW |
| terralab/spacetime-and-gravitational-fields-rd-1 | Активны гравитационные источники, сохраняется их состояние. Локальный ход реакций расширен после прогона. Общих локальных часов всех систем нет. | GRAV | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see GRAV |
| terralab/sparse-field-final-rd-1 | Сводки массы, энтальпии и заряда по ячейкам 2/4/8 м. Нет общего переноса между уровнями детализации. Прототип чтения sparse snapshot отдельно заблокирован. | SPARSE | OBSERVER_ONLY | STATIC_REVIEW · partial adoption, see SPARSE |
| terralab/spf-am-unified-matter-core-1 | Вычисление фазы по удельной энтальпии и проверка баланса продуктов реза. Единой модели всех материалов нет. | SPF | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see SPF |
| terralab/sph-adaptive-world-water-rd-1 | Полный адаптивный переход между крупным и мелким представлением воды не включён. | SPH | CPU_PROTOTYPE | STATIC_REVIEW |
| terralab/sph-hydrodynamic-correction-rd-2 | Замена рабочего гидродинамического шага не подтверждена. Стабильность покоя остаётся открытой. | SPH | CPU_PROTOTYPE | STATIC_REVIEW |
| terralab/structural-matter-native-1 | SmsConnectivity проверяет опоры. Реакции Chaos, вес сырья и формы участвуют в проверке прочности. SmsFEM и SmsSparse дают оценку прогиба и растяжения столешницы в сводке M. Полное разрушение FEM и решётка остаются открыты. | SMS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see SMS |
| terralab/structural-matter-rd-1 | Исследование конструкций. Действующий участок см. структурный Native. | SMS | SUPERSEDED | STATIC_REVIEW |
| terralab/structural-matter-rd-2 | Следующая редакция механики. Независимого трёхмерного решателя в игре нет. | SMS | SUPERSEDED | STATIC_REVIEW |
| terralab/structural-matter-rd-3 | Продолжение исследования. Полная механика сплошных сред в игру не допущена. | SMS | SUPERSEDED | STATIC_REVIEW |
| terralab/structural-reference-rd-1 | Эталонные задачи для конструкций, не игровой решатель. | SMS | DESIGN_ONLY | STATIC_REVIEW |
| terralab/visual-material-trial-1 | Альтернативный вариант материалов. Не подтверждён как выбранная версия. | VIS | NOT_CONNECTED | STATIC_REVIEW |
| terralab/visual-quality-rd-3 | TreeCanopyOverlay объединяет шесть частей кроны. Общая замена визуала мира не выполнена. | VIS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see VIS |
| terralab/visual-tree-1b | Вариант кроны. В игре используется одна выбранная редакция. | VIS | SUPERSEDED | STATIC_REVIEW |
| terralab/water-adaptive-interface-and-stability-rd-3 | Устойчивый интерфейс разрешений не введён. Новая модель придонного трения проверку ещё не прошла. | SPH | CPU_PROTOTYPE | STATIC_REVIEW |
| terralab/water-system-comprehensive-rd-1 | Базовые исследования. Контакт озера и локальный лёд обслуживает игровой код. | SPH | SUPERSEDED | STATIC_REVIEW |
| terralab/water-system-comprehensive-rd-2 | Активный шаг воды доступен через Play-World-Water. В основной игре остаются контакт, тепло и лёд. Полный пакет исследований не перенесён. | SPH | BLOCKED | STATIC_REVIEW · partial adoption, see SPH |
| terralab/wgs-genesis-foundation-1 | WmsDry::PlayPlan задаёт объекты resource_object в Metal и Mixed. Их положение и размер читаются из плана, физические параметры берутся из каталога, ID выводится из ключа объекта. TT5 сохраняет старый ID. Процедурная генерация всех регионов независимо от порядка отсутствует. | WGS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see WGS |
| terralab/wms-01a | Первая редакция хранения. Не отдельная работающая база. | WMS | SUPERSEDED | STATIC_REVIEW |
| terralab/wms-01b | Следующий формат WMS. Текущий мост описан в 01c-r2. | WMS | SUPERSEDED | STATIC_REVIEW |
| terralab/wms-01b-r1 | Промежуточная редакция 01b. Самостоятельный игровой путь не найден. | WMS | SUPERSEDED | STATIC_REVIEW |
| terralab/wms-01b-r2 | Повторная редакция 01b. Состояние мира записывает World-v2. | WMS | SUPERSEDED | STATIC_REVIEW |
| terralab/wms-01c | Исходная редакция 01c. Отдельное хранилище ограничено медью. | WMS | SUPERSEDED | STATIC_REVIEW |
| terralab/wms-01c-r2 | ProjectFrame сверяет медь TT5. ProjectStoneFrame строит и проверяет отдельные документы для TT3 и TT4 в одной ревизии. Дополнительные ресурсы проходят через общий ProjectCatalogFrame с ID из плана. Геометрия остаётся в зоне. Общий снимок может освобождать и восстанавливать геометрию нескольких материалов. Самостоятельный провайдер WMS ограничен медью. | WMS | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see WMS |
| terralab/world-simulation-native-1 | Журнал событий, потребности и смена рабочего, производство, посещения регионов, влажность и биом по высоте игрового ландшафта. Влажность влияет на масштаб травы и камыша, высота дополнительно ограничивает траву. После прогона подключены доставка и работа с формой. Мир сохраняет календарь WD0 и остаток до следующего тика. Нет общего населения, навигации и торговли между поселениями. | AGENT | CONNECTED_UNVERIFIED | STATIC_REVIEW · partial adoption, see AGENT |
| terralab/world-simulation-rd-1 | Исследования общества и экономики. В текущем мире перенесена ограниченная модель Native. | REGION | SUPERSEDED | STATIC_REVIEW |
| UCT | Проверка двух независимых резервуаров заряда | ZONE, FRACTURE | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| DRIVE | Замкнутый цилиндр станции | LAB, FRAME, EM | ACTIVE_VERIFIED | Game.Central.WholeWorld / stage 2 |
| JOULE | Тепло ребра сети | EM, HEAT | ACTIVE_VERIFIED | Game.Physics.EM.JouleHeating |
| terralab/architecture-convergence-rd-1 | Opus · консервативный перенос, термоцикл и EM | UCT | CONNECTED_UNVERIFIED | STATIC_REVIEW |
| terralab/cross-system-validation-rd-1 | Qwen · независимая проверка | FRACTURE | OBSERVER_ONLY | STATIC_REVIEW |


---

## Addendum: convergence refresh (30.12.2026, snapshot eb28d861)

Откат/стабилизация Codex в процессе. Пик интеграции 1ef838b7f3d6 (29.12) — checkpoint-ветка
terralab/integration-checkpoint-2026-12-30. Метрики пика (137/137 UE, SPH 512/512,
61 направление: 39 shared / 12 standalone / 6 connected / 3 observer / 1 blocked) —
исторические, не приписаны текущему HEAD.

### Новые системы convergence (AM/Convergence/)

| Система | Исходники | SHA | Статус | Вход → Выход |
|---|---|---|---|---|
| UCT-CORE | uct.hpp, ConservativeTransfer.cpp/.h | eb28d861 | CONNECTED_NEEDS_VALIDATION | обмены энергия/масса/заряд/импульс → консервативные трансферы |
| THERMO | thermo_cycle.hpp | eb28d861 | CONNECTED_NEEDS_VALIDATION | энтальпия/фазы → тепловой цикл |
| ELECTROMAGNETIC-CORE | em_core.hpp | eb28d861 | CONNECTED_NEEDS_VALIDATION | ток/потенциал → EM-обмен |
| SteamDrive | SteamDrive.h | eb28d861 | CONNECTED_NEEDS_VALIDATION | пар → привод станции/часы/save |

Связанные: SPH (WaterSphCore/World), озеро (StTerrainLake*), мир (TerraWorldFrame/
SystemLinks/SystemsSave/VisualResidency), EM (EMNetworkSubsystem), SI (PhysicalUnits),
ThermalRadiation. Дельта пик→текущий: 27 файлов (стабилизация воды/озера/мира/тесты).

### Статусы (словарь)

VERIFIED_SHARED_WORLD / VERIFIED_STANDALONE (пик, по первичным отчётам);
CONNECTED_NEEDS_VALIDATION (convergence-системы, текущий HEAD без повторного прогона);
EXPERIMENTAL / OBSERVER / BLOCKED / NOT_IMPLEMENTED (ANALYTIC-ADVANCE, SCHEDULER как модули);
ROLLED_BACK (по факту Codex); NOT_RUN (UE/GPU текущего HEAD).

###Campaign-3

research-queue/CLOUD-LAB-CAMPAIGN-3/H01…H08; старт HAIKU-START-HERE.md;
реестр manifests/RESEARCH-REGISTRY.json; дефекты KNOWN-DEFECTS.md; границы LIMITATIONS.md;
замеры PERFORMANCE-BASELINE.md; откат ROLLBACK-STATUS.md.
