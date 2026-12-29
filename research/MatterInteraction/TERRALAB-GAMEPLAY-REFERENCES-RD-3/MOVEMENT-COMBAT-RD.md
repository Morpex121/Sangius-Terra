# MOVEMENT-COMBAT-RD — Research A (траверсал) + B (честный агрессивный бой)

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · source-only + offline models. **Runtime NOT RUN.**
База `0d35d803`. Референсы: Sekiro (движение/вертикальность/читаемые паттерны),
Bloodborne (агрессивное парирование). Это принципы, НЕ клоны. Внешние наблюдения —
`REFERENCE-EVIDENCE.json` (E01–E04); адаптации — `MECHANIC-CATALOG.json` (M-A*, M-B*).
Offline-модель боя: `reference_models/combat_model.py` (HYPOTHETICAL_REFERENCE_MODEL_NOT_UE).

---

## 0. Что уже есть в коде (аудит, file:line)

| Подсистема | Статус | Факт |
|---|---|---|
| Pawn | IMPLEMENTED | `APlayerCharacter` abstract (`Characters/PlayerCharacter.h:23`), production `ATestRoomPlayerCharacter` (пустая оболочка, `Levels/TestRoomGameMode.h:20`). Кинематический CMC, **не Chaos-тело**. |
| CMC tuning | STUB (tuning) | `GravityScale=1.6, JumpZ=620, AirControl=0.35, BrakingDecelerationFalling=0` (`PlayerCharacter.cpp:89-92`); walk 600 / sprint 1500 (`.h:139-143`). **Нет subclass CMC.** |
| Input | PARTIAL | Enhanced Input: IA_RuneSlot1..5/Cast/Move/Look/Jump (`.cpp:236-283`); legacy C/V/Shift/Tab. **Нет attack/parry/dodge/LMB/RMB bindings.** `HandleTeleportInput` определён, но не привязан (ISLAND). |
| Mantle | IMPLEMENTED (LOG-09 violation) | `TryMantle` (`.cpp:492-539`): ledge 30–200uu, `LaunchCharacter(250 XY, 650 Z)` — **hardcoded дистанции/импульсы**, нарушает канон §10. |
| Grapple (C=Gebo) | IMPLEMENTED, force-authored | `RuneParkour.cpp:26-44`: ECC_Visibility trace, MaxDistance 1500, standoff 100, per-tick `LaunchCharacter(dir*1200)`; комментарий LOG-09 «no SetActorLocation». **Нет re-check LOS/прочности после attach, нет duration cap.** |
| Dash (V) | IMPLEMENTED | `RuneParkour.cpp:17-21` LaunchCharacter velocity override; `VDashDistanceUU(R)=200+126.5√R` (`RunePhysicsTypes.h:100-107`); Shift-dash 1200 fixed. |
| ExplosionJump | IMPLEMENTED (defect) | `RuneParkour.cpp:22-23` Launch(0,0,600); второй Space в воздухе. **Нет счётчика/cooldown → бесконечные air-jumps.** |
| AetherTeleport | IMPLEMENTED, input ISLAND | `RuneParkour.cpp:60-90`: 800uu, cd 1s, cost 30, exit-validated, **unswept SetActorLocation** (намеренный blink). `HandleTeleportInput` не привязан. |
| Parkour cost | DEFECT | `Spend` (`cpp:11-16`) строит цепь с **default Fehu** + `TrySpend` non-depleting → каждый parkour **растит** резонанс +1 и Void +0.2; ничто не гейтится. RuneParkour **не читает runes.csv** (семантика hardcoded). |
| CanonicalSpells | ISLAND/STUB | `Magic/CanonicalSpells.cpp:58-100`: movement-эффекты **STUB** (`ApplyChain` результат отброшен `:81`), Hover MISSING, 0 production callers; stale assertion `:119` («channel decreased» против non-depleting). |
| Sword | ISLAND | `Combat/SwordComponent.cpp:7-25`: instant box sweep dmg 25, ParryWindow 0.5 timer, `HandleParrySuccess`→ApplyStagger. **Нет production owner; `IsParrying()` никем не читается при ударе.** |
| Health/stagger | STUB lifecycle | `Runes/HealthComponent.cpp:23-29`: ApplyStagger/TickStagger есть, **TickStagger без production caller** (стаггер не истекает), **IsStaggered не читается AI**. |
| Enemy AI | PRIMITIVE | `Combat/EnemyComponent.cpp:10-25`: Idle/Chasing/Attacking/Retreating/Dead, distance-only perception, **instant ApplyDamage по cooldown 1.5s, без телеграфа/commitment/recovery**. |
| Stamina | **MISSING** | 0 hits по `Stamina` во всём Source. Канон §8 мандатирует; спринт бесплатный. |
| Animation | MISSING (combat) | Нет montage/notify в combat/characters; только `RuneAnimDemoActor` (ISLAND demo). |
| Navigation | MISSING | Нет AIModule/NavigationSystem в `Game.Build.cs`; нет navmesh/AIController; AI = direct AddMovementInput / SetActorLocation. |
| Resonance | IMPLEMENTED (non-depleting) | `ResonanceComponent.cpp:161-183`: TrySpend валидирует, `CurrentChannel += RuneCount`, `VoidEnergy += VoidGainPerCast` (flat), clamp 1000; Void decay τ=10с. **Канон таблица 0.01/0.02/0.05 (`WorldRulesData.h:24-26`) vs flat код — drift.** |
| TimeRate | IMPLEMENTED | `RunePhysicsTypes.h:57-74`: clamp[0,2], pair-clock min, true-zero, div guard 1e-4; fixed step 1/60 (`:50`). Pawn по умолчанию **без RunePhysicsComponent**; CustomTimeDilation только если Time-каст попал в персонажа (`RunePhysicsComponent.cpp:359-366`). |
| Blink cast-path | IMPLEMENTED | `ApplySpace` (`RunePhysicsComponent.cpp:325-334`): **swept** SetActorLocation, `SpaceBlinkDistanceCm=ΔSD×1000×factor`; Aether Δ0.15→150cm×M. Отдельно от parkour blink (unswept). |
| Gebo semantics | IMPLEMENTED | `RuneEffects.cpp:37-39`: `Gravity.Z -= 5*M` — **только вниз, NO levitation** (RD-2 FB-10). Grapple C использует Gebo номинально. |

