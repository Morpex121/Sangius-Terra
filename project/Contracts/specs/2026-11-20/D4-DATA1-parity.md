# Спека D4 / DATA-1 — данные в production, parity-first

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируешь репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\
- Data\* (свои файлы целиком)
- Runes\RuneEffects.cpp — ТОЛЬКО switch-регион ApplyRuneById (строка ~329 и ниже)
- Runes\FieldState.h — ТОЛЬКО inline-switch регион среды
Остальные файлы Runes/ — чужие, не править.

## Читать разрешено
- Своя зона + Runes\RuneEffects.h (read-only)
- Materials\MaterialProfile.h (read-only, FMaterialProfile)
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Чужой файл не править → STATUS: needs-api / DEPENDENCY.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  RuneEffects.cpp большой — целиком НЕ писать. Массовые regex запрещены (слепая замена
  EFailure:: сломала 14 мест и стоила суток). Помощники с префиксом файла (DataParity*).
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Контекст
Проект Sangius Terra, UE 5.8. 44 руны (ERuneId), ассеты URuneData в
Content/SangiusTerra/Data/Runes/ (44/44). 4402 материала UMaterialData в
Content/SangiusTerra/Data/Materials/ (= CSV, сверка завершена). Реестры:
Data\RuneDataRegistry.h, Data\MaterialData.h. Production сейчас: эффекты рун —
switch в RuneEffects.cpp ApplyRuneById; среда — inline-switch в FieldState.h.
Ассеты читают только тесты и python-импортёр. По отчёту 19.11 DATA-1 был «в работе» —
СНАЧАЛА проверь текущее состояние своих файлов: возможно, часть уже сделана. Не дублировать.

## Задача (порядок обязателен: parity-first)
1. Написать parity-тесты: для всех 44 рун × репрезентативные среды сравнить
   результат текущего switch с результатом из данных ассета (URuneData / UMaterialData).
2. Только когда parity зелёный (по отчёту основной) — удалять switch, переводя
   production на данные. В этом гейте: тесты + минимальный data-path,.switch не удалять
   до подтверждения parity основной сессией.
3. Расхождение parity → STATUS: blocked + NOTE какое именно (это дизайн-вопрос,
   не баг: не «чинить» данные под код или код под данные, не выбирать «разумное по умолчанию»).

## Тесты (написать, основной прогонит сам)
Новый файл Data\DataParityTests.cpp:
- Game.Data.RuneEffectsParity — 44 руны: switch == данные URuneData
- Game.Data.EnvironmentParity — среды: inline-switch FieldState.h == данные UMaterialData
Фикстуры: скилл фикстур (уникальные имена миров, NotifyBeginPlay, ++GFrameCounter, dt=0.1).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (при blocked — конкретное расхождение parity)