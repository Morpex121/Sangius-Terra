# OWNER-DECISIONS — решения владельца (RD-3)

TERRALAB-GAMEPLAY-REFERENCES-RD-3 · source-only. Агент НЕ принимает эти решения сам;
варианты/последствия/рекомендации — для владельца. Игровой канон, новые руны/параметры/
численные законы, NPC authority, новая персистентность, структурное разрушение,
пространственные поля — **OWNER_RATIFICATION_REQUIRED**. Приёмка гейтов — только владелец.

---

## D1. Вариант траверсала (Research A)
- **Варианты:** A-min (починка дефектов поверх CMC: air-jump cap, cooldown, cost gating, bind
  teleport; affordance-опоры) / A-phys (все переходы импульсами по LOG-09, SI на границе) /
  A-hybrid (A-phys + руны Raidho/Gebo/Aether по существующей семантике).
- **Последствия:** A-min дёшев, но оставляет LOG-09 violation в mantle; A-phys канон-compliant,
  требует tuning; A-hybrid даёт опции, но reconcile cost/семантику.
- **Рекомендация:** A-min первым (Slice 1 grapple+опора), A-phys следующим, A-hybrid later.
  Не climbing/wall-run (MISSING, большой scope).
- **Статус:** PROPOSED, не канон-решение (починка дефектов допустима); A-phys числа — ретюн.

## D2. Механизм активной защиты (Research B)
- **Варианты:** «Перехват» (устойчивость→BREAK=обезвреживание, проверен моделью) / «Инициатива»
  (перехват темпа, ресурс темп) / «Контратака-окно» (riposte без накопления).
- **Последствия:** Перехват оригинален (не posture-смерть), согласуется с бестиарием (обезвреживание/
  экология), проверен; Инициатива сложнее читается; Riposte проще, меньше оригинальности.
- **Рекомендация:** «Перехват» для Slice 2. Числа (устойчивость 100/−34/BREAK≥3) — PROPOSED заглушки, ретюн.
- **Статус:** OWNER выбор механизма + ретюн чисел; не канонизировать числа модели.

## D3. Void-авторитет + стамина (Research B, КРИТИЧНО до G2)
- **Факт (drift):** канон §7 таблица Void 0.01/импульс, 0.02/каст, 0.05/ритуал за руну
  (`WorldRulesData.h:24-26`); код `ResonanceComponent.cpp:176` — **flat `VoidGainPerCast`**
  (+0.2/каст per canon §7 текст), не табличная цена по скорости. Резонанс non-depleting (LOG-42/43).
  Стамина в коде **MISSING** (канон §8 мандатирует).
- **Варианты:** (а) табличная цена по скорости каста (канон таблица) — перехват=импульс=0.01/руну;
  (б) flat +0.2/каст (текущий код) — перехват дороже; (в) гибрид (таблица + минимум).
- **Последствия:** цена перехвата влияет на анти-абьюз/баланс; модель использует 0.01/импульс
  (канон таблица). Выбрать авторитет ДО реализации перехвата (G2). Стамина: ёмкость/расход/реген —
  заглушки, ретюн владельца; расход/реген=f(Gravity,TimeRate,Void) per canon.
- **Рекомендация:** (а) табличная цена (согласуется с каноном таблицей и моделью); reconcile код
  отдельным docs/test-гейтом; стамина-числа — заглушки с ретюном.
- **Статус:** **OWNER_RATIFICATION_REQUIRED** (экономика Void + числа стамины). Не выбирать самовольно.

## D4. Структурное разрушение / граф опор (Research D, уровень 2)
- **Факт:** структурного графа опор в коде НЕТ (MISSING); «опора удалена→обрушение» не существует
  beyond Chaos contacts. Модель structure_model.py проверена offline (capacity/load/каскад).
- **Варианты:** (а) принять D2 граф опор (новый канон: capacity-числа, структурное разрушение,
  persistence графа) → Slice 2/3 полные; (б) остаться на D1 (ограниченные объекты, Chaos fall)
  без графа — проще, меньше эмерджентности.
- **Последствия:** D2 = L-сложность, новый канон, island-wake gap (выгруженные опоры fail-closed);
  D1 = уже работает, но «устойчивость механизма» (T4) BLOCKED.
- **Рекомендация:** D1 первым (Slice 1); D2 — отдельный гейт после OWNER, если нужна структурная
  эмерджентность. capacity-числа (INTACT×10/FRACTURED×1) — PROPOSED, ратификация.
- **Статус:** **OWNER_RATIFICATION_REQUIRED** (новый игровой канон структурного разрушения).

## D5. Масштабируемая разрушаемость / бюджеты / coarsening (Research D, уровень 3)
- **Факт:** SimLoadShard Aggregate adoption ISLAND; general body governor NOT implemented;
  канон бюджет 350 (CANON §11 «200» устарел). Сценовая разрушаемость — XL.
- **Варианты:** принять D3 (spatial partitioning/sparse regions/debris-bed aggregation/coarsening-канон/
  general governor) later / остаться D1+D2.
- **Последствия:** D3 требует performance-замеров на RTX3060, изменения бюджетов (ратификация),
  Niagara feed; не для первых срезов.
- **Рекомендация:** later, после D1/D2 acceptance + замеров; не менять канон-бюджеты без ратификации.
- **Статус:** **OWNER_RATIFICATION_REQUIRED** (бюджеты/coarsening/governor), later.

## D6. NPC authority / летопись / память / persistence / perception (Research E)
- **Факт:** NPC=stub, когниция/летопись/Event Bus/perception/persistence MISSING; швы есть
  (OnRuneCastObserved, FNPCCastRequest, clock, FBodyStateContainer). Модель проверена offline.
- **Варианты:** принять архитектуру (летопись авторитет / наблюдение частичное / убеждение
  субъективное / retrieval ограничен / validator whitelist / persistence schema / perception) →
  Slice 3 mock; новые NPC/сюжет канона — только владелец.
- **Последствия:** L-сложность, новый канон NPC authority; LLM не авторитет; forgetting player-action-only;
  WMS contract отдельно (copper scoped). Без этого Slice 3 не строить.
- **Рекомендация:** принять архитектуру для Slice 3 mock (без LLM); двух сценариев на существующих
  ролях; новых NPC/сюжет — отдельное решение владельца.
- **Статус:** **OWNER_RATIFICATION_REQUIRED** (новый канон NPC/летопись/память/persistence/perception).

## D7. Локальная LLM inference (Research E, отдельная задача)
- **Факт:** inference кода НЕТ; 6GB VRAM делится с UE; E11 §7 cost/latency проблема. RD-3 НЕ
  загружает модели/НЕ запускает inference.
- **Варианты:** (а) bounded local inference отдельным гейтом G5 (модель/VRAM-бюджет/очередь/замеры
  на RTX3060) после G4; (б) остаться на детерминированном mock/fallback без LLM (NPC работает);
  (в) CPU-only background reflection.
- **Последствия:** LLM = XL, требует замеров VRAM/tokens/s/latency, деградации; не обещать
  производительность без измерения; mock сначала.
- **Рекомендация:** mock (G4) сначала; LLM (G5) — отдельное решение после замеров, не в RD-3.
- **Статус:** **OWNER_RATIFICATION_REQUIRED + BLOCKED** до замеров/lease; модель/бюджет — OWNER.

## D8. Doc/code drift reconciliation (наследие + находки RD-3)
- **Факты:** CANON §11 бюджет 200 vs код 350 (FB-12); `ResonanceComponent.h:1-18` stale depleting
  model text vs LOG-43 non-depleting; `CanonicalSpells.cpp:119` stale «channel decreased» assertion
  (провалится против non-depleting); CANON §13 RuneParkour под Combat, фактически в Runes;
  LOG-09 hardcoded mantle/dash/grapple distances; Canon parkour-costs-resonance vs non-depleting reality.
- **Варианты:** docs-only правка канона/комментариев/stale assertion после решения; код не менять
  без гейта.
- **Рекомендация:** docs-only reconciliation отдельной сессией (не в RD-3 production diff);
  stale assertion CanonicalSpells:119 — исправить в combat-гейте G2 (не ослаблять тест, AGENTS §1.4).
- **Статус:** OWNER решение о docs-правках; RD-3 не меняет canonical docs.

## D9. MagicInjectionJBySource inheritance при fracture (находка аудита D)
- **Факт:** per-source injection ledger **НЕ копируется** при fracture (теряется; persisted только
  в save records). Масса/энергия/T/charge наследуются, но атрибуция источника — нет.
- **Варианты:** (а) наследовать InjectionJBySource по mass share (как energy) — полнее ledger;
  (б) принять потерю атрибуции при fracture (источник retired).
- **Последствия:** (а) точнее энергобаланс/атрибуция, малая правка Transfer; (б) проще, но ledger
  per-source неполон после разрушения.
- **Рекомендация:** (а) наследовать по mass share в Slice 1/2 гейте (малое расширение Transfer);
  не заявлять замкнутость (FB-09 FEnergyLedger contract-only).
- **Статус:** OWNER решение; RD-3 только фиксирует находку.

## D10. WMS multibody gate (наследие FB-03)
- **Факт:** WMS scoped один медный TT5, experimental OFF (test-build only); multibody/crash/menu-load
  НЕ верифицированы; центральная интеграция имеет блокер WMS.Runtime2.MovingClose.
- **Варианты:** отдельный гейт multibody (CENTRAL-WMS-MULTIBODY-PREFLIGHT) до WMS-зависимых машин /
  остаться copper scoped.
- **Рекомендация:** не расширять scoped; multibody — отдельный гейт центральной интеграции, не RD-3.
- **Статус:** OWNER/центральная интеграция; RD-3 не трогает.

## D11. Наследие RD-2 (не переоткрывать без владельца)
FB-01 вода (CSV vs MakeWaterProfile), FB-02 SPH model/CFL/REST, FB-04 EM field integration,
FB-05 Stellar acceptance, FB-06 Order-руны вырожденность, FB-07 replay эха/регулятор T,
FB-08 архитектура A/C/B (вариант B = правка ядер + канон суперпозиции), FB-09 джоулевый баланс.
**RD-3 не решает их; ссылается.** Вариант B (пространственные поля) — только OWNER RATIFICATION.

---

## ПЕРВОЕ РЕШЕНИЕ ВЛАДЕЛЬЦА (рекомендация)
**Принять Slice 1 (RD3-G1) как первый связный опыт в TerraLab** — «разрушаемая опора и маршрут»:
использует уже работающие production-механизмы (SLICE/GC/grapple/observation), малый affordance-
реестр, observable, низкий риск, не требует нового канона. Это отвечает «что можно попробовать
уже в TerraLab». Параллельно — **D3 (Void-авторитет)** как критичное решение ДО Slice 2 (боевая
экономика), и **D1/D2** (варианты траверсала/защиты) для планирования Slice 2. D4/D6/D7 — later,
по мере принятия срезов. Не self-accept; приёмка G1 — владелец + UE evidence за Codex с lease.
