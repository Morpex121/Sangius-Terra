# Спека C / D2 (PH3b) — ThermalShock и морозное растрескивание через ТОТ ЖЕ порог

ПРЕДУСЛОВИЕ: D1b прогнан (FractureThreshold/FragmentBound зелёные) — основная
сессия запускает после подтверждённого прогона. Ты — одноразовая подсессия,
один гейт. Пишешь код и тесты своей зоны. НЕ собираешь, НЕ коммитишь, НЕ гоняешь
тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\
- Materials\FractureGC.h/.cpp — расширение (или новый Materials\FractureGCFrost.h/.cpp)
- Materials\FractureFrostTests.cpp — новый файл тестов
Помощники с префиксом FractureGC* / FractureFrost*.

## Читать разрешено (read-only)
- Materials\FractureGC.h — готовый API D1: FractureGCEffectiveThreshold(Profile, T),
  FractureGCShouldFracture(bCastFractured, ThermalShockLoad, Profile, T) и перегруз
  от FRuneEffectPackage, FractureGCSpawnFragments (cap 32, terrain не трогает)
- Materials\MaterialProfile.h — bCracksWhenFrozen, bIsFreezable, Porosity (D5),
  BrittlenessResponse, tensile_strength (имена сверь с заголовком)
- Materials\MaterialStateComponent.h — ShouldFracture(float ThermalShock), GetPhase()
- Materials\MaterialContactReactions.h — где живёт замерзание (read-only; НЕ править)
- Materials\FractureGCTests.cpp — фикстуры D1b (world-context, иерархия GC)
- Скилл фикстур (ОБЯЗАТЕЛЬНО):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Levels/*, Physics/*, Data/*, MaterialProfile.*,
  MaterialContactReactions.*, ThermalPropagationSubsystem.*.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — через временный .ps1-файл. Массовые regex запрещены.
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз). Assert'ы не ослаблять. Отчёт ровно 4 строки.

## Модель (канон учтён, не пересматривать)
КОМПОЗИЦИЯ существующих флагов, минимум нового кода:
1. Термошок-нагрузка (ThermalShock из каста/градиента) идёт в СУЩЕСТВУЮЩИЙ
   FractureGCShouldFracture — тот же эффективный порог при текущей T, тот же cap 32.
   Новый порог/новая модель разрушения НЕ вводятся.
2. Морозное растрескивание: вода (bIsFreezable) замерзает в контакте с породой
   (bCracksWhenFrozen, Porosity > 0) → нагрузка термошока → то же решение разрушения.
   Величина нагрузки — явная константа C++ «tuning placeholder» (физика давления
   льда +9% объёма — это E7, НЕ этот гейт).
3. Нет замерзания → нет нагрузки. Non-porous (Porosity=0) → нет трещины.
   Флаг bCracksWhenFrozen=false → нет трещины. Всё из данных, не из имени материала.
4. Production-хук в событие замерзания живёт в MaterialContactReactions (чужой файл):
   если публичной точки подключения нет — публичный вход FractureGC* + NOTE/needs-api,
   чужое НЕ править. Тесты доказывают композицию на реальных контактах графа.

## Тесты (написать, основная прогонит сама) — Materials\FractureFrostTests.cpp
- Game.Materials.ThermalShockFracture — нагрузка термошока > порога при T → разрушение
  тем же путём, что D1 (обломки реальные, cap соблюдён)
- Game.Materials.FrozenCracksDataDriven — порода bCracksWhenFrozen + замерзающая вода
  в контакте → трещина; bCracksWhenFrozen=false → нет
- Game.Materials.NonPorousNoCrack — Porosity=0 → трещины нет при тех же условиях
- Game.Materials.NoFreezeNoCrack — вода не замерзает (T выше точки замерзания) → нет
Фикстуры: скилл целиком + world-context идиом D1b; тела RegisterMaterial, реальный контакт.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Materials.ThermalShockFracture+Game.Materials.FrozenCracksDataDriven+Game.Materials.NonPorousNoCrack+Game.Materials.NoFreezeNoCrack
NOTE: ≤1 строка (нужен ли production-хук в MaterialContactReactions — needs-api)