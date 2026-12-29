# Спека D / D5 (DATA-2) — расширить генератор новыми колонками + органика не плавится

Ты — одноразовая подсессия, один гейт. Пишешь код генератора/схемы и тесты. НЕ собираешь
C++, НЕ коммитишь, НЕ гоняешь automation-тесты, НЕ запускаешь редактор, НЕ сканируй репо.
Запуск python-пайплайна разрешён (это генерация данных, не сборка/тест).

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\
- docs\data\material_pipeline.py, docs\data\gen_*.py, docs\data\update_taxonomy_counts.py
- Source\Game\Data\MaterialData.h/.cpp (схема + ImportFromRow), Data\DataSchemaTests.cpp (новый)
- Source\Game\Data\generate_material_assets.py (канонический генератор ассетов, если нужно)
- ЯВНОЕ ИСКЛЮЧЕНИЕ: Materials\MaterialProfile.h/.cpp — МИНИМАЛЬНО аддитивно:
  флаг bDecomposesInsteadOfMelting + guard фазового перехода (иначе Phase=Liquid даст
  жидкое дерево). Materials\Fracture* — чужая зона D1, НЕ трогать.

## Читать разрешено
- docs\data\MATERIALS-DATASET.md (схема CSV §2), docs\data\materials.csv (точечно/счётчики)
- Materials\MaterialProfile.h (энтальпия MAT-H1: SpecificHeat*, LatentHeat*, Phase, ToProfile)
- Скилл фикстур (перед тестами): C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ вне списка (кроме этой спеки).
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. Python-файлы править якорно/аддитивно, не переписывать целиком >10 КБ.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.
- Пайплайн запускать в UTF-8: set PYTHONUTF8=1 && python docs\data\material_pipeline.py
  (иначе печать кириллицы в cp1252 падает). Руками цифры в CSV/доках не править —
  только через генератор; пайплайн сам валидирует и обновляет таблицы.

## Задача
1. НОВЫЕ КОЛОНКИ (все перечисленные): specific_heat_solid, specific_heat_liquid,
   specific_heat_gas, latent_fusion, latent_vaporization, young_modulus,
   thermal_expansion, dielectric_strength, emissivity, porosity, tensile_strength.
   МЕХАНИЗМ: как существующие oxidizes/chars/flags — вывод из phystype/category,
   диапазоны по классам, детерминированное отклонение как в gen_wood. Не руками.
   Если SpecificHeat/LatentHeat сейчас нули у большинства — зафиксировать в NOTE
   (гейт PhasePlateau упрётся в данные, это факт для отчёта человеку).
2. КРИТИЧНО strength: проверь фактические значения CSV у гранита. Если они в диапазоне
   100–250 МПа — существующий strength = СЖАТИЕ (записать evidence в NOTE),
   tensile_strength — новая колонка (породы 10–20 МПа). Если значения неоднозначны —
   гейт TensileVsCompressive blocked-pending-human, остальное делать (вопрос уже в очереди).
3. КРИТИЧНО органика: t_melt 500–620 K у органики — РАЗЛОЖЕНИЕ, не плавление.
   Добавить bDecomposesInsteadOfMelting (вывод из category: Wood/Fiber/Flora/Food/
   Creature/Flesh — органические классы), импорт в UMaterialData, guard в фазовом
   переходе MaterialProfile: органика НЕ переходит в Liquid (та же класс бага,
   что MAT-H2 с воздухом).
4. ДОЛГ F2 (аудит подтвердил): update_taxonomy_counts.py не нормализует origin
   латиница/кириллица («Сильвана»:4 vs «Silvana»:230). Нормализовать агрегацию к
   каноническим кириллическим ключам (Silvana→Сильвана, Aquaria→Аквария и т.д.),
   строки CSV НЕ менять. После фикса покрытие = 234/160 (230+4 / 150+10).
5. UMaterialData: новые поля + ImportFromRow парсит их; ToProfile маппит в
   существующую энтальпию (SpecificHeatSolid/Liquid/Gas, LatentHeatFusion/Vaporization
   в FMaterialProfile уже есть — MAT-H1). Нули — fallback к HeatCapacity (существующее поведение).
6. Прогнать пайплайн (PYTHONUTF8=1), убедиться: 4402 строки, валидация зелёная,
   COUNTS обновлены, новые колонки у всех строк.

## Тесты (написать; основной прогонит ПОСЛЕ реимпорта ассетов)
Data\DataSchemaTests.cpp:
- Game.Data.SchemaComplete — все 4402 строки CSV имеют новые поля (не пустые);
  ассетная часть — после реимпорта (основная сделает commandlet'ом)
- Game.Data.TensileVsCompressive — tensile < compressive для пород (если п.2 resolved)
- Game.Data.OrganicDecomposes — дерево, нагретое выше t_melt, НЕ переходит в Liquid
- Game.Data.ReimportParity — 4402 ассета = CSV после регенерации (основная прогонит
  после реимпорта; тест написать сейчас)
Фикстуры: скилл (уникальные имена миров, NotifyBeginPlay, ++GFrameCounter, dt=0.1).

## Реимпорт ассетов — НЕ делать здесь
Основная сессия выполнит generate_material_assets.py/commandlet после твоего отчёта.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (strength evidence / нули SpecificHeat / что blocked)