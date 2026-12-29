# Спека FIX-WORLD — минимальные compile-фиксы чужого острова World/ZoneState

Ты — одноразовая микро-подсессия. Задача: сделать чужой некогда не компилировавшийся
код компилируемым МИНИМАЛЬНЫМИ правками, БЕЗ изменения поведения. Это foreign_compile_error
(файлы добавлены 19.11 16:36/16:41 после последней зелёной сборки 16:21, ни разу не собирались).

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\World\
- ZoneSaveGame.h/.cpp, ZoneStateSubsystem.h/.cpp, ZonePersistenceTests.cpp
Больше НИЧЕГО. Остальные модули — чужие.

## Доказанная ошибка (UHT, лог C:/Temp/ue-runs/build-20261120-165358.log:9)
ZoneSaveGame.h(64): Error: The type 'TArray<FZoneChangeRecord>' can not be used as a value in a TMap.
UPROPERTY TMap<FName, TArray<FZoneChangeRecord>> Zones — UHT не поддерживает вложенные контейнеры.

## Задача
1. Минимальный стандартный фикс: обернуть TArray в USTRUCT-значение, например
   FZoneChangeRecordList { UPROPERTY() TArray<FZoneChangeRecord> Records; },
   TMap<FName, FZoneChangeRecordList> Zones. Обновить использования в .cpp и тестах
   (минимально, сохраняя семантику zone->records).
2. Прочитать остальные 4 файла зоны: найти такие же UHT-невалидные UPROPERTY
   (вложенные контейнеры, TMap value-типы без USTRUCT, сырые UObject* без UPROPERTY)
   и минимально исправить.
3. Unity-гигиена (канон §15.2): помощники с префиксом файла (ZoneSave*/ZoneState*),
   using namespace только внутри функции, EResult/EFailure/FResult квалифицировать.
   Include-пути проверить (файлы могли не нести транзитивных include).
4. НЕ менять поведение/логику персистентности, НЕ развивать WD3, НЕ ослаблять assert'ы
   тестов, НЕ удалять файлы. Если фикс требует изменения поведения/дизайна —
   STATUS: blocked + NOTE что именно.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ собирай, НЕ коммить, НЕ гоняй тесты, НЕ запускай редактор.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  ZonePersistenceTests.cpp ~12 КБ — целиком не писать. Массовые regex запрещены.
- Стоп-лосс: 5 запросов (+3 один раз).
- Отчёт ровно 4 строки: STATUS / FILES / TESTS / NOTE. Код в чат не выводить.