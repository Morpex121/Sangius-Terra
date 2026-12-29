# WGS-GENESIS-FOUNDATION-1 — ARCHITECTURE

## 1. Границы WGS и права на состояние

WGS — **конструктор начальных условий**, а не второй движок и не владелец мира.

WGS владеет:
- декларативным форматом рецепта `wgs.recipe/1`;
- правилами/генераторами `wgs.rules/1` reference-уровня `wgs-ref-1.0.0`;
- каноническим планом `wgs.plan/1` и его хешем;
- диагностикой валидатора и reference-контрактом применения;
- provenance каждого элемента плана.

WGS НЕ владеет и НЕ подменяет:
- SPF: термодинамика/фазовые/физические свойства — только ссылка на
  авторитетный каталог (`material_ref`) с пином SHA-256; никаких выдуманных
  коэффициентов;
- Adaptive Matter / Chaos: создание и дальнейшие физические изменения тел;
- WORLD-SAVE / память мира: слоты, история, tombstone, дельты, право на
  первичное создание области;
- SPH/воду: массы, энергии, ledger, зерна;
- SAR: runtime-бюджеты, очереди, actuator-права;
- LOD / SIM-LOAD: представление, переключение LOD, бюджеты кадров;
- ассет-конвейер: художественные ассеты; только стабильные ссылки или явный
  placeholder;
- Game/UE runtime: карты, акторы, PIE, production-генерацию.

Ключевой принцип: **генератор создаёт начальные условия; физика обеспечивает
существование; память мира обеспечивает непрерывность и историю.** Генератор
не имеет права вернуть изменённый мир к первоначальной версии.

## 2. Поток данных

```
WorldRecipe (JSON, wgs.recipe/1)
        │ strict JSON parse (duplicate keys / NaN / Inf / size cap)
        ▼
Schema + semantic validation (wgs_ref/validation.py)
  ├─ schema/ruleset/units/identifiers/types
  ├─ hard limits + recipe limits + input bytes
  ├─ explicit layer DAG + required generator dependencies
  ├─ author anchors/exclusions conflict checks
  └─ material refs resolved against pinned catalog
        │  diagnostics[] (agent-readable) or valid
        ▼
Dependency resolution + deterministic layer order
  geography -> hydrology -> objects -> routes
        │
        ├─ geography: surface_v1        (region bounds/profile + terrain_step anchors)
        ├─ hydrology: water_bodies_v1   (water_body anchors -> material Water)
        ├─ objects: objects_v1          (fixed anchors + bounded deterministic rules)
        └─ routes: grid_route_v1        (bounded deterministic A* around exclusions/water/obstacle)
        │  domain-separated SHA-256 streams per (world, namespace, seed, region, layer, rule)
        ▼
Logical IDs + per-feature provenance + material refs
        │
        ▼
GenerationPlan (wgs.plan/1) — canonical JSON + canonical_hash
        │  pure planning; ZERO store/world mutation
        ├──────────────► validate_plan_structure (hash/IDs/schema)
        ▼
Reference WordMemoryStore (wgs_ref/world_memory.py) — MODEL ONLY
  explicit virgin -> staged atomic apply -> generated
  edit/tombstone/history; stale revision; fail closed states; version pinning
  (real WORLD-SAVE integration = NOT RUN in this gate)
```

## 3. Модульная структура reference-реализации

| Модуль (`tools/wgs/`) | Ответственность | Не делает |
|---|---|---|
| `wgs_ref/canonical.py` | канонический JSON, SHA-256, `plan_hash`, проверка конечности чисел | не зависит от wall-clock/путей/указателей |
| `wgs_ref/errors.py` | структурированные диагностики, строгий парсер JSON | не исполняет код рецепта |
| `wgs_ref/validation.py` | схема/семантика `wgs.recipe/1`, лимиты, конфликты, материал-ссылки | не планирует и не мутирует мир |
| `wgs_ref/streams.py` | детерминированные потоковые функции по ключу домена | нет глобального RNG |
| `wgs_ref/geometry.py` | целочисленная геометрия mm, footprint/overlap, half-open bounds | не использует float для размещения/владения |
| `wgs_ref/catalog.py` | read-only провайдер `Game/docs/data/materials.csv` + явный локальный fixture-каталог | не вызывает SPF API, не копирует коэффициенты от себя |
| `wgs_ref/planner.py` | генераторы слоёв, ID, provenance, `wgs.plan/1`, структурная проверка плана | не пишет на диск мир и не меняет store |
| `wgs_ref/world_memory.py` | reference-модель контракта памяти мира (состояния/revision/tombstone/atomicity) | не читает/не пишет реальные слоты `Game/Saved` |
| `schemas/*.json` | машинно-читаемые companion-схемы | не заменяют строгий валидатор |
| `recipes/*.json`, `fixtures/*.json`, `golden/*` | три рецепта, граничный сценарий, канонические golden-планы и ожидания | не являются UE-картами и не запускают генерацию в игре |
| `tests/test_wgs.py` | приёмочные проверки T01..T17 | не подменяют production-интеграцию |

## 4. Слои roadmap (A–F) и честный статус в текущем гейте

