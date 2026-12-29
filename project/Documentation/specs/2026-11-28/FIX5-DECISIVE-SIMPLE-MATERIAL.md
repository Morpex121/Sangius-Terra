# FIX5 DECISIVE: Landscape geometry + ПРОСТОЙ материал (обойти сломанный пак auto-blend)

Дата 2026-11-28. Оркестр → qwen-coder. Пак auto-material MM_Adv_MM_Landscape_30 / MI_28_Island_MultiGrass
ФУНДАМЕНТАЛЬНО рендерит ЧЁРНЫЙ через все фиксы (Water Height/Height Limit/force-invalidate/painted weightmaps).
НЕ трать время на пак auto-blend дальше. Геометрия landscape (heightmap) РАБОЧАЯ — используй её.

## РЕШЕНИЕ (каноничный Landscape=земля который рендерится):
1. Оставь ALandscape геометрию (heightmap terrain, низины/склоны). НЕ box-пол.
2. Назначь landscape **ПРОСТОЙ текстурированный материал** вместо пак auto-material:
   - Вариант A: наш MI_ST grass/soil (из каталога, M_ST_Master base) — простой PBR, рендерится надёжно.
   - Вариант B: простой landscape material с T_GrassPlain01_BC (Twinmotion) напрямую BaseColor + normal/roughness,
     БЕЗ сложного auto-blend/height-mask/water-layer пака. Можно создать новый простой M_Landscape_Ground
     (UMaterialEditingLibrary, texture sample → BaseColor) или использовать готовый простой grass MI.
   - Вариант C: triplanar MM_Adv_MM_Tri_25_Top (пак triplanar, НЕ landscape auto-blend) — работает на mesh/landscape,
     slope-based grass сверху. Проверь рендер.
3. Box-пол скрыт (landscape = видимая земля). Collision/Indestructible база под landscape.
4. 3D-трава HISM сверху (уже есть). Soil-тела для гравитации (уже есть).
5. PIE-verify: земля ЗЕЛЁНАЯ (простой материал рендерится), склоны, трава. Скрин. Регрессия 10/10.

## Почему это сработает
Box-пол с MI_GrassPlain01 рендерился ЗЕЛЁНЫМ (fix5_probe/frame_005). Простой материал на landscape
отрендерится так же надёжно. Сломан именно пак auto-blend (combination/masks/water), не landscape-геометрия.

## Правила
- safe_replace >10КБ; snapshot; build_ue.ps1 мьютекс editor closed; регрессия 10/10; ANTI-LOOP 2 неудачи.
- НЕ трогать RuneMatrix/RuneFieldChaos/GC-backend/резонанс LOG-43/энергоучёт.
- Отчёт 4 строки. После fix5 green → fix6 (Fehu/Isa world-effect LOG-48).
- Цель: НАКОНЕЦ рабочий полигон с зелёной землёй (landscape geometry + простой материал).