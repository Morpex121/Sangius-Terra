# PLAYABLE-SLICES — три стадийных среза

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · source-only. **Runtime NOT RUN.** База `0d35d803`.
Оценки относительной сложности **S/M/L/XL** (без сроков в днях — нет source inventory для
оценки времени). Каждый срез: must-have / later / reject, зависимости, риск, условия принятия.
Первый срез ограничен ОДНИМ связным маленьким опытом. Внедрение — только ПОСЛЕ приёмки
соответствующего гейта; не вмешиваться в CENTRAL-INTEGRATION.

Сложность (рабочая шкала): S = малый адаптер/починка поверх существующего; M = новый
компонент/интеграция швов; L = новая подсистема + канон-решение; XL = большая система/
производительность/инфраструктура.

---

## Slice 1 — текущая TerraLab: «Разрушаемая опора и маршрут» (один связный опыт)

**Цель:** observable в real runtime (TerraLab/MaterialLab, WMS off) demonstrate, что
разрушение — инструмент изменения возможностей, а не эффект. Минимум новых систем.
**Сквозная ситуация:** X1 (опора→маршрут→тактика→свидетель), урезанная до D1+A3 (без боя/NPC).

**Must-have (всё на существующих production-механизмах + малый адаптер):**
- Одна оригинальная лабораторная структура (2 опоры/балка/плита, structure_model INITIAL) —
  размещается в TerraLab fixture, не новый уровень.
- Разрушение опоры существующим методом ([Fehu,Isa] термошок / Claw cut) → авторитетные
  осколки (SLICE/GC), масса/энергия в ledger, источник retired.
- **Affordance-реестр (малый адаптер, M-A3):** body_id → маршрут/захват; при retire/fracture
  инвалидация; grapple к разрушенной/выгруженной опоре → явный refuse (fail-closed).
- Два маршрута к площадке; после разрушения опоры один закрывается, второй остаётся.
- Независимый reset (побитовое восстановление структуры/реестра).
- Прибор/журнал (M-C1 минимальный): предпросмотр пакета + actual + запись гипотезы
  (поверх OnRuneCastObserved / PlayableLabDirector journal).

**Later (не в первом срезе):** бой/перехват (Slice 2), NPC-свидетельство (Slice 3),
граф опор D2, анимации, стамина, полноценный траверсал A-phys.

**Reject:** новый большой combat framework; navmesh; runtime terrain deformation;
WMS multibody; SPH stepping; EM full path; левитация Gebo; коп уровней/визуала референсов.

**Зависимости (принятые/существующие):** SLICE/GC production (IMPLEMENTED), OnRuneCastObserved
(IMPLEMENTED), grapple (IMPLEMENTED), zone persistence copper scope (AM-02), SimLoadGovernor
budget 350/FragmentCap 32. **Новое:** affordance-реестр (малый адаптер, не канон-решение).
**Сложность:** **S–M** (структура fixture S, affordance-реестр M, прибор S).
**Риск:** низкий (production-механизмы уже green; реестр поверх identity, не замена Chaos).
**Условия принятия (oracle):** UE-прогон за Codex после разрешения владельца:
- разрушение опоры меняет проходимость (маршрут закрывается), второй маршрут остаётся;
- grapple к разрушенной/выгруженной опоре → refuse + лог, нет провала/телепорта;
- масса/энергия сохранены (CastHeatLedger/SliceMaterialMemory green, mass closure 1e-6);
- reset побитово восстанавливает; контрольный прогон без воздействия = 0 изменений;
- 0 новых Error; WMS off, SPH off, ARS off сохранены; бюджет 350/32/200 соблюдён.
- Offline-оракулы structure_model S1/S2/S5/S7/S8 уже PASS (предзаявлены).
**Не self-accept:** приёмка владельца + UE evidence (run-id, точные имена тестов).

---

## Slice 2 — расширенная лаборатория: «Честный перехват + разрушаемая среда»

**Цель:** один traversal/combat эксперимент + одно взаимодействие с разрушаемой средой.
**Сквозные ситуации:** X1 (полная, с боем) + X3 (Kairos→окно→импульс→опора).

**Must-have:**
- **Учебный «Страж»** (один противник/механизм, не персонаж канона): цикл SIGN→DECISION→
  CONTACT→OUTCOME→RECOVER (M-B1), 3 читаемых намерения (выпад/размах/накат), debug-знаки
  (анимации later). Расширить EnemyComponent / использовать Creature FSM-образец.
- **Активная защита «Перехват»** (M-B2): импульс в окне 0.5с (CANON), устойчивость −34,
  BREAK≥3, окно контратаки; whiff = Void + уязвимость; уклонение/отход всегда.
  SwordComponent получить production owner; IsParrying читается при контакте;
  TickStagger production caller; IsStaggered читается AI.
- **Input bindings** ЛКМ/ПКМ/Shift-dodge (MISSING → добавить, Enhanced Input).
- **Стамина-компонент** (M-B4, MISSING → новый): меч/уклонение/спринт гейтятся, реген
  непрерывный, 'Пусто ≠ катастрофа'; перехват стаминой не гейтится.
- **Kairos-честность** (M-B5): event-accurate окна / fixed-step 1/60; pair-clock min,
  true-zero; тот же ввод при rate 0.5/1/2 → тот же исход.
- **Одно взаимодействие с разрушаемой средой:** потеря опоры отменяет DECISION (O7);
  импульс Raidho отбрасывает Стража на хрупкую опору → impact fracture → смена маршрута (X3).
- **Void-цена reconcile** (OWNER D3): таблица 0.01/0.02/0.05 vs flat VoidGainPerCast — выбрать
  авторитет ДО реализации перехвата.

**Later:** B-hybrid (Chaos-контакт разрешения), несколько противников, анимации montage,
полный A-phys траверсал, граф опор D2, NPC.
**Reject:** большой combat framework; копия posture/rally/кадров/оружия референсов;
фиктивная иммунность Aether; DPS-гонка как win condition; бессмертие.

**Зависимости:** Slice 1 принят (разрушение/маршрут); Health (IMPLEMENTED); Sword (ISLAND→owner);
EnemyComponent (primitive→цикл); Resonance/Void (IMPLEMENTED, reconcile D3); TimeRate контракт
(IMPLEMENTED); input (MISSING→add); стамина (MISSING→new). **Новое канон-решение:** Void-авторитет
(D3), числа стамины/устойчивости (заглушки, ретюн владельца).
**Сложность:** **M–L** (combat-цикл M, перехват+интеграция M, стамина M, input S, Kairos-окна M,
среда-взаимодействие M; суммарно L из-за интеграции швов).
**Риск:** средний (много MISSING-швов: input/stamina/sword-owner/stagger-lifecycle; не строить
большой framework; event-accurate окна — новая логика).
**Условия принятия:** UE-прогон за Codex:
- combat_model O1–O10 отражены в UE-тестах (fairness/window/single/stale/time/double-hit/
  support/exit/resources/abuse);
- перехват в окне снимает устойчивость, BREAK≥3, whiff-цена; уклонение/отход выживают при 0 ресурсов;
- Kairos: тот же ввод при rate 0.5/1/2 → идентичный исход; true-zero заморозка;
- потеря опоры отменяет атаку; импульс разрушает опору по closing speed (не recipe);
- стамина гейтит меч/уклонение/спринт, реген непрерывный, Void-цена по принятому авторитету;
- 0 новых Error; бюджеты соблюдены; WMS/SPH/ARS off.
- Offline combat_model 10/10 + 6/6 мутаций уже PASS.
**Не self-accept:** приёмка владельца + UE evidence; Void/числа — OWNER.

---

## Slice 3 — следующий оригинальный RPG vertical slice: «NPC/память/системные последствия»

**Цель:** NPC/память/системные последствия (канон §11, этап 3 деревня). **Только при
выполненных предпосылках** (Slice 1/2 приняты, OWNER-решения D6/D7, perception/persistence).
**Сквозные ситуации:** X5 (намерение NPC→каст→летопись→убеждение) + X6 (журнал/память/факт) +
X2 (каскад→слух).

**Must-have (предпосылки приняты):**
- **ChronicleSubsystem / EventLedger** (M-E1): append-only hash chain, подписка на
  OnRuneCastObserved + zone cut + ecology death + social tell; event_id/t/place/facts/provenance;
  только сим пишет; forgetting player-action-only.
- **Субъективная память NPC** (M-E2): Observation (частичная по доступности) → Belief
  (confidence/source/contradiction/chain) → Retrieval (ограничен знаниями NPC, top 3-5,
  recency 0.995 + importance таблица + relevance теги) → слухи (×0.6/хоп) → противоречие.
- **Валидируемый интерфейс намерений** (M-E3): whitelist, FNPCCastRequest executor,
  запрещённые намерения reject, детерминированный fallback (AuthoredInteractions lines).
- **Perception** (MISSING AI1 → построить): видимость/слышимость/дистанция/зона, не
  omniscient lookup; образец Creature explicit Target + radius-scan, но реальный perception.
- **NPC persistence schema** (MISSING → новый канон D6): летопись + beliefs отдельно,
  restore детерминирован (N3), SchemaVersion, WMS contract отдельно (copper scoped).
