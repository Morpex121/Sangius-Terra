# FIX5 UNBLOCK (оркестр → qwen-coder, владелец не у ПК)

Ты застрял на probe `Failed to find property 'edit_layers'`. НЕ бейся об edit_layers/weightmap-paint
API — auto-material работает через height/slope AUTO-blend БЕЗ painted weightmaps когда
«Use Landscape Painted Layers»=false. Покраска НЕ нужна для auto-blend.

## Сделай fix5 (P0-4, LOG-48: Landscape=земля) просто:
1. MI_Adv_MM_Landscape_28_Island_MultiGrass:
   - «Use Landscape Painted Layers» = false (auto-blend, без покраски).
   - «Use Height Limit - Base» = false.
   - «Water Height» = +100000 (знак ИНВЕРТИРОВАН OneMinus — проверено research, +100000 убирает воду).
   - UpdateMaterialInstance + save пакета + RefreshMaterialInstances.
2. Скрой box-пол: SetActorHiddenInGame(true) (collision/Indestructible оставить基底). Landscape видим как ground.
3. Landscape Z: выровняй низины на уровень земли (не погребены/не парят). Ripple ±195uu — либо убери
   ripple в heightmap (flat низины через re-Import), либо прими undulation. Box скрыт → landscape ground.
4. Если auto-blend всё ещё БЕЛЫЙ — inspect base albedo: get_material_instance_texture_parameter_value
   на ТОЧНОЕ имя параметра (возможен typo «Aldebo» vs «Albedo» — проверь список texture-параметров MI).
   Grass T_GrassPlain01_BC должен feed BaseColor base-слоя.
5. PIE-verify (monolith, editor RHI): низины ЗЕЛЁНЫЕ grass, склоны rock, box скрыт. Скрин
   Game/docs/screenshots/2026-11-28/landscape_ground.png. Регрессия 10/10 (build_ue.ps1 мьютекс editor closed).

## Правила
- safe_replace >10КБ по якорям; snapshot до/после; unity-blob префиксы; НЕ ослаблять assert.
- ANTI-LOOP: 2 неудачи одного подхода → смени (auto-blend ↔ inspect albedo ↔ flat heightmap).
- НЕ трогать: RuneMatrix пары/тройки, RuneFieldChaos, GC-backend, резонанс LOG-43, энергоучёт, Water Height знак.
- Отчёт 4 строки (STATUS/FILES/TESTS run-id/NOTE). После fix5 — ЖДИ verify оркестра перед fix6.
- fix6 (следующий, после verify): Fehu/Isa bWorldEffect=true (LOG-48, огонь/лёд на землю, LOG-43 гейт сохранить).

Цель fix5: landscape = видимая зелёная земля (auto-blend grass низины/rock склоны), box скрыт, не белый/не погребён.