# Спека A / FIX-HUD — HudChainUpdates: ensure BindDynamic OnApplyClicked

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\UI\ChainBuilderWidget.h/.cpp,
UI\RuneHudTests.cpp, UI\RuneHudWidget.* (если существуют). Помощники с префиксом ChainBuilder*/RuneHud*.

## Evidence (run-20261121-175213, index.json)
Game.UI.HudChainUpdates FAIL (35 errors): ensure «this->IsBound()»
(DelegateSignatureImpl.inl:1220) — «Unable to bind delegate to 'OnApplyClicked'
(function might not be marked as a UFUNCTION or object may be pending kill)».
Callstack: UChainBuilderWidget::BuildTree() ChainBuilderWidget.cpp:90 ←
RebuildWidget() :52 ← UMG ← APlayerCharacter::PossessedBy() PlayerCharacter.cpp:86 ←
FRuneHudTestFixture::Setup() RuneHudTests.cpp:85 ← RunTest() :266.
Остальные 3 HUD-теста SUCCESS (HudInViewport, HudReflectsResonance, HudReflectsVoid) —
фикстура в целом рабочая, дефект точечный: BindDynamic на OnApplyClicked.
CS4 (ChainBuilder×5) был pass run-20261119-145015 — НЕ сломать регрессию.

## Задача
1. Проверь ChainBuilderWidget.h: OnApplyClicked (и соседние обработчики кнопок,
  绑 динамически в BuildTree) — UFUNCTION()? BindDynamic требует UFUNCTION.
   Если нет — добавить UFUNCTION() к обработчику (минимальный фикс, семантика CS4不变).
2. Если UFUNCTION есть — проверь pending kill/владение виджетом в фикстуре
   (RuneHudTests.cpp:85 Setup → PossessedBy создаёт ChainBuilder): виджет должен
   быть жив и привязан к тому же миру/игроку. Идиом ULocalPlayer — скилл п.5.
3. Если корень вне UI/* (Characters/PlayerCharacter.cpp:86 и т.п.) → STATUS: needs-api
   с точной формулировкой, чужое НЕ править.
4. Assert'ы HudChainUpdates НЕ ослаблять. Event Tick запрещён (канон B1).

## Читать разрешено
- UI\ChainBuilderWidget.h/.cpp, UI\ChainBuilderTests.cpp (read-only, CS4 регрессия),
  UI\RuneHudTests.cpp, UI\RuneHudWidget.* (свои/соседи)
- Characters\PlayerCharacter.h (read-only, точка хука :86 — только понять, не править)
- Скилл фикстур (ОБЯЗАТЕЛЬНО): C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Magic/*, Materials/*, Physics/*, Data/*, Characters/*, Levels/*.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены. using namespace — внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.UI.HudChainUpdates+Game.UI.HudInViewport+Game.UI.HudReflectsResonance+Game.UI.HudReflectsVoid+Game.UI.ChainBuilder.LockedBelow200+Game.UI.ChainBuilder.FifteenSlots+Game.UI.ChainBuilder.TruncatesEmpty+Game.UI.ChainBuilder.PreviewMatchesApply+Game.UI.ChainBuilder.BlocksAim
NOTE: ≤1 строка (корень: UFUNCTION / pending kill / чужая зона)