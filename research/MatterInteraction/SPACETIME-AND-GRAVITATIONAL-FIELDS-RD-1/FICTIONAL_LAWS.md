# FICTIONAL_LAWS — что вымышлено, а что физика

| ID | Закон/механика | Класс | Что можно заявлять | Что НЕЛЬЗЯ заявлять |
|---|---|---|---|---|
| F1 | Произвольная карта темпа `r=dτ/dT≥0` (TimeRate, локальные часы, замедление/остановка) | FICTIONAL_LAW_CLOCK_RATE_MAP | Детерминированный планировщик доменов, интеграл τ, заморозка r=0, две политики границы | «Это ОТО-замедление времени/гравитационная дилатация»; «GlobalTimeDilation = локальное время» |
| F2 | Uniform/softened gravity, симлектические интеграторы, приливный тензор, работа поля | PHYSICS_CLASSICAL_NEWTONIAN | Ньютоновская механика в SI, сходимость, инварианты, oracle-формулы | ОТО, сингулярность, физический горизонт |
| F3 | Rigid portal (стат./движущийся), изометрия SO(3) | FICTIONAL_LAW_PORTAL | Групповые тождества, сохранение массы/энергии для статической изометрии, работа движущегося портала в ledger, CCD exactly-once | Релятивистский портал/кротовая нора; сохранение энергии для движущегося портала без источника |
| F4 | Non-isometric affine chart | PHYSICS_DIFFERENTIAL_GEOMETRY_GENERALIZED_CHART (модель, не физика мира) | Якобиан/объём/поток/градиент/roundtrip, различие passive/active | «Координатное растяжение — это гравитация»; «сохранение расстояний» |
| F5 | Topology rupture/cut/reconnect | FICTIONAL_LAW_TOPOLOGY_TRANSACTION | Атомарные транзакции, generation, exactly-once, сохранение массы, rollback | «Скрытое удаление вещества»; невыпуклая 3D-геометрия решена (OPEN) |
| F6 | Extreme field proxy «звезда/ЧК» | FICTIONAL_LAW_EXTREME_FIELD_PROXY | Конечное мягкое поле, адаптивные подшаги, захват в резервуар массы+энергии | Физическая ЧД, горизонт событий, сингулярность, ОТО-точность |
| F7 | Stellar BlackHole `TimeRate -= 0.9·dt` (production) | FICTIONAL_LAW_CLOCK_RATE_MAP (gameplay) | Игровое замедление до 0, заморозка обмена | Физическая дилатация; сохранение энергии при захвате массы (нужен ledger) |
| F8 | Pair-clock `min(rA,rB)` (production) | FICTIONAL_LAW_CLOCK_RATE_MAP (Policy A) | Один множитель на шаг, freeze при 0, консервативность закрытой пары | Что это выведено из метрики; что это единственно возможная политика (есть B) |
| F9 | GRAV_PULL floor 12 м/с² в `AGravityWellActor` | GAMEPLAY_ABSTRACT / FICTIONAL | «Внутри радиуса тянет не слабее floor» (игровой дизайн) | «Это ньютоновское поле μ/r²» (floor ломает формулу вне ближней зоны) |
| F10 | Приливный прокси `σ=4ρμR²/d³` в GravityWellActor | GAMEPLAY_ABSTRACT | Игровая оценка напряжения | Точный тензор напряжения/разрушение E3 (E3/HIGH-04 OPEN) |
| F11 | Blink AetherTeleport/ApplySpace | GAMEPLAY_ABSTRACT | Мгновенное перемещение с проверкой выхода | «Портал» (нет парного отображения/скорости/CCD) |

Keeper: GAMEPLAY-константы (floor, caps, `GravityStatusSeconds=3`, `CosmicRadiusUU=200+40√R`,
`CosmicLifetimeS=3+0.3√R`, `VDash=200+126.5√R`, `ShiftDash=1200uu`, `TeleportDistance=800cm`)
не менять и не выдавать за физические законы. Свобода рунических комбинаций (RuneMatrix пары/
тройки) сохраняется; оба даша и двойной прыжок — контракт (S01 raw contract, аудит A12).
