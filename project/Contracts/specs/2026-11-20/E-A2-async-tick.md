# Спека E / A2 — async physics tick, фиксированный шаг (гейт стабильности)

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\PhysicsAsyncTickTests.cpp (новый).
Помощники с префиксом PhysicsAsync*. Чужие файлы в Physics (PhysicsUnitsTests.cpp,
PhysicsMassInertiaTests.cpp, EM*) НЕ трогать. Конфиг DefaultEngine.ini НЕ менять.

## Читать разрешено (read-only)
- Runes\RunePhysicsWorldSubsystem.h (GT-публикация полей), Runes\RuneFieldChaos.h
  (паттерн atomic FAdmission — образец async-safe публикации)
- Публичные заголовки движка для сигнатур SetAsyncPhysicsTickEnabled / фикс-шага —
  точечно, без исследования внутренностей.
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Образец харнесса: Physics\PhysicsUnitsTests.cpp (read-only; структура сцены,
  свои помощники — с префиксом PhysicsAsync*).

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Чужой файл не править → STATUS: needs-api.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Контекст (канон учтён, не пересматривать)
Async physics tick (SetAsyncPhysicsTickEnabled) даёт фиксированный timestep и
стабильность SI-леджера. ВНИМАНИЕ (факт C0): Stellar и EM публикуют поля с GT
(SetStellarField задаёт Gravity/Temperature/Entropy/TimeRate; Lorentz читает
StellarField.MagneticField каждый тик). При async они обязаны публиковать atomic
FAdmission как RuneFieldChaos, иначе гонка. Они НЕ готовы → в production async
для них НЕ включать (конфиг не менять), зафиксировать долг в NOTE.
Гейт этого подгейта — стабильность async на ЧИСТОМ тестовом мире без EM/Stellar.

## Подтверждённый API (RESEARCH-скилл, строки проверены)
Скилл: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-async-physics-58.md — прочитать.
- Enable: UPhysicsSettings::bTickPhysicsAsync (PhysicsSettings.h:333) +
  AsyncFixedTimeStepSize (:337). Читаются В CTOR FPhysScene_Chaos (PhysScene_Chaos.cpp:549)
  → выставлять GetMutableDefault<UPhysicsSettings>() ДО CreateWorld соответствующего мира.
- Per-component: UActorComponent::SetAsyncPhysicsTickEnabled (ActorComponent.h:1435).
- WaitPhysScenes дренирует async-солверы через WaitOnPendingTasks_External
  (ChaosScene.cpp:579–598) → scene-frame идиом синхронизирует async.
- Не подтверждено: runtime-клампинг AsyncDt, покадровый диспатч — проверить поведением
  в тесте (счётчик шагов/изменение позиции), не исследованием.
- Фикстура: sync-мир создать при bTickPhysicsAsync=false, async-мир — при true и
  AsyncFixedTimeStepSize=0.1; после теста ВОССТАНОВИТЬ дефолты settings (глобальный mutable).

## Задача
Game.Physics.AsyncTickStable — 1000 шагов async vs sync, энергия/позиции не дрейфуют:
1. Два transient-мира (уникальные имена), одинаковый спавн: куб 1 кг, начальная
   скорость, гравитация дефолт -980 см/с² (не менять), root-компонент.
2. Мир A: sync, мир B: async (SetAsyncPhysicsTickEnabled — точную сигнатуру найти
   в публичном заголовке). Фиксированный dt=0.1, 1000 шагов.
3. Харнесс: scene-frame идиом (SetUpForFrame/StartFrame/World->Tick/WaitPhysScenes/
   EndFrame), ++GFrameCounter перед каждым тиком. WaitPhysScenes синхронизирует
   async-солвер.
4. Сравнить финальные позицию/скорость/кинетическую энергию A и B: допуск 1e-3
   относительный (ловит порядки и дрейф; не ослаблять). Плюс проверка, что async
   реально степался (счётчик шагов солвера / изменение позиции, не замирание).
5. Если async в automation не степается детерминированно (движок требует engine
   loop) — STATUS: blocked + NOTE что установлено (две попытки максимум, ANTI-LOOP),
   НЕ ослаблять assert и не подменять sync-ом.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (долг: production async отложен до atomic-публикации EM/Stellar)