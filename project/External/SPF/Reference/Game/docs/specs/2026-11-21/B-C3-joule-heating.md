# Спека B / C3 (EM2) — джоулев нагрев P=G·ΔV² → энтальпия, импульс E=R·∫I²dt

ПРЕДУСЛОВИЕ: EM1 (C1) зелёный — основная сессия запускает только после RESULT=0
по Game.Physics.EM.*. Ты — одноразовая подсессия, один гейт. Пишешь код и тесты
своей зоны. НЕ собираешь, НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор,
НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\
- Physics\EMNetworkSubsystem.h/.cpp — расширение готовой сети C1
- Physics\EMJouleTests.cpp — новый файл тестов
Помощники с префиксом EMJoule* / EMNetwork*. Чужие файлы НЕ править → needs-api.

## Читать разрешено (read-only)
- Materials\MaterialStateComponent.h — ApplyHeatEnergy(float Джоули) (:46),
  GetMassKg() (:43), Profile публичный (:20), GetPhase()
- Materials\MaterialProfile.h — SpecificHeatSolid/Liquid/Gas, LatentHeatFusion,
  LatentHeatVaporization, TemperatureK, OxidationLevel, bCanOxidize, Phase
  (точные имена сверь с заголовком; энтальпия MAT-H1: нули → fallback HeatCapacity)
- Materials\MaterialContactReactions.h — существующий путь окисления (FI2);
  если публичной точки входа нет → STATUS: needs-api, параллельное окисление НЕ изобретать
- Physics\EMNetworkTests.cpp — как фикстуры C1 строят сеть и контакты
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Magic/*, Materials/*, StellarPhysics.*, ThermalPropagationSubsystem.*.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — через временный .ps1-файл. Массовые regex запрещены.
  using namespace — только внутри функции (unity-сборка).
- Стоп-лосс: 5 запросов (+3 один раз от основной). Assert'ы не ослаблять.
- Отчёт ровно 4 строки, код в чат не выводить.

## Модель (канон учтён, не пересматривать)
1. После SolveNetwork каждый тик: для каждого ребра P = G·ΔV² (Вт), E = P·dt (Дж).
   Энергия ребра делится поровну между телами-концами: ApplyHeatEnergy(E/2) каждому
   (заземлённый узел Soil/Water — тоже тело, получает свою половину; энергия не исчезает).
2. Импульс: E = R·∫I²dt — накапливается за время инжекции InjectCurrent(A, s).
   Публичная статистика для тестов и отчёта: суммарные джоули за тик/за импульс
   (напр. GetLastTickJouleEnergyJ() / per-body накопление — минимальный публичный API).
3. Шов энергий проверяется АНАЛИТИЧЕСКИ: SI-леджер тепло не учитывает (канон LOG-21),
   сверка Σ E_электр = Σ E_тепл через ApplyHeatEnergy, допуск 1%.
4. Фазовое плато уже внутри ApplyHeatEnergy (MAT-H1): при t_melt T стоит, пока
   LatentHeatFusion не выбран. Тест задаёт профиль ЯВНО (не зависит от ассетов:
   у ассетов новые поля могут быть нулями до реимпорта — это данные, не код).
5. Async не включать, публикация GT как в C1.

## Тесты (написать, основная прогонит сама) — Physics\EMJouleTests.cpp
- Game.Physics.EM.JouleHeating — I=2 А, R=2 Ом, t=0.5 с → E=4 Дж;
  m=0.01 кг, c=400 Дж/(кг·К) → ΔT=1 К (допуск 1%)
- Game.Physics.EM.JouleImpulseEnergy — E = R·∫I²dt для импульса инжекции
- Game.Physics.EM.ThermalSeamConservation — Σ E_электр = Σ E_тепл (1%)
- Game.Physics.EM.PhasePlateau — лёд при t_melt: T стоит, пока LatentHeatFusion
  не выбран; после — растёт
- Game.Physics.EM.JouleTriggersOxidation — металл bCanOxidize греется током →
  окисляется существующим путём (не новым)
Фикстуры: скилл целиком (scene-frame, ++GFrameCounter, dt=0.1, root-компоненты,
уникальные имена миров, NotifyBeginPlay, world-context); тела RegisterMaterial.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (замеренные джоули/ΔT; если окисление без публичного API — needs-api)