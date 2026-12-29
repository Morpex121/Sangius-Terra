# WGS-GENESIS-FOUNDATION-1 — будущий агентский интерфейс

WGS работает **без LLM, облака и интернета**. Агент — это внешний инструмент
(человек/скрипт/LLM-ассистент), который формирует декларативный рецепт и
получает машинно-читаемые диагностики; он не получает runtime-доступ и не
может переписать ядро через рецепт.

## 1. Что агенту разрешено

1. **Читать разрешённый каталог материалов** через `MaterialCatalog`
   (`tools/wgs/wgs_ref/catalog.py`):
   - `source`, `sha256`, `available_ids()`, `resolve(material_id)`,
     `reference(material_id)`;
   - CLI: `python tools/wgs/run_wgs.py validate <recipe>` показывает
     `catalog.source/sha256/material_count`; при ошибке `UNKNOWN_MATERIAL`
     в `hint` перечислены sample id из каталога.
   - Разрешённые свойства — только снимок колонок каталога (`category`,
     `phystype`, `density`, `specific_heat_solid`, `t_melt`, `t_boil`) в
     `material_ref`; агент не выдумывает коэффициенты.
2. **Читать опубликованную схему** `tools/wgs/schemas/wgs-recipe.schema.json` и
   `CONTRACT.md`; формировать JSON-рецепт только из разрешённых полей.
3. **Валидировать рецепт**:
   ```powershell
   python tools/wgs/run_wgs.py validate tools/wgs/recipes/water_lab.json
   python tools/wgs/run_wgs.py validate my_recipe.json --out C:/Temp/report.json
   ```
   Результат — `ok`, `diagnostics[{severity, code, path, message, hint}]`,
   `catalog`. Exit code 0 = valid, 2 = refusal.
4. **Планировать** (чистое планирование, без мутации мира):
   ```powershell
   python tools/wgs/run_wgs.py plan my_recipe.json --out C:/Temp/plan.json
   python tools/wgs/run_wgs.py plan two_region.json --region region_b --out C:/Temp/b.json
   ```
   Успех — канонический `wgs.plan/1` + `canonical_hash`; отказ — JSON с
   диагностиками и отсутствием плана.
5. **Проверять план** структурно/хешем (`validate_plan_structure`) и передавать
   его на **авторскую приёмку/применение** владельцу (WORLD-SAVE/Game adapter).
   WGS reference-store `WorldMemoryStore` можно использовать только как модель
   семантики в тестах/демо, не как production persistence.

## 2. Что агенту запрещено

- произвольный доступ к runtime/UE/акторам/физике/сохранениям;
- менять `Game/Saved`, `UZoneSaveGame`, SPF/SAR/LOD/AM или чужие worktree;
- выполнять код из рецепта (рецепт — только данные; поля только валидируются);
- обходить лимиты `limits`/hard caps, бесконечно искать раскладку, подменять
  неизвестный материал известным, молча менять физические свойства через
  `asset_ref`;
- повторно применять seed/план к не-virgin области, воскрешать tombstone,
  «лечить» `unknown/corrupt/unavailable/version_mismatch` генерацией;
- автоматически менять версии существующего региона/переинициализировать его
  новым генератором (`VERSION_MISMATCH` — стоп);
- выдавать reference-план за применённую в игре интеграцию.

## 3. Цикл работы агента

1. Получить задачу/ограничения от владельца (назначение локации, материалы из
   разрешённого каталога, авторские anchors/exclusions/routes).
2. Сформировать `WorldRecipe` JSON (schema `wgs.recipe/1`, units mm/kg/K,
   `limits`, `layers`, `regions`).
3. `validate` -> если ошибки, читать `code/path/message/hint`, исправить рецепт
   и повторить (детерминированно, без догадок). Исправление рецепта — не
   ослабление тестов/валидатора.
4. `plan` -> получить канонический план и `canonical_hash`; при отказе
   `PLACEMENT_BUDGET_EXHAUSTED`/`ROUTE_UNREACHABLE`/`BUDGET_EXCEEDED` менять
   декларативные параметры (count/area/exclusions/clearance/limits) в рамках
   hard caps, а не обходить отказ.
5. Передать план (файл + hash + список изменённых features/ID/provenance) на
   авторскую приёмку. Владелец проверяет virgin-статус области через
   `QueryGenerationTarget` (будущий интерфейс), ревизию и применяет
   `CommitGenerationPlan` (будущий интерфейс) с атомарной семантикой.
6. После применения любые физические/логические изменения, удаления и историю
   ведёт владелец памяти мира; агент не может «перегенерировать» их обратно.

## 4. Пример диагностики и исправления

```json
{
  "ok": false,
  "diagnostics": [
    {
      "severity": "error",
      "code": "UNKNOWN_MATERIAL",
      "path": "regions[0].anchors[0].material_id",
      "message": "material 'Unobtainium' does not exist in catalog source project_catalog_csv (sha256 cc40118c5800)",
      "hint": "use an existing id from the catalog; sample ids: Acacia, ...; never invent physical properties"
    }
  ]
}
```

Агент выбирает существующий `material_id` из разрешённого каталога и повторяет
`validate`. Для `ANCHOR_OVERLAP_CONFLICT`/`ANCHOR_EXCLUSION_CONFLICT` —
исправляет координаты/размеры anchors, не удаляя обязательные ограничения.

## 5. Границы доверия

| Субъект | Может | Не может |
|---|---|---|
| Агент-автор рецепта | читать схему/каталог, формировать рецепт, запускать validate/plan | мутировать мир/сохранения, менять ядро, обходить лимиты |
| Владелец мира (WORLD-SAVE) | подтверждать virgin, назначать авторитетные ID, commit/rollback | молча стирать историю/tombstone, переинициализировать изменённую область |
| SPF | быть источником каталога/физсвойств | менять смысл плана задним числом |
| SAR | оценивать/выделять бюджеты | получать actuator-право от WGS в этом гейте |
| WGS reference | валидировать, планировать, выдавать hash/provenance | production-генерация (`production_generation_enabled=false`), автоматическая мутация мира (`automatic_world_mutation=false`) |
