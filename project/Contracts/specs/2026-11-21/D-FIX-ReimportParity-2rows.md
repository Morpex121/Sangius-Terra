# Спека D / FIX-ReimportParity — 2 расхождения decomposes из 4402

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Data\MaterialData.cpp (регион
ImportFromRow), Data\DataSchemaTests.cpp (регион ReimportParity),
Data\generate_material_assets.py. Помощники с префиксом MaterialData*/DataSchema*.

## Evidence (run-20261121-172529, Tests-20261121-172529.log:2535)
Game.Data.ReimportParity FAIL: ровно 2 расхождения из 4402 —
«WhaleBlubber.decomposes mismatch» и «VenomSac.decomposes mismatch»
(DataSchemaTests.cpp:531), Expected mismatches 0 but was 2 (:536).
Контекст: сегодня 17:23 выполнен ПОЛНЫЙ реимпорт 4402 через генератор
(reimport-20261121b.log RECONCILE_OK); дамп MaterialType совпал с CSV точно.
Остальные 4400 строк parity прошли — значит парсер в целом верен, дефект точечный:
либо flags этих 2 строк CSV особенные, либо ImportFromRow/генератор выводит
bDecomposesInsteadOfMelting для них иначе, чем ожидает тест.

## Задача
1. Прочитай строки WhaleBlubber и VenomSac в docs/data/materials.csv (разрешено,
   это данные), регион decomposes в DataSchemaTests.cpp и в ImportFromRow/генераторе.
   Докажи, кто неправ: данные CSV, парсер, или ожидание теста.
2. Минимальный фикс в своей зоне. Если неправ CSV (данные) — НЕ правь CSV руками
   (канон: генератор автор); правь вывод генератора, если он выводит флаг неверно.
   Если тест закрепляет дефект — правь оба, NOTE «тест изменён, закреплял дефект».
3. Assert «mismatches == 0» НЕ ослаблять._semantics: органика разлагается, не плавится
   (bDecomposesInsteadOfMelting, канон LOG-15) — это проверяемое поведение, не имя.

## Читать разрешено
- docs/data/materials.csv (только строки WhaleBlubber/VenomSac и заголовок)
- Data\MaterialData.h, Data\RuneDataParityTests.cpp (read-only, образец parity)
- Скилл фикстур: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки и materials.csv).
- НЕ трогай Runes/*, Magic/*, Materials/*, Physics/*, Levels/*, UI/*.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Data.ReimportParity+Game.Data.SchemaComplete+Game.Data.TensileVsCompressive+Game.Data.OrganicDecomposes
NOTE: ≤1 строка (кто был неправ: CSV/парсер/тест)