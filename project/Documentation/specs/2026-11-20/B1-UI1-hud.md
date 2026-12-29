# Спека B1 / UI1 — HUD в вьюпорте (RuneTestWidget)

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор сам (Monolith-инструменты
работают с уже запущенным редактором — это разрешено для Blueprint-разметки).

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\UI\*
Новые файлы приветствуются (например UI\RuneHudTests.cpp). Blueprint-ассет виджета
в Content — через Monolith (ui_query / blueprint_query), это часть зоны UI.

## Читать разрешено
- Своя зона: UI\RuneTestWidget.h/.cpp, UI\ChainBuilderWidget.h/.cpp, UI\ChainBuilderSlot.h
- Чужие заголовки ТОЛЬКО для API-разведки (read-only, не править):
  Runes\ResonanceComponent.h, Runes\RuneCasterComponent.h, Runes\HealthComponent.h,
  Runes\FieldState.h, Characters\PlayerCharacter.h
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед написанием тестов):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки), чужие .cpp.
- Чужой файл не править. Точка хука вне UI/* → STATUS: needs-api, в NOTE какой API нужен.
- Правки файлов >10 КБ — только якорная замена:
  powershell -File C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1 -Path <файл> -Anchor "<старое>" -Replacement "<новое>"
  Массовые regex запрещены. Помощники с префиксом файла (RuneHud*).
  using namespace — только внутри функции. EResult/EFailure/FResult квалифицировать.
- Стоп-лосс: 5 запросов на гейт (основная может дать +3 один раз). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Задача
RuneTestWidget существует, но НЕ добавляется во вьюпорт. Сделать HUD:
1. Регистрация виджета через ULocalPlayer-путь (в production: PlayerController->GetLocalPlayer();
   в тестах: NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass) + PC->SetPlayer —
   CreateLocalPlayer в automation нельзя).
2. Данные HUD (все из C++ по делегатам, Event Tick ЗАПРЕЩЁН):
   - резонанс текущий/максимум
   - уровень магии
   - Void с порогом 5 (подсветка при >5)
   - HP
   - текущая цепочка: имена рун ТЕКСТОМ
   - скорость каста (Impulse/Cast/Ritual)
   - слоты 1–5
   - предпросмотр FFieldState числами
   - школа текстом + цветом
3. Layout в Blueprint (виджет-ассет через Monolith), данные из C++ по делегатам.
   Иконки/арт НЕ делать.
4. Если нужного делегата/геттера в чужом компоненте нет — needs-api, не лезть в чужой файл.

## Тесты (написать, основной прогонит сам)
- Game.UI.HudInViewport — виджет добавлен во вьюпорт через ULocalPlayer-путь
- Game.UI.HudReflectsResonance — изменение резонанса обновляет HUD без тика
- Game.UI.HudReflectsVoid — Void пересекает 5 → HUD отражает порог
- Game.UI.HudChainUpdates — смена цепочки обновляет имена рун текстом
Фикстуры: уникальный имена миров, NotifyBeginPlay, root-компонент, ++GFrameCounter
перед каждым тиком, dt=0.1 (скилл фикстур).

## Monolith
Незнакомый action — сначала monolith_discover(namespace), схемы — describe_query.
Инструменты доступны через tool_search / tool_call (имена mcp__monolith__*).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (блокер / зависимость / какой API нужен)