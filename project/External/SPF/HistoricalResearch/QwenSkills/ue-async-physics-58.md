---
name: ue-async-physics-58
description: Точный API async fixed-step physics в UE 5.8 (enable, stepping, dt) для гейта Game.Physics.AsyncTickStable; каждый факт с путём и строкой движка, неподтверждённое помечено.
---

# UE 5.8 — async fixed-step physics (Chaos): API для гейта AsyncTickStable

RESEARCH-подсессия 2026-11-20. Движок: `C:\Program Files\Epic Games\UE_5.8`.
Пути ниже относительно `Engine\Source\`, если не указано иное. Метод: точечные grep по
именам символов + чтение заголовков/реализаций. Бюджет 12/12 вызовов исчерпан.
Спека: `Game/docs/specs/2026-11-20/RESEARCH-async-api.md`.

## 1. Enable-сигнатура

Глобальный переключатель — UPROPERTY, не cvar и не отдельный метод сцены:

- `UPhysicsSettings::bTickPhysicsAsync` —
  `Runtime/Engine/Classes/PhysicsEngine/PhysicsSettings.h:333`
  (`UPROPERTY(config, EditAnywhere, Category=Framerate)`, комментарий «experimental»).
- `UPhysicsSettings::AsyncFixedTimeStepSize` — `PhysicsSettings.h:337`
  (`editcondition = "bTickPhysicsAsync"`). Дефолт `1.f/30.f` —
  `Runtime/Engine/Private/PhysicsEngine/PhysicsSettings.cpp:25`.
- Где читается: конструктор `FPhysScene_Chaos` передаёт в `FChaosScene` (Super)
  `UPhysicsSettings::Get()->bTickPhysicsAsync ? UPhysicsSettings::Get()->AsyncFixedTimeStepSize : -1` —
  `Runtime/Engine/Private/PhysicsEngine/Experimental/PhysScene_Chaos.cpp:549`
  (сам конструктор начинается со строки 543).
  ⇒ настройки выставлять ДО создания мира/сцены. Что смена настроек на живой сцене
  не перестраивает её — вывод из места чтения, отдельной строкой не подтверждено.
- Per-component enable: `UActorComponent::SetAsyncPhysicsTickEnabled(bool bEnabled)` —
  `Runtime/Engine/Classes/Components/ActorComponent.h:1435`; реализация —
  `Runtime/Engine/Private/Components/ActorComponent.cpp:1857` (вызывает
  `RegisterAsyncPhysicsTickEnabled(bEnable)` :1862, ставит флаг :1865).
  Флаг `bAsyncPhysicsTickEnabled` — `ActorComponent.h:407`; событие
  `AsyncPhysicsTickComponent` / Blueprint `ReceiveAsyncPhysicsTick` — `ActorComponent.h:1373`.
  Регистрация при RegisterComponent — `ActorComponent.cpp:1835–1837`,
  `RegisterAsyncPhysicsTickEnabled(bool)` — `ActorComponent.h:1449`, impl `ActorComponent.cpp:1842`.
- Per-actor: `AActor::bAsyncPhysicsTickEnabled` —
  `Runtime/Engine/Classes/GameFramework/Actor.h:699`; событие — `Actor.h:2182`;
  регистрация — `Runtime/Engine/Private/Actor.cpp:1734` (дефолт false — `Actor.cpp:283`).
- Scene-level API: `FPhysScene_Chaos::RegisterAsyncPhysicsTickComponent(UActorComponent*)` /
  `Unregister...` / `RegisterAsyncPhysicsTickActor(AActor*)` / `Unregister...` —
  `Runtime/Engine/Public/Physics/Experimental/PhysScene_Chaos.h:142–146`;
  `EnqueueAsyncPhysicsCommand(int32 PhysicsStep, UObject* OwningObject, const TFunction<void()>& Command, const bool bEnableResim = false)` —
  `PhysScene_Chaos.h:148`.
- Подтверждение A2: `SetAsyncPhysicsTickEnabled` в `PhysicsInterface.h`/`PhysScene_Chaos.h`
  действительно нет — метод живёт на `UActorComponent` (см. выше).
- cvar: не найден (grep `p.AsyncPhysics|AsyncPhysicsTickEnabled|AsyncFixedTimeStep` по
  Runtime/Engine дал только UPROPERTY/поля/чтения настроек). Пометка: не подтверждено, что cvar существует.
- Плагин `ChaosRigidPhysicsAsync` СУЩЕСТВУЕТ:
  `Engine\Plugins\Experimental\ChaosRigidPhysicsAsync\ChaosRigidPhysicsAsync.uplugin` (найден glob).
  Содержимое (модули, Build.cs, что добавляет сверх `bTickPhysicsAsync`) НЕ читано — не подтверждено.
  Для гейта достаточно engine-пути через `bTickPhysicsAsync`; необходимость плагина не доказана.

## 2. Как async степается / синхронизируется в automation

- `FChaosScene::WaitPhysScenes()` — объявление
  `Runtime/PhysicsCore/Public/Chaos/ChaosScene.h:122`; реализация
  `Runtime/PhysicsCore/Private/ChaosScene.cpp:579–598`. Ключевое (доказательные строки):
  - :581–585 — ждёт `CompletionEvents` через
    `FTaskGraphInterface::Get().WaitUntilTasksComplete(CompletionEvents, ENamedThreads::GameThread)`.
  - Комментарий :587–590 (дословно): в async-режиме (`IsUsingAsyncResults()==true`)
    `AdvanceAndDispatch_External` намеренно возвращает событие ПРОШЛОГО кадра; новые
    async-задачи в `CompletionEvents` не трекаются.
  - :591–597 — поэтому 5.8 явно дренирует async: для каждого солвера
    `if (Solver && Solver->IsUsingAsyncResults()) Solver->WaitOnPendingTasks_External();`.
  ⇒ **WaitPhysScenes синхронизирует async-солвер** (в 5.8 есть явный async-drain, не только CompletionEvents).
- Диспатч async-задач — `AdvanceAndDispatch_External` (упомянут в комментарии
  `ChaosScene.cpp:587`). Кто вызывает его покадрово (engine loop / TickPhysScene) —
  не прочитано, не подтверждено. Явного `StepAsync` в заголовках не найдено.
- `FPhysScene_Chaos::StartAsync()` — `PhysScene_Chaos.h:261`, реализация
  `PhysScene_Chaos.cpp:2345`. Тело НЕ читано — поведение не подтверждено.
- `FPhysScene_Chaos::EnableAsyncPhysicsTickCallback()` — private, `PhysScene_Chaos.h:452`,
  реализация `PhysScene_Chaos.cpp:2826`. Тело НЕ читано. Известно: деструктор
  `FPhysScene_Chaos` освобождает `AsyncPhysicsTickCallback` через
  `SceneSolver->UnregisterAndFreeSimCallbackObject_External(AsyncPhysicsTickCallback)` —
  `PhysScene_Chaos.cpp:~609` (строка выведена отсчётом от смещения чтения, ±2).
- `FPhysScene_Chaos::OnStartFrame(float InDeltaTime)` — `PhysScene_Chaos.h:~253`
  (строка выведена обратным отсчётом от grep-якоря `StartAsync` :261, ±2).
- Вывод для фикстуры: async степается кадровым циклом движка; в automation-фикстуре
  на каждый шаг нужен кадр мира/сцены (существующий scene-frame идиом A2) +
  `WaitPhysScenes()` как подтверждённая точка синхронизации. Точный покадровый
  tick-вызов данным исследованием не верифицирован.

## 3. Фиксированный dt

- Путь значения: `AsyncFixedTimeStepSize` (`PhysicsSettings.h:337`) → конструктор
  `FPhysScene_Chaos` (`PhysScene_Chaos.cpp:549`) → `FChaosScene` → солверный `AsyncDt`.
  Read-back: `FPhysicsSolverBase::GetAsyncDeltaTime() const { return AsyncDt; }` —
  `Runtime/Experimental/Chaos/Public/Chaos/Framework/PhysicsSolverBase.h:638`.
- Дефолт 1/30 (`PhysicsSettings.cpp:25`); для гейта dt=0.1 задавать явно.
- Клампинг: у самого `AsyncFixedTimeStepSize` НЕТ ClampMin/ClampMax в meta
  (`PhysicsSettings.h:336`, только editcondition). Runtime-клампинг async dt —
  не подтверждено (не найден). Смежное: `MaxPhysicsDeltaTime` — `PhysicsSettings.h:321`
  (ClampMax 1.0), `MinPhysicsDeltaTime` — :317; это sync-путь.
  `PlayerController.cpp:6702–6716` читает `AsyncFixedTimeStepSize`, при
  `IsNearlyZero` — фолбэк на `Solver->GetAsyncDeltaTime()` (:6711, проверка :6716).
- `bSubsteppingAsync` — `PhysicsSettings.h:329` (experimental). Для чистого
  fixed-step сравнения рекомендуется false (рекомендация, не требование движка).

## 4. Минимальный рецепт для A2-фикстуры (AsyncTickStable, 1000 шагов dt=0.1)

Псевдокод, реальные имена API:

```
UPhysicsSettings* S = UPhysicsSettings::Get();
S->bTickPhysicsAsync = true;          // PhysicsSettings.h:333
S->AsyncFixedTimeStepSize = 0.1f;     // PhysicsSettings.h:337; читается в ctor FPhysScene_Chaos (PhysScene_Chaos.cpp:549)
S->bSubsteppingAsync = false;         // PhysicsSettings.h:329
// transient world + actor с UPrimitiveComponent(SimulatePhysics) создавать ПОСЛЕ настроек
Comp->SetAsyncPhysicsTickEnabled(true); // ActorComponent.h:1435 — если нужны async-колбэки компонента
for (int32 i = 0; i < 1000; ++i) {
    /* кадр мира/сцены — существующий scene-frame идиом фикстуры A2 */
    Scene->WaitPhysScenes();          // ChaosScene.h:122; async-drain WaitOnPendingTasks_External (ChaosScene.cpp:591–597)
}
// sync-прогон: bTickPhysicsAsync=false, тот же dt=0.1 на кадр (MaxPhysicsDeltaTime>=0.1,
// bSubstepping=false — чтобы sync тоже шагнул ровно 0.1); сравнить позиции без дрейфа.
```

Оговорки: точный tick-вызов кадра в фикстуре не верифицирован этим исследованием —
брать существующий идиом A2; `WaitPhysScenes` — подтверждённая точка синхронизации.
Равенство sync/async при dt=0.1 зависит от того, что sync-прогон тоже шагует ровно
0.1 (вывод, не доказательная строка движка).

## 5. Что НЕ найдено / не подтверждено (честно)

1. cvar включения async — не найден; включение через `UPhysicsSettings::bTickPhysicsAsync`.
2. Содержимое плагина ChaosRigidPhysicsAsync (модули, Build.cs, назначение) — не читано;
   подтверждено только наличие `.uplugin`.
3. Тела `FPhysScene_Chaos::StartAsync` (cpp:2345) и `EnableAsyncPhysicsTickCallback`
   (cpp:2826) — не читаны; известны только объявления и места реализаций.
4. Вызывающий код покадрового диспатча async-задач (`AdvanceAndDispatch_External`) — не найден/не прочитан.
5. Runtime-клампинг `AsyncDt` — не подтверждено.
6. Строки `OnStartFrame` (~253) и деструктора (~609) в `PhysScene_Chaos.h/.cpp` —
   выведены отсчётом от якорей, погрешность ±2; остальные строки подтверждены grep/чтением.
7. Журнал поиска плагина: попытка 1 — glob
   `Plugins/Experimental/ChaosRigidPhysicsAsync/Source/**/Public/*.h` → 0 файлов
   (раскладка не совпала с шаблоном); попытка 2 — glob
   `Plugins/**/ChaosRigidPhysicsAsync*/**/*.uplugin` → найден. ANTI-LOOP не сработал
   (вторая попытка успешна).
