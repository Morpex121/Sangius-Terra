# CODEX-HANDOFF — будущие компактные гейты (RD-3)

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · **это предложения, НЕ запуск.** Runtime NOT RUN в RD-3.
Внедрение — только ПОСЛЕ приёмки владельцем соответствующего среза/решения. **Не вмешиваться
в CENTRAL-INTEGRATION-CONTINUATION-AND-TERRALAB-EXPERIMENTS** (центральная ветка активна,
блокер WMS.Runtime2.MovingClose, production OFF). Каждый гейт: одна сессия — один гейт
(AGENTS §1.5), evidence (run-id + точные имена тестов), ANTI-LOOP 2, snapshot до/после,
safe_replace >10КБ, unity-имена квалифицировать. Lease на runtime — отдельное разрешение.
Статусы подсистем не повышать: SPH stepping OFF, SAR observe-only, ARS default OFF, WMS
experimental OFF (copper TT5 scoped), EM/Stellar island — сохранены.

Приоритеты: G1 (Slice 1) → G2/G3 (Slice 2) → G4 (Slice 3 mock) → G5 (LLM, BLOCKED до OWNER D7).

---

## RD3-G1 — Разрушаемая опора + affordance-реестр + прибор (Slice 1)
**Приоритет 1. Сложность S–M. Зависимости: существующие production-механизмы. OWNER: не требуется (адаптер).**
- **Scope:** одна лабораторная структура (2 опоры/балка/плита/2 парапета) в TerraLab fixture;
  разрушение опоры существующим методом; малый affordance-реестр (body_id→маршрут/захват) с
  fail-closed инвалидацией; минимальный прибор/журнал поверх OnRuneCastObserved. НЕ новый уровень,
  НЕ бой, НЕ NPC, НЕ граф опор D2.
- **File map (читать/расширять, не ломать):** `Runes/SliceRouter.cpp:399/60`, `Materials/FractureGC.cpp:1075`,
  `Levels/MaterialLabSliceBody.cpp:634`, `Levels/SliceContinuation.cpp:73`, `Runes/RuneParkour.cpp:26`,
  `Characters/PlayerCharacter.cpp:492`, `Runes/RunePhysicsComponent.h:26-38` (OnRuneCastObserved),
  `Playable/PlayableLabDirector.h:54` (journal). **Новое:** affordance-реестр (малый компонент/
  subsystem), fixture структуры, прибор-адаптер. Имена с префиксом файла (unity, AGENTS §3).
- **Контракт:** retire/fracture тела → инвалидация affordance в тот же тик; grapple к разрушенной/
  выгруженной (Far) опоре → refuse + лог; масса/энергия сохранены (kerf/dust ledger); reset побитово;
  WMS off, SPH off, ARS off; бюджет 350/FragmentCap 32/room 200.
- **Expected outputs:** UE-тесты green + evidence log + отчёт; структура разрушается, маршрут
  меняется, второй остаётся; прибор показывает predicted/actual.
- **Tests (предлагаемые имена, точные за Codex):** `Game.Levels.RD3SupportRouteInvalidation`,
  `Game.Levels.RD3GrappleRefuseBrokenSupport`, `Game.Levels.RD3SupportResetIdentity`,
  `Game.Levels.RD3NoImpactControl`; регрессия `Game.Runes.CastHeatLedger`, `Game.Levels.SliceMaterialMemory`,
  `Game.Runes.RestingBodyNoImpact`.
- **Negative controls:** контрольный прогон без воздействия = 0 изменений; визуальный осколок без
  тела не меняет маршрут; resting contact не fracture; выгруженная опора → refuse не провал.
- **Lease:** runtime-прогон за Codex с lease после разрешения владельца; RD-3 lease не занимал.
- **No-go:** не менять канон-бюджеты/Source ядра; не включать WMS/SPH/ARS; не строить D2 граф;
  не трогать центральную ветку; не self-accept.
- **PASS:** все тесты green, 0 новых Error, масса/маршрут/reset oracle, бюджеты, off-статусы.
  **FAIL:** новый Error/провал/телепорт/потеря массы/маршрут не меняется. **BLOCKED:** lease недоступен/
  центральная интеграция конфликтует → остановиться, записать.

---

## RD3-G2 — Combat-цикл + «Перехват» + input + stagger lifecycle (Slice 2a)
**Приоритет 2. Сложность M. Зависимости: G1 принят; OWNER D3 (Void-авторитет) ДО реализации.**
- **Scope:** учебный «Страж» (один механизм, 3 намерения) с циклом SIGN→DECISION→CONTACT→OUTCOME→
  RECOVER; активная защита «Перехват» (импульс, окно 0.5с CANON, устойчивость, BREAK≥3, контратака,
  whiff-цена); input bindings ЛКМ/ПКМ/Shift-dodge; SwordComponent production owner + IsParrying
  читается при контакте; TickStagger production caller + IsStaggered читается AI. Debug-знаки
  (анимации later). НЕ большой framework, НЕ несколько противников.
- **File map:** `Combat/EnemyComponent.cpp:10-25` (расширить до цикла), `Combat/SwordComponent.cpp:7-25`
  (owner+интеграция), `Runes/HealthComponent.cpp:23-29` (stagger lifecycle), `Characters/PlayerCharacter.cpp:236-283`
  (input), `Runes/ResonanceComponent.cpp:161-183` (Void), `World/WorldRulesData.h:24-26` (void prices),
  `Creature/ScorpionBehaviorComponent.h:41` (FSM-образец). **Новое:** combat-state компонент,
  stability-ресурс, input actions. Префиксы имён (unity).
- **Контракт:** SIGN≥400мс (PROPOSED), тип объявлен до DECISION; один контакт=одно разрешение;
  перехват в окне [contact−0.5с, contact−1тик] снимает устойчивость, BREAK≥3; whiff=Void+уязвимость;
  уклонение/отход всегда (0 ресурсов); Void-цена по ПРИНЯТОМУ авторитету (D3); резонанс non-depleting.
- **Expected outputs:** UE-тесты fairness/window/single/stale/double-hit/resources/abuse green;
  идеальный перехват → BREAK без урона; спам → размен; уклонение-only → выживание.
- **Tests:** `Game.Combat.RD3TelegraphFairness`, `Game.Combat.RD3ParryWindow`, `Game.Combat.RD3SingleResolve`,
  `Game.Combat.RD3StaleIntent`, `Game.Combat.RD3NoDoubleHit`, `Game.Combat.RD3ResourceHonesty`,
  `Game.Combat.RD3BreakNoAbuse`, `Game.Combat.RD3NonAggressiveExit`.
- **Negative controls:** ранний/поздний input вне окна → промах; double input → одно разрешение;
  перехват отменённого намерения → без награды; whiff не снимает устойчивость; спам не даёт BREAK быстрее.
- **Lease:** runtime за Codex после G1 + OWNER D3.
- **No-go:** не копировать posture/rally/кадры референсов; не менять non-depleting резонанс;
  не вводить фиктивную иммунность; не строить большой framework; Void-авторитет не выбирать самовольно.
- **PASS:** оракулы green, BREAK≥3, whiff-цена, выход при 0, Void по D3. **FAIL:** окно нечестно/
  double hit/абьюз/ресурсы врут. **BLOCKED:** OWNER D3 не принят / G1 не принят → стоп.

---

## RD3-G3 — Стамина + Kairos-честность + среда-взаимодействие (Slice 2b)
**Приоритет 3. Сложность M. Зависимости: G2 принят; OWNER числа стамины (заглушки→ретюн).**
- **Scope:** UStaminaComponent (меч/уклонение/спринт гейт, реген непрерывный, f(Gravity,TimeRate,Void),
  'Пусто≠катастрофа'); event-accurate combat-окна под TimeRate (pair-clock min, true-zero, fixed-step
  1/60); одно взаимодействие с разрушаемой средой (потеря опоры отменяет DECISION; импульс Raidho →
  impact fracture опоры по closing speed → смена маршрута). НЕ B-hybrid полный Chaos-бой.
- **File map:** `Characters/PlayerCharacter.cpp:416/435` (sprint), `Runes/RunePhysicsTypes.h:50/57-74`
  (fixed-step/TimeRate/pair-clock), `Runes/RunePhysicsComponent.cpp:359-366/382/1044-1199` (ApplyTime/
  ApplyKinetics/impact), `Materials/ThermalPropagationSubsystem.cpp:529` (pair-clock образец),
  `World/WorldRulesData.h` (константы). **Новое:** stamina-компонент, event-accurate окна, combat→fracture wiring.
- **Контракт:** стамина≥0, реген непрерывный, перехват стаминой не гейтится; тот же ввод при rate
  0.5/1/2 → идентичный исход, true-zero frozen; потеря опоры отменяет атаку; импульс fracture по
  closing speed (resting contact ≠ impact), cascade budget 8/33ms.
- **Expected outputs:** UE-тесты stamina/time-scale/support-loss/impulse-fracture green; Kairos не
  меняет исход; опора разрушается импульсом, маршрут меняется.
- **Tests:** `Game.Combat.RD3StaminaGate`, `Game.Combat.RD3StaminaRegenContinuous`,
  `Game.Combat.RD3KairosEventAccurate`, `Game.Combat.RD3TimeZeroFreeze`, `Game.Combat.RD3SupportLossCancel`,
  `Game.Runes.RD3ImpulseFractureClosingSpeed`; регрессия `Game.Runes.ImpactKimpIndependent`.
- **Negative controls:** спринт при 0 → отказ/медленно; грубый dt без субшагов → сдвиг окна (обнаружить);
  true-zero → нет продвижения; resting contact не fracture; импульс без closing speed не fracture.
- **Lease:** runtime за Codex после G2.
- **No-go:** не менять канон TimeRate-контракт; не сводить бой к чистому Chaos; не канонизировать
  числа стамины без ретюна; не расширять WMS/SPH.
- **PASS:** stamina/time/support/impulse оракулы green. **FAIL:** Kairos меняет исход/стамина врёт/
  опора не отменяет атаку. **BLOCKED:** G2 не принят / OWNER числа не приняты → стоп.

---

## RD3-G4 — NPC летопись + память + валидатор + perception (Slice 3 mock, без LLM)
**Приоритет 4. Сложность L. Зависимости: G1–G3 приняты; OWNER D6 (NPC authority/летопись/persistence).**
- **Scope:** ChronicleSubsystem (append-only hash chain ledger, подписка OnRuneCastObserved/zone cut/
  ecology death/social tell); Observation→Belief→Retrieval (ограничен знаниями NPC, top 3-5, recency
  0.995+importance таблица+relevance теги); слухи (×0.6/хоп)/противоречие; IntentValidator whitelist +
  FNPCCastRequest executor + детерминированный fallback; perception (видимость/слышимость/дистанция,
  не omniscient); NPC persistence schema (restore детерминирован). **Детерминированный mock, БЕЗ LLM
  inference.** Два сценария (S1 слиток/S2 опора) на существующих ролях. НЕ новые NPC/сюжет канона.
- **File map:** `Runes/RunePhysicsComponent.h:26-38/.cpp:261` (observation wire), `Casting/NPCCastRequest.h:15`
  (executor), `World/GameTimeSubsystem.h:39-56` (clock), `World/ZoneSaveGame.h:29-97` (records/container),
  `NPC/BasicNPC.h/.cpp` (extend), `Narrative/AuthoredInteractions.cpp:7-13` (fallback),
  `Creature/CreatureBehaviorComponent.h:19-48` (FSM/Target образец), `Creature/EcologicalEffectSubsystem.h:19`
  (death event). **Новое:** Chronicle/Belief/Retrieval/Validator/Perception/persistence. Префиксы (unity).
- **Контракт:** ledger только сим пишет, неизменяем, hash chain, event_id spoof reject; NPC не всеведущ
  (retrieval только свои знания); убеждение confidence/source/contradiction; слух деградирует; память
  cap 64; restore побитово; whitelist reject forbidden; fallback детерминирован; forgetting player-action-only.
- **Expected outputs:** UE-тесты N1–N10 green; два NPC по-разному осмысляют одно событие; игрок сверяет
  с летописью; NPC действует через whitelist; restore идентичен; без LLM работает.
- **Tests:** `Game.NPC.RD3NoOmniscience`, `Game.NPC.RD3LedgerIntegrity`, `Game.NPC.RD3RestoreIdentity`,
  `Game.NPC.RD3NoFabrication`, `Game.NPC.RD3IntentWhitelist`, `Game.NPC.RD3OrderPreserved`,
  `Game.NPC.RD3BoundedMemory`, `Game.NPC.RD3Contradiction`, `Game.NPC.RD3FallbackDeterministic`,
  `Game.NPC.RD3RumorDegradation`.
- **Negative controls:** утечка скрытого знания; подмена event_id; неправильное воспоминание после restore;
  выдуманное authoritative событие; запрещённое намерение; потеря порядка; неограниченный рост памяти.
- **Lease:** runtime за Codex после G1–G3 + OWNER D6.
- **No-go:** не запускать LLM/inference/сеть/GPU (G5 отдельно); не давать LLM права/запись фактов;
  не штамповать NPC/сюжет; не всеведение; WMS contract отдельно (copper scoped); не self-accept канон.
- **PASS:** N1–N10 green, сценарии, restore, whitelist, mock без LLM. **FAIL:** всеведение/подмена/
  fabrication/рост памяти/restore расходится. **BLOCKED:** OWNER D6 не принят / предпосылки не приняты → стоп.

---

## RD3-G5 — Bounded local LLM inference (Slice 3 later, ОТДЕЛЬНАЯ задача)
**Приоритет 5. Сложность XL. Статус: BLOCKED до OWNER D7 + замеров. НЕ запускать в RD-3.**
- **Scope:** компактная локальная модель (квантованная, малая — выбор OWNER), VRAM-бюджет рядом с UE
  (≤~1-1.5GB PROPOSED, замерить), очередь/частота Event Bus (не каждый кадр), контекст 1500-3500 токенов
  (CANON), background reflection, timeout→fallback, деградация при перегрузке (не стоп симуляции).
  LLM предлагает намерение/реплику → G4 validator применяет. **Замеры VRAM/tokens/s/latency/p95 кадра
  на RTX 3060 Laptop 6GB.**
- **File map:** `World/SimLoadGovernor.h` (governor-образец), G4 IntentValidator/Retrieval,
  `World/GameTimeSubsystem.h` (event-driven). **Новое:** inference governor, очередь, model binding
  (отдельный плагин/модуль, не editor tooling).
- **Контракт:** LLM не авторитет; bounded context/queue/rate; fallback детерминирован; деградация не
  останавливает мир; VRAM делится с UE; не облако; не произвольный код.
- **Expected outputs:** замеры на целевом железе (VRAM UE+LLM, tokens/s, latency, p95); inference
  governor ladder; NPC реплики через LLM с fallback; деградация observable.
- **Tests:** `Game.NPC.RD5InferenceFallback`, `Game.NPC.RD5QueueBounded`, `Game.NPC.RD5ContextLimit`,
  `Game.NPC.RD5DegradationNoSimStop`, `Game.NPC.RD5VramBudget` (замер, не assert FPS без данных).
- **Negative controls:** timeout→fallback не зависание; неограниченная очередь→degrade; LLM не меняет
  авторитетное состояние; VRAM overflow→degrade не краш UE.
- **Lease:** отдельное разрешение + GPU/VRAM замеры; **RD-3 НЕ загружает модели/НЕ запускает inference.**
- **No-go:** не обещать FPS/tokens/s без замера; не предполагать VRAM; не облачная LLM; не LLM-авторитет;
  не запускать до OWNER D7 + G4 принят.
- **PASS:** замеры на RTX3060, bounded inference, fallback, деградация, VRAM-бюджет. **FAIL:** overflow/
  зависание/LLM меняет авторитет/неограниченная очередь. **BLOCKED:** OWNER D7 не принят / G4 не принят /
  lease/GPU недоступен → стоп (текущий статус).

---

## Общие условия для всех гейтов
- Одна сессия — один гейт; evidence (run-id, точные имена тестов, путь лога/отчёта, строка-доказательство);
  ANTI-LOOP 2; snapshot до сборки/после правок; safe_replace >10КБ; unity-имена квалифицировать.
- Не менять существующие Source/Content/Config/canonical docs/build files/test gates вне scope гейта.
- Не повышать статусы подсистем (SPH/SAR/ARS/WMS/EM/Stellar OFF/island сохранены).
- Не вмешиваться в центральную интеграцию; не дублировать MULTIBODY PREFLIGHT; без merge/push.
- Runtime-прогоны за Codex с lease ПОСЛЕ приёмки владельца; RD-3 — source-only/offline, NOT RUN.
- Приёмка — только владелец; агент не self-accept. Known-red baseline: pass = 0 НОВЫХ красных.