- **Два системных сценария** (NPC-MEMORY-RD §7): S1 «раскол слитка» / S2 «обрушение опоры» —
  разные NPC осмысляют ОДНО событие по-разному, игрок проверяет факты. На существующих
  ролях (Цех/торговцы/стражники), новые NPC/сюжет — OWNER.
- **Журнал игрока ↔ летопись ↔ память NPC** (X6): расхождение предсказуемо, проверка факта.

**Later:** **локальная LLM inference** (M-E4, OWNER D7, отдельный гейт: модель/VRAM-бюджет/
очередь/замеры на RTX 3060; до того — детерминированный mock/fallback, NPC работает без LLM);
reflection background jobs; embeddings relevance; деревня 10-15 NPC/фракции/репутация (этап 3);
торговля/экономика последствия.
**Reject:** LLM как авторитет физики; всеведение/RAG из глобальной базы; произвольный код/
изменение save/permissions; штамповка новых NPC/сюжета канона без владельца; обещание
tokens/s без замера; загрузка моделей в этом RD.

**Зависимости (предпосылки):** Slice 1/2 приняты; OWNER D6 (NPC authority/летопись/persistence),
D7 (LLM inference отдельная задача); perception (MISSING→build); FNPCCastRequest (contract exists);
OnRuneCastObserved/clock (IMPLEMENTED); Creature FSM/ecology (образец). **Новый канон:** NPC
authority, летопись, subjective memory, persistence schema, perception — OWNER_RATIFICATION.
**Сложность:** **L–XL** (chronicle M, belief/retrieval L, perception M, validator M, persistence L,
сценарии M; LLM inference XL — отдельный гейт, later).
**Риск:** высокий (много MISSING; новый канон; LLM cost/latency/VRAM на 6GB; не обещать
работающую LLM при отсутствии кода; mock сначала).
**Условия принятия:** UE-прогон за Codex (после OWNER D6/D7):
- npc_memory_model N1–N10 отражены в UE (no omniscience/ledger integrity/restore/no fabrication/
  whitelist/order/bounded/contradiction/fallback/rumor);
- два NPC по-разному осмысляют одно событие; игрок сверяет с летописью; слух ≠ факт;
- NPC действует через whitelist (FNPCCastRequest), запрещённое reject, fallback без LLM;
- restore из ledger побитово идентичен; память ограничена; forgetting player-action-only;
- LLM (если D7 принят): bounded inference, замеры VRAM/latency на RTX 3060, деградация не
  останавливает симуляцию; **до D7 — детерминированный mock, не real LLM**;
- 0 новых Error; WMS copper scope отдельно; не всеведение.
- Offline npc_memory_model 10/10 + 6/6 мутаций уже PASS.
**Не self-accept:** приёмка владельца + UE evidence; новый канон NPC/LLM — OWNER.

---

## Последовательность и gating
Slice 1 (S–M) → приёмка → Slice 2 (M–L) → приёмка + OWNER D3 → Slice 3 (L–XL) → OWNER D6/D7.
Не перепрыгивать: Slice 3 только при выполненных предпосылках. Каждый срез — один связный
маленький опыт, не «все системы сразу». Внедрение ПОСЛЕ приёмки гейта; центральная интеграция
не нарушается; runtime-шаги за Codex с lease, не в этом RD.

## Какие механики НЕ следует переносить (конфликт с физикой/лором/железом/scope)
- **Левитация Gebo / телепорт вместо физического действия** — конфликт с каноном (Gebo down-only,
  FB-10; LOG-09 авторство импульсами). Blink — отдельная дискретная space-механика по правилам.
- **Полная Chaos-боёвка каждого удара** — pawn кинематический, окна/детерминизм страдают,
  дорого на 6GB; гибрид later, det-state первым.
- **Копия posture/rally/кадров/оружия/персонажей/UI референсов** — не наш мир, не канон.
- **Меню 85k рецептов / система элементов Magicka** — конфликт с композицией операторов и
  порядко-значимостью; предпросмотр поля, не рецепты.
- **Тепловой двигатель / термостат Balance** — не доказано (RD-2), конфликт с физикой.
- **Runtime terrain deformation / navmesh / сценовая разрушаемость D3** — MISSING/XL, не для
  первых срезов; конфликт с бюджетом/железом без замеров.
- **LLM-в-цикле-каждого-агента / всеведение / облачная LLM** — конфликт с 6GB VRAM, cost/latency
  (E11 §7), каноном Event Bus; bounded local inference отдельным гейтом, mock сначала.
- **Бесконечный scope (climbing/wall-run/полный parkour/большой combat framework)** — не нужен
  для связного опыта, растит scope бесконечно; ограничить первым срезом.
- **WMS multibody / SPH stepping / EM full path / Stellar** — BLOCKED/OFF, не расширять без гейта.
