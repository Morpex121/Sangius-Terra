# Спека B / C2 (EM1b) — Lightning вызывает InjectCurrent вместо мгновенного урона

ПРЕДУСЛОВИЕ: гейт EM1 (C1) зелёный — основная сессия запускает эту подсессую только
после подтверждённого прогона Game.Physics.EM.* (RESULT=0).

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты. НЕ собираешь, НЕ коммитишь,
НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\
- Magic\CanonicalSpells.h/.cpp — ОДНА точка вызова: спелл Lightning. Больше в Magic НЕ править.
- Physics\EMLightningTests.cpp (новый файл тестов).
Помощники с префиксом EMLightning*.

## Читать разрешено (read-only)
- Physics\EMNetworkSubsystem.h — InjectCurrent(AActor*, float Amperes, float Seconds),
  GetNodeCharge, земля Soil/Water
- Magic\CanonicalSpells.h/.cpp (своя зона), Magic\CastPipeline.h (как вызывается спелл)
- Runes\FieldState.h, Materials\ThermalPropagationSubsystem.h (RegisterMaterial)
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/* (старый молния-путь RunePhysicsComponent StoredCharge>10 — долг,
  не удалять и не править), Physics/EMNetworkSubsystem.* (готовый C1), другие Magic-файлы.
- Чужой файл не править → STATUS: needs-api.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной).
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Модель (канон учтён)
Молния — ИМПУЛЬС ТОКА, не sustained и не мгновенный урон. E = R·∫I²dt (нагрев — C3,
здесь только инжекция). Канонический спелл Lightning (фиксированная цена, канон §7)
вызывает InjectCurrent в цель. Числа импульса — явные константы в C++ с комментарием
«tuning placeholder» (гейты проверяют поведение, не ампераж). Заземление: Soil/Water — сток.

## Задача
1. В CanonicalSpells: Lightning вместо мгновенного урона вызывает
   UEMNetworkSubsystem::InjectCurrent(цель, ампераж, длительность). Одна точка вызова.
   Если текущая реализация Lightning наносит урон напрямую — заменить вызовом инжекции
   (урон от молнии теперь следует из физики сети, не из spell-кода).
2. Тесты Physics\EMLightningTests.cpp:
   - Game.Physics.EM.LightningInjects — каст Lightning в цель-проводник → инжекция
     зафиксирована в EM-подсистеме (ток/заряд узла появился), мгновенного урона от
     spell-кода нет
   - Game.Physics.EM.LightningGrounds — ток от инжекции стекает в заземлённый узел
     (Soil/Water) через сеть
Фикстуры: скилл целиком (scene-frame, ++GFrameCounter, dt=0.1, root-компоненты,
уникальные имена миров, NotifyBeginPlay); тела регистрировать RegisterMaterial;
цель и земля в контакте (граф должен видеть ребро).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка