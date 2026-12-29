# PIE-CLAW-DIAG 2026-11-30 — почему после claw дерево исчезает и нет осколков

Запрос владельца: «нет их визуально, я кастую claw, после чего дерево не видно в PIE».
Файл собран сессией LAB-VISIBLE (после гейта pass). Код в этой сессии НЕ менялся — только диагностика.
Источники: Game/Saved/Logs/Game.log (PIE владельца 19:13–19:15 и воспроизведение 19:23),
живой осмотр PIE через monolith, скриншоты HighresScreenshot00056–00059.png.

## 1. Выдержки из лога PIE владельца (Game.log, UTC 14.14–14.15)

Claw РЕЖЕТ (5 cut за сессию), осколки создаются:

```
:2853 PRODFRACTURE GC source=Actor_3 pieces=4 fragment=Actor_11
:2854 UNIVFRACT-CUT target=Actor_3 gc=1 point=X=611.283 Y=10.448 Z=183.026
:2855 RUNECAST hit=Actor_3 lead=42 n=1 effect=1
:2867 PRODFRACTURE GC source=Actor_4 pieces=4 fragment=Actor_12
:2878 PRODFRACTURE GC source=Actor_5 pieces=4 fragment=Actor_13
:2880 RUNECAST-PENETRATE lead=42 resonance=11.0 additional=2
:2884-2886 PRODFRACTURE GC crumble rootBroken=1  (x3)
:3504-3506 UNIVFRACT-CUT target=Actor_1 gc=1 (ещё один cut)
:4110-4112 UNIVFRACT-CUT target=Actor_7 gc=1 (медь на подиуме)
```

Промахи, которые ощущаются как «не режет»:

```
:3481 RUNECAST-ABORT nohit bHit=0 cam=(-1659,-156,153) end Z=34061   (прицел в небо)
:4018 RUNECAST hit=StaticMeshActor_13 lead=42 effect=0               (бортик бассейна = не-тело)
:4042 RUNECAST hit=StaticMeshActor_13 lead=42 effect=0
```

Огонь добирается до осколков и сжигает их (burnout скрывает):

```
:3606 FIRE-SPREAD src=Actor_2 dst=Actor_11 T=453.0K dist=1824cm
:3615 IGNITION Actor_11 T=453.0K
:3622 FIRE-SPREAD src=Actor_14 dst=Actor_12 ...
```

Вода: Isa работает (`:3046-3048 hit=Actor_10 lead=1 434988 J`, state=1).
Warning «Invalid Simulate Options» в момент cut — retirement источника
(FractureGC.cpp:1089 снимает коллизию с ещё симулирующего тела), косметика.

## 2. Воспроизведение в живом PIE (19:23, monolith start_pie + CastAtCursor)

Один горизонтальный проникающий каст срезал 3 дерева:

```
:4545-4547 PRODFRACTURE GC source=Actor_3 pieces=4 fragment=Actor_11 / UNIVFRACT-CUT gc=1
:4559-4561 Actor_4 -> Actor_12
:4570-4572 Actor_5 -> Actor_13
:4576-4578 PRODFRACTURE GC crumble rootBroken=1 (x3)
```

Живой осмотр через ~10 с и повторно через ~2–3 мин (run_python, PIE world):

```
SRC Actor_3 actorHidden=True  [Cylinder hidden=True, SM_Tree_Fracture hidden=False]
SRC Actor_4 actorHidden=True  [то же]
SRC Actor_5 actorHidden=True  [то же]
GC Actor_11 loc=(610,0,154)  extent=(140,140,1397) actorHidden=False gcHidden=False
           sim=True col=QUERY_AND_PHYSICS mat=M_HP_Tree_Trunk vis=True
GC Actor_12 loc=(2110,0,154) extent=(140,140,1397) ... то же
GC Actor_13 loc=(3610,0,154) extent=(140,140,1397) ... то же
(повторный осмотр: loc и extent ТЕ ЖЕ — нулевое смещение за минуты)
```

Скриншоты 00056–00059: камера не удалось навести на линию срезанных деревьев
(ограничение инструментария, не факт о рендере). Визуальный факт — со слов владельца:
после claw на месте дерева НИЧЕГО (ни кроны, ни ствола, ни осколков).

## 3. Теория

T1 (главная). Runtime-built GC-фрагменты проходят все флаг-проверки, но в реальном
RHI-PIE НЕ рендерятся и НЕ двигают частицы. Факты: владелец не видит ничего на месте
дерева; при rootBroken=1 и sim=True осколки не сместились ни на сантиметр за минуты
(28-метровые куски ствола обязаны опрокинуться за секунды). Автоматика LAB-VISIBLE
гоняется под -nullrhi и проверяет ФЛАГИ (visible=1 = !bHidden), а не пиксели и не
трансформы частиц — поэтому гейт зелёный, а PIE пустой. Кандидаты внутри GC-ядра
(запретная зона этой сессии): (a) render data runtime-коллекции не попадает в scene
proxy; (b) cluster union (ClusterGroupIndex, FractureGC.cpp:650-651) держит листья
кинематикой/сном, и crumble rootBroken=1 не освобождает динамические частицы;
(c) оба. Различить — отдельная миссия с RHI и introspection прокси.

T2. Retirement прячет ВЕСЬ actor источника (RunePhysicsComponent.cpp:1164), включая
authored-визуал кроны (ребёнок Cylinder-носителя). Крона исчезает мгновенно по дизайну.
В сумме с T1: «дерево было — дерева нет, ничего не появилось».

T3. «Claw не режет» отчасти прицел: крона NoCollision (LAB-STABLE), трассу держит только
тонкий ствол-цилиндр D=0.1H. Прицел в листву проходит насквозь → пол/небо (:3481);
каст по не-телу (бортик) → effect=0 (:4018). Сами cut происходят (5+3 в логах).

T4. Уцелевшие осколки наследуют огонь (FIRE-SPREAD dst=Actor_11/12/14) и сгорают →
burnout скрывает их (дизайн DebrisBurnsOut). Видимых обломков становится ещё меньше.

T5. pieces=4 всегда: носитель дерева = движковый Cylinder (LAB-PERF/NOHANG против
27445 осколков и hang PIE). Даже при рабочем рендере это 4 куска ствола, не «куски дерева».

## 4. Почему гейты это пропустили

Все LAB-* гейты принимали визуал только флагами под nullrhi; визуальная приёмка явно
отложена владельцу в PIE. Риск отложенного baked-GC гейта (AGENTS §7) реализовался:
runtime-коллекция ≠ authored GC-ассет по поведению в рендере/симуляции.

## 5. Варианты (решение владельца)

A. Снять запрет с GC-ядра на отдельную миссию: introspection render/proxy состояния
   runtime GC в RHI-PIE, чинить рендер и освобождение частиц. Риск: ядро.
B. Канонический отложенный путь (AGENTS §7, baked-GC gate): authored low-poly fracture
   меш с запечённым clustering на дерево/камень вместо runtime-коллекции. Engine-путь
   authored GC рендерится и симулирует в PIE по дизайну движка. Рекомендую.
C. Мелкий aim-assist (независимо): query-коллизия-прокси на кроне с передачей попадания
   стволу-телу. Чинит «не попасть в листву», НЕ чинит видимость осколков.

## 6. Запуск и evidence

Launch: open /Game/SangiusTerra/L_MaterialLab?game=/Script/Game.MaterialLabGameMode
Логи: Game/Saved/Logs/Game.log (строки выше); тесты LAB-VISIBLE:
Game/Saved/Logs/Tests-20261130-183914.log (:2770 fragments=1 simulating=1 visible=1;
:4028 ice cast=1 solid=1.000 BlockAll frozenFx=1).
Скрины: Game/Saved/Screenshots/WindowsEditor/HighresScreenshot00056-00059.png.
Код FractureGC/RunePhysics/GC-core в этой сессии не изменялся.