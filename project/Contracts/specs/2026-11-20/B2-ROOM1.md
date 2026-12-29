# Спека B2 / ROOM1 — играбельная комната 20×20 м

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируешь репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Levels\*
( Materials\Fracture* — тоже зона дорожки, но в этом гейте не нужна; не создавать. )

## Читать разрешено
- Levels\TestRoomGameMode.h/.cpp, Levels\TestRoomGameModeTest.cpp (существующий паттерн комнаты)
- Creature\CreatureData.h, Creature\DevourerBehaviorComponent.h,
  Creature\ScorpionBehaviorComponent.h, Creature\YearnerBehaviorComponent.h,
  Creature\CreatureFightTestFixtures.h (read-only, монстры CR4 уже готовы)
- Materials\MaterialProfile.h, Materials\MaterialRegistrySubsystem.h, Data\MaterialData.h (read-only)
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки), чужие .cpp.
- Чужой файл не править → STATUS: needs-api / DEPENDENCY.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. Помощники с префиксом файла (PlayRoom*).
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Задача
Комната 20×20 м (2000×2000 uu) на TestRoomGameMode:
1. Камень: пол и стены. Дерево: балки. Металл: дверь/решётка.
   Вода: бассейн, freezable (способность bIsFreezable из данных материала, не из имени).
   Источник тепла (горячий объект с начальной T выше окружающей).
2. Материалы брать из существующих ассетов UMaterialData (4402, Content/SangiusTerra/Data/Materials/)
   через реестр; классы Stone/Wood/Metal/Water. Плотность/тепло — из данных, не назначать руками.
3. Три монстра CR4: Пожиратель (Devourer), Скорпион (Scorpion), Страждущий (Yearner) —
   спавн с ROOT-компонентами (без root spawn-трансформ теряется, GetActorLocation()=0 — урок CR3).
4. Места под GC-объекты: якоря/маркеры (пустые точки спавна), сами Geometry Collections НЕ делать.
5. Гравитация: дефолт UE -980 см/с² НЕ менять. Terrain-воксели НЕ трогать.
6. Числа в C++; Blueprint только отображает.

## Тесты (написать, основной прогонит сам)
Новый файл Levels\PlayRoomTests.cpp:
- Game.Levels.PlayRoomLoads — комната грузится, пол/стены на месте, размеры 2000×2000 uu
- Game.Levels.PlayRoomMaterials — все 5 классов присутствуют (камень/дерево/металл/вода/тепло),
  вода freezable из данных, материалы из ассетов (не inline-профили)
- Game.Levels.PlayRoomMonsters — три монстра CR4 заспавнены, локации ненулевые (root есть)
Фикстуры: скилл фикстур целиком (scene-frame для Chaos, ++GFrameCounter, dt=0.1,
уникальные имена миров, NotifyBeginPlay, root-компоненты).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка