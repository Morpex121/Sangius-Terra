# NPC-MEMORY-RD — Research E: живой мир, локальная LLM, RAG, летопись, память NPC

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · source-only + offline mock. **Runtime NOT RUN. Inference NOT RUN.**
База `0d35d803`. Это собственная концепция владельца (не референс-игра). Научный ориентир:
Generative Agents (Park et al. 2023, E11, первичный). Модель: `reference_models/npc_memory_model.py`
(HYPOTHETICAL_REFERENCE_MODEL_NOT_UE, LLM = детерминированный mock, НЕ настоящая модель).

---

## 0. Что есть в коде сегодня (аудит)
- **NPC = 64-line STUB**: `BasicNPC.h/.cpp` — cube + «Hello there.» widget, Interact test-only
  (`Levels/NPCStubTest.cpp:33`); PlayRoom/Polygon GameMode **уничтожают** leftover NPC cubes.
  Нет perception/memory/knowledge/belief/event subscription/AI controller/tick.
- **Narrative = ISLAND**: `AuthoredInteractions.cpp:7-13` — 3 hardcoded lines + fallback,
  **0 callers**. Нет chronicle/event bus/dialogue trees.
- **Когниция/летопись/Event Bus: MISSING.** Все «ledger» в коде — physics mass ledgers
  (FSliceCutLedger/RuneAggregateLedger/RuneFieldLedgerSI), не event chronicle. Комментарий
  `RunePhysicsComponent.h:25` «progression/journal/chronicle consumers subscribe later» — шов.
- **LLM/RAG/inference/ONNX/embedding: MISSING** (0 gameplay hits). Monolith MCP/Autonomix —
  **editor tooling, NOT gameplay AI**; UnrealGenAISupport пуст.
- **Швы, на которых можно строить (IMPLEMENTED):**
  - `FRuneCastObservation` + `OnRuneCastObserved` broadcast после ApplyCast commit
    (`RunePhysicsComponent.h:26-38,72`, `.cpp:261`), 1 VFX subscriber — **лучший хук для
    NPC-свидетельства/летописи**.
  - `FNPCCastRequest` (`Casting/NPCCastRequest.h:15`, «Authored паттерн — одна основная руна,
    **без LLM**») — готовый validated-intent executor для каста.
  - `UGameTimeSubsystem` double `GameTimeSeconds` + `OnDayChanged` (`World/GameTimeSubsystem.h:39-56`),
    1s timer не per-frame, LOG-45 1:1 — **источник timestamp для летописи**.
  - `MagicInjectionJBySource` (energy-only, no event semantics), `FZoneChangeRecord`
    (TargetId/Destroyed/Created/Transformed/MaterialId/Position/VoxelCell, **no timestamp/causer**),
    `PlayableLabDirector.AppendJournal` (human-readable strings, save slot).
  - Creature enum-FSM + explicit Target («no omniscient player lookup», `CreatureBehaviorComponent.h:29`),
    radius-scan «perception» (не AIPerception), ecology death effects (`EcologicalEffectSubsystem`).
  - `FBodyStateContainer` SchemaVersion=1 (`ZoneSaveGame.h:69-97,178`) — расширяемый per-body
    контейнер; zone forgetting player-action-only (канон).
- **NPC beliefs/chronicle persistence: NOWHERE** (ни в одном save class). Memory echo
  (Mannaz) не сериализуется, replay UNSUPPORTED.

---

## 1. Оригинальная архитектура (слои строго разделены)

NPC **не всеведущий интерфейс к общей базе**._authoritative физика/социум отдельно от
субъективной интерпретации; LLM — один потребитель, не авторитет.

```
[Симуляция: физика/касты/экология/социум]
        │ (авторитетные события)
        ▼
(1) EventLedger / Летопись  ── append-only, hash chain, seq, event_id, t(GameTimeSeconds),
        │                      place, facts(без оценок), provenance(causer), kind(physical|social)
        │                      пишет ТОЛЬКО симуляция; записи неизменяемы; forgetting player-action-only
        ▼
(2) Observation (наблюдение NPC) ── доступность(видимость/слышимость/дистанция/зона) →
        │                           ЧАСТИЧНЫЙ факт-набор; NPC не получает недоступное
        ▼
(3) Belief (субъективное убеждение) ── {claim, confidence∈[0,1], source(observed|heard|inferred),
        │                              evidence_refs(event_id/obs), chain(слух), contradicted_by,
        │                              updated_at}; ошибка/противоречие/обновление допустимы
        ▼
(4) Retrieval / RAG ── ограничено знаниями NPC (его observations+beliefs+полученные слухи),
        │              НЕ глобальный ledger; recency×importance×relevance (E11), top 3-5 (канон)
        ▼
(5) Intent proposal ── LLM-mock предлагает намерение/реплику (один потребитель)
        ▼
(6) IntentValidator ── whitelist; симуляция валидирует возможности и применяет авторитетно
        │              (FNPCCastRequest для каста, movement для move); отказ/timeout → fallback
        ▼
(7) Behavior / Speech ── ограниченный набор действий через валидируемый игровой интерфейс;
                       реплика может ошибаться, летопись — нет
```

**Разделение сущностей:**
- **Авторитетное событие** (1): ID/время/место/факты/provenance. Не лжёт. Только сим пишет.
- **Наблюдение** (2): частичное, по доступности. Два свидетеля одного события получают РАЗНОЕ.
- **Убеждение** (3): субъективное, confidence/source/противоречие. Может ошибаться.
- **Долговременная память/летопись**: лог событий (1) ОТДЕЛЬНО от личной интерпретации (3).
- **Поведение** (6/7): ограниченный whitelist через валидируемый интерфейс.
- **Речевая генерация** (5): LLM как потребитель, не авторитет физики.

**Mannaz / Memory channel — ОТДЕЛЬНО:** `ApplyMemory` записывает `EchoTemperatureK`/
`MemoryEchoLevel` (`RunePhysicsComponent.cpp:368-372`) — **физическая память тела**
(термометр памяти EXP-19, record-only, replay UNSUPPORTED, не сериализуется). Это НЕ
субъективная память NPC и НЕ достоверная история мира. Три разные вещи:
(а) летопись мира (авторитет), (б) субъективная память NPC (убеждения), (в) резонанс/память
рун Mannaz (физическое эхо тела). Не смешивать.

---

## 2. Retrieval / RAG (по E11, адаптировано без LLM-оценки)
OBSERVED (E11 §4.1): memory stream + retrieval (recency/importance/relevance, α=1, min-max),
recency = 0.995^age (с последнего ИЗВЛЕЧЕНИЯ), importance = LLM-оценка 1-10 при создании,
relevance = cosine embeddings; reflection при сумме importance>150 (~2-3/день), цитирует
записи; plans в stream. Ablation: reflection/planning критичны для believability.
**Ограничение E11 §7:** 25 агентов×2 дня = тысячи $ и несколько дней → cost/latency проблема.

**Наша адаптация (детерминированная, без LLM в цикле retrieval):**
- recency = 0.995^(seq_age) (E11-anchored).
- importance = **детерминированная таблица по типу события** (fracture 8, tell 3, theft_claim 6,
  routine 1 — PROPOSED), НЕ LLM-оценка (дёшево, детерминировано).
- relevance = пересечение тегов claim/query (без embeddings на первом гейте; embeddings — later).
- score = recency+importance+relevance (α=1, E11); top 3-5 (CANON §11 «3-5 воспоминаний»).
- **RAG ограничен знаниями NPC**: retrieval только из его beliefs (производных от его
  observations + полученных слухов), НЕ из глобального ledger и НЕ из чужих beliefs.
- Reflection (синтез выводов) — background job вне кадра, детерминированный или LLM-assisted
  (later); цитирует evidence_refs (provenance). На первом гейте — без reflection (ablation
  E11 показывает деградацию, но это acceptable для mock; отметить как later).

---

## 3. Deterministic sim vs LLM-assisted intents (правило)
**LLM предлагает намерение/реплику; обычная симуляция валидирует возможности и применяет
авторитетные действия.** (E11 LLM-в-цикле дорог; наш канон — Event Bus, не каждый кадр.)
- Whitelist: {say, move_to, observe, trade, work, recall, cast_request(FNPCCastRequest)}.
- **Запрещено:** произвольное исполнение кода; прямое изменение world/save файлов; изменение
  собственных permissions; запись выдуманных событий как фактов (ledger_append/delete/write_fact).
- NPC может ошибаться (убеждение/реплика), но **внутренний event ledger не должен лгать**.
- Отказ/таймаут модели → **понятный детерминированный fallback** (реплика из убеждений /
  AuthoredInteractions fallback lines, сейчас ISLAND — использовать).
-_GOAP/utility AI/deterministic FSM — авторитет поведения; LLM-assisted intents — только
  предложение, валидируемое. Creature enum-FSM — образец авторитетного поведения.

---

## 4. Bounded local inference на 6 GB VRAM (расчёты офлайн, НЕ запуск)
Целевое железо: RTX 3060 Laptop **6 GB VRAM**, i5 10gen, RAM 32 GB. UE уже занимает VRAM
(рендер/текстуры/Nanite). LLM должен сосуществовать, не вытеснять UE.
**Не загружать модели, не запускать inference/сеть/GPU без отдельной задачи.** Расчёты/сценарии офлайн.
**Не обещать конкретные FPS/tokens/s без измерения.**

План (PROPOSED, требует замера в отдельном гейте):
- **Модель:** компактная локальная (квантованная, малая, напр. 1-3B class Q4 — PROPOSED,
  не утверждено), CPU/offload или VRAM-budget **≤~1-1.5 GB** рядом с UE (замерить фактический
  VRAM UE на целевой машине; не предполагать). Альтернатива: CPU-only inference (медленнее,
  не занимает VRAM) для background reflection.
- **Разделение ресурсов с UE:** inference governor по образцу SimLoadGovernor (FrameBudgetMs
  33.3 ladder); при перегрузке кадра — деградация inference (меньше реплик), НЕ стоп симуляции.
- **Очередь/частота:** Event Bus (канон §11), не каждый кадр; намерение по событию/диалогу;
  rate limit + queue depth cap; background jobs (reflection) вне кадра.
- **Контекст:** ≤3-5 воспоминаний × ~500 токенов ≈ **1500-3500 токенов** (CANON §11); ограниченный
  контекст, не вся летопись.
- **Delay/деградация:** timeout ms (PROPOSED) → детерминированный fallback (E3 N9); при
  перегрузке — очередь сокращается, NPC говорят реже/шаблоннее, мир продолжает симулироваться.
- **Замеры (later, отдельный гейт, lease):** VRAM UE+LLM, tokens/s, latency намерения, p95
  кадра при inference. Сейчас — никаких чисел производительности.

---

## 5. Конфликт dialogue history / слухи / runtime state / сохранение
- **Dialogue history** — часть.beliefs NPC (субъективно), не авторитет; может расходиться с ledger.
- **Слухи** — social events в ledger (авторитет «кто кому что сказал»), но содержание убеждения
  субъективно (confidence×0.6/хоп, distortion допустим, chain intact).
- **Runtime state** — авторитет физики; убеждение обновляется при противоречии (пометка,
  confidence×0.5 для heard, старый claim не удалён — N8).
- **Сохранение:** летопись (1) + beliefs (3) персистентны отдельно; restore из ledger +
  observation rules детерминирован → побитовая идентичность (N3). **WMS contract отдельно**
  (copper TT5 scoped, не для NPC); NPC/chronicle save schema — MISSING, новый канон (OWNER D6).
  Forgetting только от действий игрока (канон), не по таймеру.
- **Подмена event_id / выдуманное событие / запрещённое намерение / потеря порядка /
  неограниченный рост памяти** — негативные контроли модели (N2/N4/N5/N6/N7), все обнаружены.

---

## 6. Минимальный mock-прототип (выполнен, offline)
`npc_memory_model.py`: **3 NPC** (A — зритель в lab, B — слуховой в yard, C — far),
**два свидетеля одного события** с разной доступной информацией (A visual: actor/action/
object/method; B auditory: только sound+place), **C слышит слух позднее** (B→C distortion
«stolen», затем A→C accurate «fractured» → противоречие+корректировка). Восстановление из
reference event ledger (hash chain), противоречие и обновление убеждений, действия без LLM
fallback. **Это модель поведения, НЕ runtime WMS и НЕ real AI benchmark.**
**10/10 оракулов PASS, 6/6 мутаций обнаружены, post-restore 0, воспроизводимо.**
Оракулы: N1 no omniscience, N2 ledger integrity, N3 restore identity, N4 no fabrication,
N5 intent whitelist, N6 order, N7 bounded memory (cap 64), N8 contradiction, N9 fallback
deterministic, N10 rumor degradation. Belief counts A1/B1/C2, ledger 3 entries, chain valid.

---