**Вывод:** траверсал-фундамент есть (grapple force-authored, mantle, dash, blink), но
нарушает LOG-09 (hardcoded), не гейтится ресурсами, имеет дефекты (air-jump, cost,
unbound teleport). Бой — primitive instant-damage без телеграфа; парирование объявлено
каноном, но ISLAND и не интегрировано; стамина отсутствует. Это не «готовый бой», а
набор швов, на которых можно построить честный цикл малым гейтом.

---

## RESEARCH A — движение, вертикальность, паркур

### A.1 Принцип (из референса → абстракция)
OBSERVED (E02): Sekiro официально — «blend stealth, vertical traversal, and visceral
head to head combat». INFERRED (E03, не факт об устройстве): скорость вертикального
траверсала = непрерывность между опорами + короткие детерминированные переходы +
сохранение импульса + предсказуемые ограничения (grapple к точкам, не «за что угодно»).
Проверка гипотезы: запись игрового процесса с покадровым input→action / траекторией.

Абстрактный принцип: **вертикальность = граф affordance-опор + импульсные переходы +
сохранение импульса + fail-closed при недоступной опоре.**

### A.2 Три варианта traversal (сравнение)

| Вариант | Суть | Responsiveness | Физическая непрерывность | Производительность | Риск |
|---|---|---|---|---|---|
| **A-min: штатный movement + ограниченные affordances** | Оставить CMC; grapple/mantle/dash как сейчас, но починить дефекты (air-jump cap, cooldown, cost gating, bind teleport); affordance-опоры = реестр Near-тел | Высокая (CMC отзывчив) | Частичная (mantle hardcoded — LOG-09 violation остаётся) | Дёшево (CMC kinematic) | Низкий; не решает LOG-09 полностью |
| **A-phys: физически обусловленные переходы** | Все переходы — импульсы от массы/g_local/TimeRate (LOG-09); mantle/dash/grapple через Δv; pawn остаётся CMC, но импульсы выражены в SI на границе | Средняя (нужен tuning) | Полная (канон §10) | Дёшево-средне | Средний: tuning, граница SI/CMC |
| **A-hybrid: руническое усиление** | A-phys + руны: Raidho (Δv, cap 30 м/с), Gebo (прижим/колодец, **не левитация**), Aether (blink swept/unswept по правилам), Ehwaz (short blink). Усиление подчинено существующим каналам, не фиктивной иммунности | Высокая (руны дают опции) | Полная для импульсов; blink — дискретный по дизайну (канон space) | Средне (касты + физика) | Средний: reconcile cost/семантику; blink ≠ телепорт-чит |

