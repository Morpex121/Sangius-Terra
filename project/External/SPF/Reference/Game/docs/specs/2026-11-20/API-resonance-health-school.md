# Спека API-долг — публичные делегаты резонанса/HP + школа руны + RefundChannel

Ты — одноразовая подсессия. Задача §8: «обнаружена потребность в чужом API — делать
ПУБЛИЧНЫЙ сразу, не friend-хук». Это узкое исключение из «Runes больше никому»:
только аддитивный публичный API, НИКАКОГО изменения поведения/баланса.

## Зона владения (явное исключение, писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Runes\
- ResonanceComponent.h/.cpp
- HealthComponent.h/.cpp
- RuneTypes.h (ТОЛЬКО если lookup школы уже там и не публичен — минимальная правка)
Больше ничего. Data/*, UI/*, Magic/* — чужие (UI-подсессия B1 сама подключится после).

## Читать разрешено
- Свои файлы зоны + Runes\RuneCasterComponent.h (read-only: паттерн friend-хука CS3 refund,
  который должен стать публичным RefundChannel)
- Data\RuneData.h, Data\RuneDataRegistry.h (read-only: TrueName/Element уже есть)
- Скилл фикстур: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Аддитивно: новые делегаты/геттеры/методы; существующие сигнатуры и поведение НЕ менять.
  Broadcast в существующих точках мутации, без новых побочных эффектов.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  ResonanceComponent.cpp большой — целиком не писать. Массовые regex запрещены.
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной).
- Assert'ы существующих тестов не ослаблять, тесты не править. Отчёт ровно 4 строки.

## Задача (потребности B1, проверены оркестратором)
1. UResonanceComponent: публичный multicast-делегат изменения резонанса
   (имя по конвенции существующих делегатов компонента, например OnResonanceChanged;
   параметры: текущий/максимум или без параметров — по стилю компонента).
   Broadcast во ВСЕХ точках мутации: Recover, AddVoidEnergy, TrySpend и любых других
   (найди их чтением .cpp; OnOverload сейчас НЕ покрывает эти пути — в этом долг).
   Void-мутации тоже должны уведомлять (B1 ловит порог Void>5).
2. UHealthComponent: публичный OnHealed (зеркало существующего OnDamaged), broadcast при лечении.
3. Школа/имя руны для HUD: проверить, есть ли уже публичный ERuneId→EElement lookup
   (RuneTypes.h/RuneMatrix). Если нет — добавить публичный статический геттер в RuneTypes.h
   (минимально). Имя руны — URuneData.TrueName (уже есть, не дублировать).
   Цвет школы — презентация, делает UI сам, здесь НЕ делать.
4. UResonanceComponent::RefundChannel(float) — публичный частичный дренаж канала
   (известный долг §8; CS3 refund сейчас через friend-хук кастера). Если существующая
   private-логика дренажа тривиально оборачивается — сделать публичный метод;
   если требует нового поведения — NOTE и не делать (стоп-лосс).

## Тесты
Новые не обязательны: API проверят HUD-тесты B1 и существующие Runes-тесты (регрессия —
основная сессия). Если добавишь минимальный smoke-тест делегата — в своей зоне
(Runes/ResonanceApiTests.cpp), имена Game.Runes.Api.*.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена новых тестов через +, либо «регрессия существующих»>
NOTE: ≤1 строка (что не сделано и почему)