## 7. Два системных сценария (ОДНО событие — разные осмысления)
Связь с нашей историей: Империя Жизни (потребительство/Аэрида) / Империя Смерти (тоталитаризм/
Гласис), производство и труд, заинтересованность агентов, неравномерный доступ к сведениям,
слухи, локальная экономика, последствия экспериментов. **НЕ штамповать новых NPC/сюжет канона
без решения владельца** — сценарии используют существующие роли/места (лаборатория TerraLab,
ремесленники Великого Цеха, торговцы), новые персонажи — OWNER.

### Сценарий S1: «Раскол медного слитка» (последствия эксперимента + труд + слухи)
**ОДНО реальное событие:** игрок расколол медный слиток термошоком в лаборатории TerraLab
(авторитет: OnRuneCastObserved → ledger, T/осколки/энергия).
- **NPC A (учёный/ремесленник, зритель):** видел каст → убеждение «игрок расколол слиток
  термошоком, осколки на месте» (confidence 0.9, observed). Осмысление: **производственный
  интерес** — медь ценна, осколки = потеря сырья для Великого Цеха; предлагает собрать/переплавить.
- **NPC B (рабочий, слуховой):** слышал треск → убеждение «в лаборатории что-то раскололи»
  (confidence 0.5, auditory, без actor/method). Осмысление: **страх/труд** — «опять эксперимент,
  лишь бы не закрыли цех».
- **NPC C (торговец, far):** слышит слух от B позднее с искажением «игрок унёс слиток»
  (confidence 0.3, heard, distortion). Осмысление: **экономика/подозрение** — «кража? цена
  меди вырастет». Позднее A рассказывает точную версию → противоречие, C корректирует
  (confidence stolen↓, fractured↑), но старый claim не удалён (память).
- **Игрок проверяет факты:** интерфейс «сверить с летописью» → авторитет «fractured, осколки
  на месте»; убеждения NPC расходятся (и это нормально). Слух ≠ факт.
- **Последствия:** локальная цена меди (если торговля реализована — later), отношение цеха,
  запись в летопись. Разные NPC осмысляют ОДНО событие по-разному (труд/страх/экономика).

### Сценарий S2: «Обрушение опоры» (неравномерный доступ + Империи + последствия)
**ОДНО реальное событие:** разрушение опоры → обрушение структуры (D2, после гейта; или
существующий cut/shatter в TerraLab как прокси), witnessed по-разному.
- **NPC A (инженер Цеха, зритель):** видел разрушение опоры → «структура обрушилась из-за
  потери опоры» (observed). Осмысление: **инженерная причина**, предлагает укрепить.
- **NPC B (стражник Империи Смерти, слуховой/частичный):** слышал грохот, видел обломки,
  но не причину → «саботаж? игрок разрушил» (heard/inferred, низкий confidence). Осмысление:
  **тоталитарное подозрение** — доклад, запрет экспериментов.
- **NPC C (житель Империи Жизни, far):** слух «эксперименты разрушают дома» (distortion) →
  осмысление **потребительский страх/протест** против лаборатории. Позднее точная версия →
  корректировка, но осадок остаётся (память).
- **Игрок проверяет:** летопись «опора разрушена [причина], каскад» — авторитет; NPC-убеждения
  расходятся (саботаж vs инженерия vs страх). Неравномерный доступ к сведениям.
- **Последствия:** отношение фракций (Империя Смерти запрет / Империя Жизни протест),
  запись в летопись, локальные последствия. **Разные NPC осмысляют ОДНО событие по-разному.**

Оба сценария: субъективная память (3) ОТДЕЛЬНО от достоверной истории мира (1) и резонанса/
памяти рун Mannaz (физическое эхо тела). Игрок может проверить факты. Новые NPC/сюжет — OWNER.

---

## 8. Что НЕ делать / границы
- Не обещать функционирующую LLM-систему при отсутствии кода (inference MISSING).
- Не загружать модели/не запускать inference/сеть/GPU в этом RD; расчёты офлайн.
- Не обещать FPS/tokens/s без измерения; не предполагать VRAM без замера.
- LLM не авторитет физики; не давать права/исполнение кода/запись фактов/изменение save.
- RAG не глобальное всеведение; retrieval ограничен знаниями NPC.
- Не смешивать субъективную память NPC с летописью мира и Mannaz-эхом тела.
- Не штамповать новых NPC/сюжет канона без владельца; сценарии — на существующих ролях.
- WMS contract отдельно (copper scoped); NPC persistence — новый канон (OWNER D6).
- Mock — модель поведения, не runtime WMS и не real AI benchmark.