| Уровень roadmap | Что должно быть в будущем | Что реально в WGS-GENESIS-FOUNDATION-1 |
|---|---|---|
| A. География и геология | рельеф, слои, породы, месторождения | только `surface_v1` (плоский профиль с `base_z_mm`) + декларативный `terrain_step`; геология/породы/месторождения **не реализованы** |
| B. Гидрология и климат | водосборы, реки, озёра, влажность, температуры | `water_body` anchors с радиусом/глубиной/нач. температурой как декларативный объект + ссылка на `Water`; гидрология/климат **не симулируются** |
| C. Экология | почвы, флора, фауна, экосистемы | только детерминированные ресурсные объекты (`resource_object`) с материалом из каталога; экосистемы **не реализованы** |
| D. Инфраструктура/экономика | дороги, поселения, цепочки | `platform`/`experiment_station` anchors и один детерминированный `route` (grid A* вокруг exclusions/water/obstacle); экономика **не реализована** |
| E. Социально-исторические слои | население, профессии, институты, следы эпох | **не реализованы** (намеренно; только roadmap и точки расширения) |
| F. Нарратив/магия | авторские события, руины, аномалии | **не реализованы**; `asset_ref`-placeholder и `anchors` дают точку расширения, но не фиктивные механики |

Слои реализованы как **явный ациклический граф зависимостей**:
`geography -> hydrology -> objects -> routes`. Валидатор отклоняет
неизвестную зависимость, цикл (`LAYER_CYCLE`) и несоответствие объявленных
зависимостей контракту генератора (`LAYER_DEPENDENCY_INVALID`). Будущие слои
добавляются новым `generator` + явными `depends_on`; циклическая зависимость
потребует отдельного явного solver/итерации, а не скрытого вызова.

## 5. Детерминизм и область воспроизводимости

- Вся геометрия рецепта, размещения, маршрутов, границ и ID — **целые
  миллиметры**; placement/ownership/overlap — целочисленная арифметика.
- Потоки случайности — SHA-256 от канонического JSON-ключа домена + счётчика;
  rejection sampling для `next_below`; нет `random`, `FMath::Rand`, wall-clock,
  адресов, путей, UUID, обхода hash map.
- Канонический JSON: `sort_keys=True`, компактные разделители, UTF-8,
  `ensure_ascii=False`, `allow_nan=False`; `canonical_hash` = SHA-256 тела плана
  без поля `canonical_hash`.
- Заявленная область: один и тот же CPython 3.x на Windows/Linux с одинаковым
  каталогом (SHA-256 файла) и версиями схемы/правил/генератора даёт одинаковые
  canonical bytes, hash и ID. Билатеральная побитовая идентичность на любых
  платформах/языках **не обещается**: снимок свойств каталога может содержать
  float (короткая round-trip запись зависит от реализации), а `json`/`sha256`
  реализуются конкретным рантаймом. Межплатформенный контракт требует
  целочисленного/строкового представления каталога — открытый вопрос.

## 6. Идентичность и владение на границах

- Логический ID: `wgs:<namespace>:<region_id>:<layer>:<kind>:<stable_key>`.
  - фиксированные anchors: `stable_key = anchor_id`;
  - surface: `stable_key = region_id`;
  - rule-объект: `stable_key = rule_id + hash12(rule_id, cell pos)`;
  - route: `stable_key = route_id`.
- ID не зависит от указателя, индекса массива, LOD, резидентности, времени,
  версии генератора. Коллизия — жёсткая ошибка `ID_COLLISION`/`DUPLICATE_ID`,
  без тихого переименования.
- Логический ID WGS **не равен** авторитетному ID физического тела. Связь —
  отдельная таблица у владельца памяти/AM (см. `INTEGRATION_HANDOFF.md`).
- **Правило границ регионов:** границы региона полуоткрыты
  `[min_x, max_x) x [min_y, max_y)` по мировым mm. Владение объектом
  определяется точкой anchor-а (не центром масс и не площадью footprint):
  объект принадлежит ровно одному региону, чьи half-open bounds содержат его
  anchor point; footprint может пересекать границу, но feature не дублируется в
  соседнем плане. Правило процедурных точек — сетка от `min` региона, центры
  ячеек всегда внутри half-open bounds; общая граница не даёт дублей.
- Правило стыков определяет только владение и отсутствие дублей; оно не
  обязывает соседние планы генерировать одну высотную поверхность (это
  будущий terrain-adapter).

## 7. Неизменяемость и разделение планирования/применения

- Планирование чистое: не читает/не пишет store, не зависит от порядка
  запросов регионов. Возвращённый план содержит `canonical_hash`; любое
  изменение тела плана без пересчёта хеша отвергается store как
  `PLAN_INVALID_HASH`.
- Store применяет план только к явно `virgin` региону, работает на глубокой
  копии и делает один swap; при ошибке/инъекции сбоя/устаревшей ревизии
  предыдущий snapshot остаётся байт-идентичным. Это модель семантики, **не**
  доказательство транзакционности production-хранилища.

## 8. Агентский интерфейс (кратко)

Подробно — `AGENT-INTERFACE.md`. Агент получает разрешённый каталог материалов
(read-only CSV/провайдер), формирует декларативный JSON-рецепт только из
опубликованной схемы, получает структурированные диагностики и исправляет
рецепт, затем передаёт проверенный план с `canonical_hash` на авторскую
приёмку/применение владельцу. Агенту недоступны runtime, запись сохранений,
исполнение кода из рецепта и обход лимитов. LLM в игру не интегрируется; WGS
работает без LLM, облака и интернета.

## 9. Roadmap следующего расширения (без фиктивных реализаций)

1. Новые слои = новый генератор + явные зависимости + тесты инвариантов.
2. Интеграция с существующим террейном — через read-only источник высот/границ
   и будущий adapter, без замены GEN-1..GEN-2o.
3. Расширение типов features (флора/ресурсы/дороги/здания) — только когда
   владелец соответствующей подсистемы даёт контракт создания и идентичности.
4. Циклические зависимости (например, климат <-> гидрология) — отдельный
   явный ограниченный solver с фиксированным числом итераций и детерминированным
   порядком, а не скрытый повторный вызов генератора.
