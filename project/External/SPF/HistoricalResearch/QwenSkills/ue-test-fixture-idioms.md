# UE Test Fixture Idioms — Sangius Terra

Активация: написание ЛЮБОГО automation-теста в этом проекте.
Источник: Задача.txt §4 (сессия 2026-11-20). Уроки CR3 и MAT-C2: оба оказались
ошибками теста, а не кода. Прежде чем чинить production — проверь харнесс
по пунктам 1, 2, 5, 7, 8.

## 1. Chaos:solver не степается голым World->Tick

Обязательная последовательность вокруг тика:

```cpp
Scene->SetUpForFrame(&Gravity, Dt, 0, 1, Dt, 1, false);
Scene->StartFrame();
// ... тик мира ...
Scene->WaitPhysScenes();
Scene->EndFrame();
```

Голый `World->Tick` НЕ степает solver — контакты/острова сна не обновятся.

## 2. ++GFrameCounter ПЕРЕД каждым тиком

Ссылки: TimerManager.h:466, TickTaskManager.cpp:624.
Без инкремента таймеры тикают ровно один раз за всю сессию теста.

## 3. dt = 0.1, не 1.0

Большие dt клампятся движком: 1.0 доставлял 0.4. Фиксированный шаг 0.1.

## 4. PreSolve/PostSolve-callback

Любой callback ОБЯЗАН иметь no-op override:

```cpp
virtual void OnPreSimulate_Internal() override {}
```

Ссылка: FPhysicsSolverBase.cpp:492-500.

## 5. ULocalPlayer в automation

`CreateLocalPlayer` в automation нельзя. Правильно:

```cpp
ULocalPlayer* LP = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
PC->SetPlayer(LP);
```

## 6. Уникальные имена миров

NAME_None → fatal LevelActor.cpp:586. Каждый тестовый мир — с уникальным именем.

## 7. Transient-мир

После создания transient-мира: `GetWorldSettings()->NotifyBeginPlay()`.

## 8. Root-компонент обязателен

Без root-компонента spawn-трансформ теряется (Actor.cpp:4305-4325),
`GetActorLocation()` вернёт 0. У каждого спавнящегося актора — root.