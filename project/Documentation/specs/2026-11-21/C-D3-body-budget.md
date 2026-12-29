# Спека C / D3 (BODY1) — бюджет тел 200: cap, sleep осевших, despawn мелких

ПРЕДУСЛОВИЕ: D1b закрыт (реальные обломки GC существуют) — основная сессия
запускает после зелёного Game.Materials.FractureThreshold/FragmentBound.
Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны.
НЕ собираешь, НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\
- Materials\FractureGC.h/.cpp — интеграция бюджета в спавн обломков
- Materials\FractureBudgetTests.cpp — новый файл тестов
Помощники с префиксом FractureGC* / FractureBudget*.

## Читать разрешено (read-only)
- Runes\RuneActiveBodyBudget.h — СУЩЕСТВУЮЩИЙ бюджет, параллельный НЕ создавать:
  UGameInstanceSubsystem, TryActivate(UPrimitiveComponent*)→bool,
  Deactivate(UPrimitiveComponent*), GetActiveCount(), EnforceBudget(),
  MaxActiveBodies=200 (static constexpr). При превышении бюджет сам морозит старейшие.
- Materials\FractureGCTests.cpp — фикстуры D1b (world-context иерархия GC)
- Скилл фикстур (ОБЯЗАТЕЛЬНО):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/* (бюджет только читать/вызывать), Levels/*, Physics/*, Data/*,
  MaterialProfile.*, ThermalPropagationSubsystem.*.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — через временный .ps1-файл. Массовые regex запрещены.
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз). Assert'ы не ослаблять. Отчёт ровно 4 строки.

## Задача
1. Каждый спавнимый обломок FractureGC проходит TryActivate бюджета; отказ →
   обломок не симулируется (сразу статичен/не спавнится — выбрать доказанно дешёвый
   путь, семантика cap=32 на объект из D1 сохраняется).
2. Sleep осевших: обломок с малой скоростью N шагов подряд → Deactivate + сон
   (физика выключена, тело остаётся видимым). Пороги — явные константы C++
   «tuning placeholder».
3. Despawn мелких: обломки ниже порога массы/размера удаляются по истечении
   lifetime, бюджет освобождается (Deactivate перед уничтожением).
4. В automation-мире GetGameInstance() может быть null — проверь по заголовкам
   движка точечно, как дать фикстуре GameInstance (это часть гейта, не исследование
   движка; два провала одной гипотезы → следующая).

## Тесты (написать, основная прогонит сама) — Materials\FractureBudgetTests.cpp
- Game.Materials.BodyBudgetCap — 30 разрушений → GetActiveCount() ≤ 200 всегда
- Game.Materials.FragmentDespawn — мелкие обломки исчезают, бюджет освобождается
- Game.Materials.BudgetStress — 100 разрушений: нет неограниченного роста тел;
  ЗАМЕР frame time: FPlatformTime::Seconds вокруг шагов симуляции, средний/макс
  шаг вывести UE_LOG (Display) и в NOTE отчёта. Assert — только на отсутствие
  неограниченного роста и на бюджет; численный порог ms не выдумывать.
Фикстуры: скилл целиком + world-context идиом D1b.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Materials.BodyBudgetCap+Game.Materials.FragmentDespawn+Game.Materials.BudgetStress
NOTE: ≤1 строка (замеренный frame time после BODY1 — обязателен для отчёта человеку)