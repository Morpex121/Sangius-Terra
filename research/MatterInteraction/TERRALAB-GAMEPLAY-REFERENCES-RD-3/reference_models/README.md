# reference_models — RD-3 offline reference models

**Статус: HYPOTHETICAL_REFERENCE_MODELS_NOT_UE.** Концептуальные детерминированные
модели (Python stdlib), НЕ верификация runtime, НЕ баланс канона. Числа — PROPOSED,
кроме явно помеченных CANON-ANCHORED (окно перехвата 0.5 с CANON §8; Void +0.01/импульс
CANON §7; резонанс non-depleting LOG-42; pair-clock min TimeRate clamp[0,2] true-zero;
kerf = точный остаток массы; 3–5 воспоминаний на диалог CANON §11; retrieval-принцип
Park et al. 2023 §4.1).

## Состав
- `SPEC.md` — предзаявленные оракулы и mutation-контроли (до реализации).
- `combat_model.py` — Research B: state machine SIGN→DECISION→CONTACT→OUTCOME→RECOVER,
  активная защита «Перехват», ресурсы, TimeRate, потеря опоры. Оракулы O1–O10, мутации M1–M6.
- `npc_memory_model.py` — Research E: append-only летопись (hash chain), частичные
  наблюдения, убеждения с confidence/source/contradiction, слухи с деградацией,
  whitelist намерений, детерминированный fallback, restore-идентичность. N1–N10, M1–M6.
- `structure_model.py` — Research D: граф опор + несущая способность, фрагментация
  с kerf-пылью, каскад падений, маршруты, visual-only proxy, масса/энергия ledger,
  порядок-независимость, reset. S1–S10, M1–M6.
- `run_all.py` — агрегатор; пишет `results/*.json`.

## Запуск
```
cd Game/docs/TERRALAB-GAMEPLAY-REFERENCES-RD-3/reference_models
python run_all.py
```
Ожидаемо: ALL: PASS (30/30 оракулов, 18/18 мутаций обнаружены, post-restore 0 сбоев,
повторный прогон побитово идентичен). Python 3.14.7 (Windows), stdlib only.

## Что модели совпадают с исходниками, а что концептуальны
- Совпадают по СЕМАНТИКЕ (не по коду): окно 0.5 с, цена Void, non-depleting резонанс,
  pair-clock min/true-zero, kerf-остаток, материал-зависимость термошока, лимит
  воспоминаний. Конкретные tick-длительности, массы, энергии, confidence — PROPOSED.
- Полностью концептуальны: «Перехват» как механика устойчивости (не posture референса),
  граф опор с capacity-факторами (не UE Chaos), NPC-убеждения (в проекте кода нет).
- Модели НЕ знают геометрии/коллизий/рендера UE; синтаксис ≠ работоспособность (RD-2 §3).

## Ограничения
- Без сети, GPU, UE, inference. LLM в NPC-модели — детерминированный mock.
- Стохастика только с фиксированным seed (combat random policy).
- Результаты моделей не являются доказательством FPS/latency/производительности.
