# Спека RESEARCH — точный API async physics tick в UE 5.8

Ты — RESEARCH-подсессия. Продукт — СКИЛЛ (markdown), НЕ код. Только чтение исходников
движка и точечные grep. НЕ собирай, НЕ коммить, НЕ гоняй тесты, НЕ запускай редактор.

## Бюджет
12 вызовов инструментов суммарно. Дальше — скилл с тем, что установлено, и NOTE что не найдено.
ANTI-LOOP: две неудачные попытки одного поиска — стоп, записать обе.

## Контекст (установлено подсессией A2, needs-api)
- SetAsyncPhysicsTickEnabled отсутствует в PhysicsInterface.h и PhysScene_Chaos.h UE 5.8.
- В Physics/Experimental найдены RegisterAsyncPhysicsTick* / EnableAsyncPhysicsTickCallback.
- Подсказка A2: точечный grep PhysScene.h / World.h.
- Кандидат: плагин Engine/Plugins/Experimental/ChaosRigidPhysicsAsync (замечен оркестратором).
- Цель downstream-гейта A2: Game.Physics.AsyncTickStable — 1000 шагов dt=0.1 async vs sync
  в automation-фикстуре (transient world, scene-frame идиом, WaitPhysScenes), без дрейфа.

## Движок
C:\Program Files\Epic Games\UE_5.8\Engine\Source\
Кандидаты для точечного grep (имена символов, не широкий скан):
- Runtime/Engine/Public/Physics/PhysScene.h, PhysScene_Chaos.h
- Runtime/Engine/Classes/Engine/World.h, PhysicsSettings.h
- Runtime/Experimental/Chaos/Public/Chaos/*.h (Async*)
- Plugins/Experimental/ChaosRigidPhysicsAsync/Source/**/Public/*.h
- Runtime/Engine/Public/Physics/PhysicsInterface.h

## Ответить (скилл .qwen/skills/ue-async-physics-58.md в корне репо C:\Users\Hasee\Desktop\projekt\Game\)
1. Точная enable-сигнатура async fixed-step physics в 5.8: класс, метод, аргументы,
   заголовок, строка. Если это cvar — точное имя и где читается. Если плагин — какой
   и что включать в uproject/Build.cs.
2. Как async степается в automation: нужен ли engine loop, синхронизирует ли
   WaitPhysScenes async-солвер, есть ли явный StepAsync/Flush. Сигнатуры + строки.
3. Фиксированный шаг: где задаётся dt async-тика, клампится ли.
4. Минимальный рецепт для A2-фикстуры (5–10 строк псевдокода с реальными именами API).
5. Что НЕ найдено/не подтверждено — честно.
Каждый факт — путь к заголовку + строка. Без доказательной строки — пометка «не подтверждено».

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ проекта (кроме этой спеки).
- Скилл писать ЦЕЛИКОМ разрешено (новый файл, markdown, не код модуля).
- Отчёт: STATUS/FILES/TESTS/NOTE (4 строки) + путь скилла. Код в чат не выводить.