**Рекомендация:** начать с **A-min починка дефектов** (S/M, низкий риск, observable в
TerraLab), затем **A-phys** для LOG-09-compliance (M), **A-hybrid** как расширение
после принятия ресурсов/семантики. Не строить полный climbing/wall-run (MISSING, большой
scope, не нужен для первого slice).

### A.3 Физическая модель траверсала (на существующих законах)
- Захват/опора: grapple к телу с материалом/прочностью; pull — импульс к точке standoff
  (как сейчас `RuneParkour.cpp:26-32`), **re-check LOS + integrity каждый тик**; выход
  сохраняет скорость. Опора разрушена (D) → срыв в тот же тик, падение с импульсом.
- Склон/трение/масса/инерция: CMC walkable normal Z≥0.7 (mantle), friction через CMC;
  для Chaos-тел — реальные контакты. Pawn кинематический: импульсы к pawn через
  LaunchCharacter (граница SI→UU явная, `PhysicalUnits.h`).
- Импульс: Δv = J/m; канон cap `MaxVelocityDeltaMs=30` (`RunePhysicsTypes.h:80`).
  Raidho velocity=10 (runes.csv:4) → oriented Δv; тройка RaidhoRaidhoFehu Vx+120 (RD-2 EXP-12).
- Гравитация: **только если подтверждено** — g=9.81 (LOG-08), Gebo `Gravity.Z -= 5*M`
  (вниз, колодец/прижим). **Левитация Gebo НЕ предполагается** (FB-10). Изменение g
  локально (GravityWellActor) влияет на прыжок/dash физически.
- Руническое воздействие: Raidho/Gebo/Aether — **только реально существующая семантика**
  (аудит Q4/Q9): Raidho Δv, Gebo down-gravity, Aether space blink. Никакого телепорта
  вместо физического действия для grapple/mantle; blink — отдельная дискретная механика
  по канону space (swept cast-path / unswept parkour с exit-validation).

### A.4 Разрушенная опора / выгруженная зона (fail-closed)
- Опора разрушена после выбора маршрута → affordance-реестр инвалидируется (M-A3),
  активный захват срывается, маршрут пересчитывается. Падение — через Chaos/CMC, не
  SetActorLocation.
- Опора/зона выгружена (SimLod Far) → affordance **unavailable**, захват refuse (лог),
  игрок не проваливается и не телепортируется. Island-wake NOT implemented (аудит D) —
  не полагаться на пробуждение Far-опоры; fail-closed.
- State identity: при допустимом lifecycle (cut/shatter с наследованием) identity тела
  сохраняется (SliceContinuation.Transfer, InheritThermalState); affordance привязан к
  body_id, не к визуалу.

### A.5 Лабораторная трасса (оригинальная, не копия уровня)
Оригинальная малая трасса в TerraLab (L_TestRoom / MaterialLab, не новый уровень):
- Горизонтальное перемещение: walk/sprint/dash (V) по прямой.
- Вертикальное: 3 опоры (камень/дерево/медь) на разной высоте; grapple (C) к каждой;
  mantle на уступ; ExplosionJump (1 раз) на площадку.
- **Два маршрута** к площадке: (1) grapple→опора→площадка, (2) mantle→уступ→dash→площадка.
- **Изменяемая опора**: одна опора разрушаема термошоком ([Fehu,Isa]); разрушение во
  время pull → срыв; маршрут 1 инвалидируется, маршрут 2 остаётся.
- **Один контраст среды**: Gebo-колодец у опоры (g_local↑) → прыжок/dash ниже/короче
  физически; или влажность (дерево влажное — не горит, но опора та же).
- **Независимый reset**: восстановление опор/маршрутов/состояния побитово (structure_model S7).

Оракулы трассы (предзаявлены):
1. Проходимость: оба маршрута достижимы до разрушения; после — только валидный.
2. Стабильность input→action: ≤1 тик задержка, детерминированно.
3. Нет провала/телепорта без причины: падение только при потере опоры/гравитации.
4. Явный fail при недоступной опоре (refuse + лог), не молчаливый провал.
5. Нет double-impulse: один dash/jump = один импульс; cooldown/счётчик соблюдён.
6. Сохранение state identity при допустимом lifecycle (cut/shatter наследование).
Измерения (FPS/latency) — **позднее в UE**, сейчас никаких заявлений.

### A.6 Минимальная демонстрация ДО масштабной боевой системы
**Grapple к разрушаемой опоре + срыв + fallback-маршрут.** Почему первая: использует
существующий force-authored grapple (IMPLEMENTED), связывает A и D через одну причину,
не требует боя/стамины/анимаций, observable в TerraLab, низкий риск. Починка air-jump
cap и bind teleport — малые довески. Это «вертикальность как инструмент», а не «паркур-шоу».

---

## RESEARCH B — агрессивный, честный бой

### B.1 Принцип (из референсов → абстракция)
OBSERVED (E01): Sekiro — commitment (атаки неотменяемы), perilous-атаки требуют правильной
реакции (выпад→Mikiri, размах→прыжок), deflect снимает максимум posture, победа через
posture break не HP. OBSERVED (E04, secondary): Bloodborne rally — возврат HP за быструю
контратаку после урона; агрессия обучается как необходимость.
INFERRED principle: **телеграф → commitment → окно реакции → одно разрешение → восстановление;
выгода за прочитанное действие, цена ошибки, неагрессивный выход всегда доступен.**
НЕ копируем posture/rally механику, кадры, оружие, атаки, персонажей.

### B.2 Representation vs Authority (разделение)
- **Authority/state**: детерминированная combat state machine + ресурсы + физика
  (контакт, импульс, масса, броня/сопротивление, свойства материи). Это авторитет.
- **Representation/player feedback**: анимации/знаки/звук/HUD — отдельные потребители
  (как ARS visual proxy ≠ physics authority, WATER-3a VFX масса 0). Телеграф = знак
  (поза/цвет/звук), объявляющий намерение ДО commitment; feedback не меняет исход.
- Игрок различает допустимую реакцию по **типу знака** (выпад/размах/накат), не по
  угадыванию. Знак видим ≥400 мс (PROPOSED) до контакта — честно (больше реакции ~250 мс).

### B.3 Модель цикла (оригинальные состояния)
`IDLE → SIGN (телеграф, тип объявлен) → DECISION (commitment, неотменяем изнутри) →
CONTACT (один тик разрешения) → OUTCOME → RECOVER (окно контратаки) → IDLE`.
Отмена DECISION — только внешняя причина: потеря опоры (D), стаггер от перехвата.
Игрок: `READY / ATTACKING (commitment 6 тиков) / PARRYING (окно 10 тиков) / DODGING (4 тика) /
STAGGERED / WHIFF (уязвимость 4 тика) / WITHDRAWN`.

Разрешение контакта (детерминированное, combat_model.py):
1. DODGING (input в [t−4,t−1]) → промах, длинный RECOVER врага.
2. PARRYING (input в [t−10,t−1], CANON 0.5с) → **ПЕРЕХВАТ**: урона нет, устойчивость −34,
   стаггер врага, окно контратаки; при устойчивости ≤0 → BREAK (обезврежен).
3. ATTACKING игрока landing в тот же тик → размен (обоюдный урон) — агрессия без чтения наказуема.
4. Иначе → урон игроку, короткий RECOVER врага.

Связь с физикой: дистанция/направление/импульс/масса/броня/материя входят в контакт
(текущий sword sweep — box trace; proposed: контакт через физическую дистанцию +
сопротивление материала брони, не только HP). **Не сводить весь бой к Chaos**:pawn
кинематический, бой — deterministic state + физические последствия (импульс от удара,
разрушение опоры), не полная Chaos-симуляция каждого удара.

### B.4 Три варианта архитектуры боя (сравнение)

| Вариант | Суть | Плюсы | Минусы | Когда |
|---|---|---|---|---|
| **B-det: deterministic combat state + физические последствия** | State machine авторитетна; физика — последствия (импульс/разрушение/контакт дистанции) | Честные окна, дёшево, детерминировано, тестируемо offline | Не «полная физика боя» | **Рекомендуется первым** (модель проверена) |
| **B-rule: полностью rule-driven combat** | Все исходы из правил/таблиц (урон/окна/ресурсы), физика минимальна | Просто, дёшево | Меньше эмерджентности, не использует нашу физику | Только если det окажется дорог |
| **B-hybrid: гибрид** | Det state + Chaos-контакт для разрешения (импульс/масса/опора реально влияют) | Максимальная эмерджентность, наш канон | Дорого, сложнее окна/детерминизм, нужен fixed-step | Later, после B-det acceptance |

**Рекомендация:** B-det первым (один учебный противник, 3 намерения), физические
последствия через существующие импульсы/разрушение; B-hybrid — расширение после
принятия ресурсов/окон. Не строить большой combat framework (канон/задача).

### B.5 Оригинальный механизм активной защиты — 3 варианта
Все отличаются от точного поведения референсов (не posture/rally копия):

1. **«Перехват» (устойчивость)** — импульс в окне снимает «устойчивость» (оригинальный
   ресурс), BREAK = обезвреживание (не обязательно смерть, согласуется с бестиарием).
   Выгода: окно контратаки + бонусный исход. Цена ошибки: Void + уязвимость whiff.
   Неагрессивный выход: уклонение/отход всегда. **Проверен моделью (M-B2).**
2. **«Инициатива» (перехват темпа)** — успешное чтение передаёт инициативу: враг
   вынужден реагировать (окно, где игрок задаёт темп), ресурс «темп» накапливается
   от прочитанных действий и тратится на усиленные действия. Отличие: не снятие
   устойчивости, а управление очередью действий. Риск: сложнее читается.
3. **«Контратака-окно» (riposte)** — после успешной защиты открывается короткое окно
   гарантированного контр-исхода (не DPS-гонка), но без накопительного ресурса;
   ошибка = обычная уязвимость. Проще, ближе к классике, меньше оригинальности.

**Выбор для первого гейта: вариант 1 «Перехват»** — проверен offline, оригинален
(устойчивость/обезвреживание, не posture-смерть), согласуется с каноном (импульс-парирование
0.5с, 'создание ошибки', неагрессивный выход, экология обезвреживания). Варианты 2/3 —
альтернативы для OWNER, если «устойчивость» не нравится.

Почему выигрыш не только от DPS: BREAK требует ≥3 прочитанных перехвата (модель O10),
контратака в окно даёт бонус, спам без чтения → размен/урон. Почему нет бесконечного
абьюза: один контакт = одно разрешение (O3), whiff не снимает устойчивость (O2/O10),
устойчивость регенерирует вне стаггера, перехват стоит Void. Понятность при Kairos:
event-accurate окна (B5/O5), pair-clock min, true-zero заморозка — масштабирование не
меняет исход. Aether/Blink и рунический импульс подчиняются существующим правилам
(swept/unswept blink, cap 30 м/с, Void), **не фиктивной иммунности**.

### B.6 Минимальная original encounter laboratory
Один учебный механизм «Страж лабораторной трассы» (НЕ персонаж канона, не новый большой
framework): 2–3 читаемых намерения (выпад/размах/накат), возможность избежать контакта
(уклонение/отход/позиция), активная защита (перехват), воздействие среды (опора
разрушаема → отмена атаки; Gebo-колодец → импульс физически). Использовать фактическую
готовность: Health (IMPLEMENTED), Sword (ISLAND — нужен owner), EnemyComponent (primitive
— расширить до цикла), стамина (MISSING — новый компонент), input (MISSING bindings),
анимации (MISSING — debug-знаки первым гейтом). TickStagger получить production caller,
IsStaggered — читаемость AI.

### B.7 Offline-модель (выполнена)
`reference_models/combat_model.py`: детерминированная state machine, явные окна в
абстрактных тиках (1 тик=50 мс PROPOSED; окно 0.5с=10 тиков CANON), журнал, негативные
контроли. **10/10 оракулов PASS, 6/6 мутаций обнаружены, post-restore 0, воспроизводимо.**
Оракулы: O1 fairness (SIGN≥8, тип объявлен), O2 window (ранний/поздний input), O3 single
resolve (double input), O4 stale intent (отмена), O5 time scale (Kairos 0.5/1/2 идентичны,
true-zero frozen), O6 no double hit, O7 support loss, O8 non-aggressive exit, O9 resource
honesty (Void/резонанс/стамина), O10 no infinite abuse (BREAK≥3).
Метрики: идеальная игра → BREAK без урона (SC1); случайная → PLAYER_DOWN (SC10);
уклонение-only → выживание (SC8). **Найдено при отладке:** без event-accurate субшагов
грубый dt сдвигает контакт относительно ввода → Kairos меняет исход (нечестно); зафиксировано
как PROPOSED контракт интеграции (SPEC §1). Числа модели — предложения, не канон/не баланс референса.

### B.8 Что НЕ делать
- Не копировать posture/rally, кадры, оружие, атаки, персонажей, UI референсов.
- Не сводить бой к чистому Chaos (pawn кинематический; окна/детерминизм страдают).
- Не вводить фиктивную иммунность Aether/Blink; подчинять существующим правилам.
- Не строить большой combat framework; один учебный противник первым гейтом.
- Не заявлять FPS/latency без UE-замеров; не канонизировать числа модели.
- Не менять канонический TimeRate-контракт; reconcile Void-цену — OWNER (D3).
