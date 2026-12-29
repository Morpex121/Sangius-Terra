# Спека E / A3 — гейт единиц на стыке SI↔Chaos

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируешь репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\*
Новый файл Physics\PhysicsUnitsTests.cpp. Помощники — с префиксом PhysicsUnits*.

## Читать разрешено
- Runes\RuneFieldChaos.h (read-only — SI-леджер в джоулях, если публично доступен)
- Materials\MaterialProfile.h (read-only)
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Чужой файл не править → STATUS: needs-api. НЕ трогать StellarPhysics.*, EM*, async-конфиг.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  using namespace — только внутри функции. EResult/EFailure/FResult квалифицировать.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Контекст (физика стыка, канон уже учтён здесь)
Единицы — внутреннее дело, КРОМЕ стыков: SI-леджер в джоулях, Chaos в кг·см²/с².
1 Дж = 1e4 кг·см²/с². Импульс Н·с → AddImpulse ×100 (кг·см/с).
Гравитация дефолт UE -980 см/с² корректен, НЕ менять.
Эти тесты ловят порядки на стыке — фундамент для EM-цепи и джоулева нагрева дальше.

## Задача
Три теста на стыке единиц (новый файл Physics\PhysicsUnitsTests.cpp):
1. Game.Physics.Units.Work — известная сила × известное перемещение → джоули.
   Например 10 Н × 2 м = 20 Дж; проверить через SI-учёт (RuneFieldChaos леджер,
   если публичный API позволяет) ИЛИ через работу силы в Chaos с пересчётом
   1 Дж = 1e4 кг·см²/с². Допуск 1e-6 относительный.
2. Game.Physics.Units.KineticEnergy — тело 1 кг при 1 м/с → 0.5 Дж.
   В Chaos: масса 1 кг, скорость 100 см/с → E = 0.5·1·100² = 5000 кг·см²/с² = 0.5 Дж.
3. Game.Physics.Units.ImpulseScale — импульс 1 Н·с телу 1 кг → Δv = 1 м/с = 100 см/с;
   AddImpulse принимает кг·см/с, значит 1 Н·с = 100 кг·см/с (×100).
Фикстуры: скилл фикстур целиком — scene-frame (SetUpForFrame/StartFrame/WaitPhysScenes/
EndFrame), ++GFrameCounter перед тиком, dt=0.1, root-компонент, уникальное имя мира,
NotifyBeginPlay. Тела спавнить с root, масса из геометрии/явно 1 кг.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка